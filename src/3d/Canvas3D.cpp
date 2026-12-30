#include "Canvas3D.h"
#include "Sky3D.h"
#include "MeshInstance3D.h"
#include "SkinnedModel3D.h"
#include "../thirdParty/raylib/src/external/glad.h"
#include "rlgl.h"
#include <algorithm>
#include <map>

using namespace std;
using namespace ReyEngine;

namespace {
   // Blinn-Phong lighting with directional and point lights, over the material's colour, its texture and the vertex colours.
   // Assumes GL 3.3 (raylib desktop default). Computes clip position relative to viewPos before view rotation and
   // projection to avoid float cancellation far from the world origin.
   constexpr char LIGHT_VS[] = R"(
#version 330
in vec3 vertexPosition;
in vec3 vertexNormal;
in vec2 vertexTexCoord;
in vec4 vertexColor;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 matView;
uniform mat4 matProjection;
uniform vec3 viewPos;
out vec3 fragPosition;
out vec3 fragNormal;
out vec2 fragTexCoord;
out vec4 fragColor;
void main() {
    vec4 worldPos = matModel * vec4(vertexPosition, 1.0);
    fragPosition = worldPos.xyz;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    fragTexCoord = vertexTexCoord;
    fragColor = vertexColor;
    vec3 eyeRelative = mat3(matView) * (worldPos.xyz - viewPos);
    gl_Position = matProjection * vec4(eyeRelative, 1.0);
}
)";

   constexpr char LIGHT_FS[] = R"(
#version 330
#define MAX_LIGHTS 8
#define LIGHT_DIRECTIONAL 0
#define LIGHT_POINT 1
in vec3 fragPosition;
in vec3 fragNormal;
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0; // the material's diffuse texture (raylib binds a white one when there's none)
uniform vec4 colDiffuse;
uniform vec3 viewPos;
uniform vec3 ambient;
uniform vec3 ground;
uniform vec3 haze;
uniform float fogDensity;
uniform vec4 finish;
uniform int sunIndex;
uniform sampler2D cameraDepth;
uniform mat4 aoView, aoProjection, aoInverseProjection;
uniform vec2 aoDepthMap;
uniform float aoRadius;
uniform vec2 grade;

// Estimate the portion of the visible hemisphere blocked by nearby surfaces.
// Reconstruct neighbours at pixel centres to keep a flat surface free of self-occlusion.
float ambientVisibility(vec3 n, float distanceToEye) {
    if (aoRadius <= 0.0 || distanceToEye > 45.0 || distanceToEye < .8) return 1.0;
    // Keep the camera translation out of the inverse projection. Unprojecting
    // into world space loses small depth differences far from the origin.
    vec3 center = mat3(aoView) * (fragPosition - viewPos);
    vec3 normal = mat3(aoView) * n;
    vec4 clip = aoProjection * vec4(center, 1);
    // Two 24-bit depth steps under standard-Z; 32F Reversed-Z quantization is negligible within AO range.
    float dz = abs(aoInverseProjection[2].z - center.z * aoInverseProjection[2].w) * clip.w;
    float bias = aoDepthMap.x < 1.5 ? .012 : max(.012, dz * (4.0 / 16777216.0));
    vec2 uv = .5 + .5 * clip.xy / clip.w;
    vec2 size = vec2(textureSize(cameraDepth, 0));
    vec2 radius = vec2(size.y / size.x, 1) * min(.13, .38 * aoRadius / clip.w);
    vec2 axis = vec2(.7071, .7071);
    float blocked = 0.0;
    for (int i = 0; i < 12; ++i) {
        axis = mat2(-.7374,.6755,-.6755,-.7374) * axis;
        vec2 tap = (floor((uv + axis * radius * (float(i)+1.0)/12.0) * size) + .5) / size;
        if (any(lessThan(tap,vec2(0))) || any(greaterThan(tap,vec2(1)))) continue;
        float rawDepth = texture(cameraDepth, tap).r;
        if (aoDepthMap.x < 1.5 && rawDepth <= 0.0) continue;
        vec4 other = aoInverseProjection * vec4(tap * 2.0 - 1.0, rawDepth * aoDepthMap.x + aoDepthMap.y, 1.0);
        vec3 delta = other.xyz / other.w - center;
        float d = length(delta);
        blocked += max(0.0, (dot(normal,delta) - bias) / max(.001,d) - .08)
                   * (1.0 - smoothstep(.12, 1.0, d / aoRadius));
    }
    return 1.0 - min(.54, blocked * .17) * (1.0 - smoothstep(24.0,45.0,distanceToEye));
}
uniform sampler2DShadow nearMap, farMap;
uniform mat4 nearVP, farVP;
uniform vec2 shadowExtent;
uniform int lightCount;
uniform int lightType[MAX_LIGHTS];
uniform vec3 lightVector[MAX_LIGHTS];
uniform vec3 lightColor[MAX_LIGHTS]; // premultiplied by intensity
uniform float lightRange[MAX_LIGHTS];
out vec4 finalColor;
float filtered(sampler2DShadow depth, mat4 vp, float radius, vec3 n) {
    float texel = 1.0 / float(textureSize(depth, 0).x);
    vec3 p = (vp * vec4(fragPosition + n * (.55 * radius * texel), 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(p,vec3(0))) || any(greaterThan(p,vec3(1)))) return 1.0;
    p.z -= 0.000008;
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            sum += texture(depth, p + vec3(vec2(x,y) * texel, 0));
    return sum / 9.0;
}
float visibility(float dist, vec3 n) {
    if (dist >= shadowExtent.y) return 1.0;
    float blend = smoothstep(0.82 * shadowExtent.x, shadowExtent.x, dist);
    float close = 1.0, faraway = 1.0;
    if (blend < 1.0) close = filtered(nearMap, nearVP, shadowExtent.x, n);
    if (blend > 0.0) faraway = filtered(farMap, farVP, shadowExtent.y, n);
    return mix(mix(close, faraway, blend), 1.0, smoothstep(0.8 * shadowExtent.y, shadowExtent.y, dist));
}
void main() {
    vec4 texel = texture(texture0, fragTexCoord);
    vec3 base = texel.rgb * colDiffuse.rgb * fragColor.rgb;
    // Modulate tiled matte surfaces at a much larger scale without shifting the UVs.
    if (finish.b == 0.0 && finish.g > 0.65 && finish.a > 0.0) {
        vec2 uv = fragTexCoord;
        float variation = sin(dot(uv,vec2(.49,.31))) * sin(dot(uv,vec2(.17,-.83)))
                        + .48 * sin(dot(uv,vec2(-1.23,.64)) + sin(uv.y));
        base *= 1.0 + .068 * variation;
    }
    vec3 n = normalize(fragNormal);
    vec3 v = normalize(viewPos - fragPosition);
    float distEye = length(viewPos - fragPosition);
    vec3 result = mix(ground, ambient, n.y * 0.5 + 0.5) * base * ambientVisibility(n, distEye);
    // The default (white or empty) specular map retains the original highlights.
    vec2 gloss = finish.b == 0.0 && finish.a > 0.0 && finish.g > 0.0 ? finish.rg : vec2(0.3, 0.5);
    for (int i = 0; i < lightCount; i++) {
        vec3 l;
        float attenuation = 1.0;
        if (lightType[i] == LIGHT_DIRECTIONAL) {
            l = -normalize(lightVector[i]);
        } else {
            vec3 toLight = lightVector[i] - fragPosition;
            float dist = length(toLight);
            l = toLight / dist;
            if (lightRange[i] > 0.0) {
                attenuation = clamp(1.0 - dist / lightRange[i], 0.0, 1.0);
                attenuation *= attenuation;
            }
        }
        float ndl = max(dot(n, l), 0.0);
        if (i == sunIndex && ndl > 0.0) attenuation *= visibility(distEye, n);
        float spec = ndl > 0.0 ? pow(max(dot(n, normalize(l + v)), 0.0), exp2(7.0 - 4.0 * gloss.y)) : 0.0;
        result += (base * ndl + vec3(gloss.x) * spec) * lightColor[i] * attenuation;
    }
    float luma = dot(result, vec3(.2126, .7152, .0722));
    result = (mix(vec3(luma), result, grade.y) - .32) * grade.x + .32;
    float mist = max(distEye - 25.0, 0.0) * fogDensity;
    result = mix(result, haze, 1.0 - exp(-mist * (0.55 + mist)));
    finalColor = vec4(result, texel.a * colDiffuse.a * fragColor.a);
}
)";

   // A lattice a skinned mesh may be bent by (RenderContext3D::SkinLattice: a vehicle crumpled), shared by the skinning
   // shaders: grid points latticeStep apart from latticeOrigin (the mesh's own space, as bound), latticeSize of them along
   // each axis, each's move a texel of latticeMoves (x along x; y, the grid's y and z: y + size.y * z). A vertex is moved
   // as the 8 grid points about it are (trilinearly; off the grid, as its nearest cell's), its normal turned as the
   // lattice is bent there (by the inverse transpose of how the move changes along each axis).
#define SKIN_LATTICE R"(
uniform int latticeOn;
uniform sampler2D latticeMoves;
uniform vec3 latticeOrigin;
uniform vec3 latticeStep;
uniform ivec3 latticeSize;
vec3 latticeMove(ivec3 g) {return texelFetch(latticeMoves, ivec2(g.x, g.y + latticeSize.y * g.z), 0).xyz;}
vec3 bent(vec3 p, inout vec3 n) {
    if (latticeOn == 0) return p;
    vec3 f = clamp((p - latticeOrigin) / latticeStep, vec3(0.0), vec3(latticeSize - 1));
    ivec3 c = min(ivec3(f), latticeSize - 2);
    vec3 t = f - vec3(c);
    vec3 m000 = latticeMove(c), m100 = latticeMove(c + ivec3(1, 0, 0));
    vec3 m010 = latticeMove(c + ivec3(0, 1, 0)), m110 = latticeMove(c + ivec3(1, 1, 0));
    vec3 m001 = latticeMove(c + ivec3(0, 0, 1)), m101 = latticeMove(c + ivec3(1, 0, 1));
    vec3 m011 = latticeMove(c + ivec3(0, 1, 1)), m111 = latticeMove(c + ivec3(1, 1, 1));
    vec3 move = mix(mix(mix(m000, m100, t.x), mix(m010, m110, t.x), t.y), mix(mix(m001, m101, t.x), mix(m011, m111, t.x), t.y), t.z);
    vec3 dx = mix(mix(m100 - m000, m110 - m010, t.y), mix(m101 - m001, m111 - m011, t.y), t.z) / latticeStep.x;
    vec3 dy = mix(mix(m010 - m000, m110 - m100, t.x), mix(m011 - m001, m111 - m101, t.x), t.z) / latticeStep.y;
    vec3 dz = mix(mix(m001 - m000, m101 - m100, t.x), mix(m011 - m010, m111 - m110, t.x), t.y) / latticeStep.z;
    mat3 bend = mat3(vec3(1.0, 0.0, 0.0) + dx, vec3(0.0, 1.0, 0.0) + dy, vec3(0.0, 0.0, 1.0) + dz);
    if (abs(determinant(bend)) > 1e-4) n = normalize(transpose(inverse(bend)) * n);
    return p + move;
}
)"
   // Skinning: each vertex moved by up to four bones' matrices (model from bind), by its weights, before the above.
   // A skinned mesh may be several parts drawn at once (RenderContext3D::drawSkinnedParts): each vertex's part is its
   // colour's red (low byte) and green channels, and partColors each part's colour, a texel of a float texture (a negative alpha: not drawn). White
   // (65535) is no part: white. The
   // colour is flat, as a material's colour would be, so it's exactly what it was given.
   constexpr char SKINNED_VS[] = R"(
#version 330
#define MAX_BONES 128
#define MAX_PARTS 512
uniform sampler2D partColors; // a texel each part (see setPartColors)
uniform int partCount;
vec4 partColor(int part) {return part < partCount ? texelFetch(partColors, ivec2(part, 0), 0) : vec4(1.0);}
)" SKIN_LATTICE R"(

in vec3 vertexPosition;
in vec3 vertexNormal;
in vec2 vertexTexCoord;
in vec4 vertexColor;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;
uniform mat4 boneMatrices[MAX_BONES];
uniform mat4 matModel;
uniform mat4 matNormal;
uniform mat4 matView;
uniform mat4 matProjection;
uniform vec3 viewPos;
out vec3 fragPosition;
out vec3 fragNormal;
out vec2 fragTexCoord;
flat out vec4 fragColor;
void main() {
    int part = int(vertexColor.r * 255.0 + 0.5) + 256 * int(vertexColor.g * 255.0 + 0.5);
    vec4 tint = partColor(part);
    if (tint.a < 0.0) {gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return;} //a part not drawn: outside the view
    mat4 skin = vertexBoneWeights.x * boneMatrices[int(vertexBoneIds.x)]
              + vertexBoneWeights.y * boneMatrices[int(vertexBoneIds.y)]
              + vertexBoneWeights.z * boneMatrices[int(vertexBoneIds.z)]
              + vertexBoneWeights.w * boneMatrices[int(vertexBoneIds.w)];
    vec3 bound = vertexNormal;
    vec3 at = bent(vertexPosition, bound);
    vec4 position = skin * vec4(at, 1.0);
    vec3 normal = mat3(skin) * bound;
    vec4 worldPos = matModel * position;
    fragPosition = worldPos.xyz;
    fragNormal = normalize(vec3(matNormal * vec4(normal, 0.0)));
    fragTexCoord = vertexTexCoord;
    fragColor = tint;
    vec3 eyeRelative = mat3(matView) * (worldPos.xyz - viewPos);
    gl_Position = matProjection * vec4(eyeRelative, 1.0);
}
)";

   // Unlit skinned pass (used when a scene has no lights, so viewPos is not uploaded).
   constexpr char SKINNED_FLAT_VS[] = R"(
#version 330
#define MAX_BONES 128
#define MAX_PARTS 512
uniform sampler2D partColors; // a texel each part (see setPartColors)
uniform int partCount;
vec4 partColor(int part) {return part < partCount ? texelFetch(partColors, ivec2(part, 0), 0) : vec4(1.0);}
)" SKIN_LATTICE R"(

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec4 vertexColor;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;
uniform mat4 boneMatrices[MAX_BONES];
uniform mat4 mvp;
out vec2 fragTexCoord;
flat out vec4 fragColor;
void main() {
    int part = int(vertexColor.r * 255.0 + 0.5) + 256 * int(vertexColor.g * 255.0 + 0.5);
    vec4 tint = partColor(part);
    if (tint.a < 0.0) {gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return;} //a part not drawn: outside the view
    mat4 skin = vertexBoneWeights.x * boneMatrices[int(vertexBoneIds.x)]
              + vertexBoneWeights.y * boneMatrices[int(vertexBoneIds.y)]
              + vertexBoneWeights.z * boneMatrices[int(vertexBoneIds.z)]
              + vertexBoneWeights.w * boneMatrices[int(vertexBoneIds.w)];
    fragTexCoord = vertexTexCoord;
    fragColor = tint;
    vec3 n = vec3(0.0, 1.0, 0.0);
    gl_Position = mvp * (skin * vec4(bent(vertexPosition, n), 1.0));
}
)";

   // Depth-only vertex shaders for shadow maps (cameraRelative == 0, preserving snapped ortho mvp) and camera AO depth.
   constexpr char DEPTH_VS[] = R"(
#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matView;
uniform mat4 matProjection;
uniform vec3 viewPos;
uniform int cameraRelative;
void main() {
    if (cameraRelative != 0) {
        vec4 worldPos = matModel * vec4(vertexPosition, 1.0);
        gl_Position = matProjection * vec4(mat3(matView) * (worldPos.xyz - viewPos), 1.0);
    } else {
        gl_Position = mvp * vec4(vertexPosition, 1.0);
    }
}
)";

   constexpr char SKINNED_DEPTH_VS[] = R"(
#version 330
#define MAX_BONES 128
#define MAX_PARTS 512
uniform sampler2D partColors; // a texel each part (see setPartColors)
uniform int partCount;
vec4 partColor(int part) {return part < partCount ? texelFetch(partColors, ivec2(part, 0), 0) : vec4(1.0);}
)" SKIN_LATTICE R"(

in vec3 vertexPosition;
in vec4 vertexColor;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;
uniform mat4 boneMatrices[MAX_BONES];
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matView;
uniform mat4 matProjection;
uniform vec3 viewPos;
uniform int cameraRelative;
void main() {
    int part = int(vertexColor.r * 255.0 + 0.5) + 256 * int(vertexColor.g * 255.0 + 0.5);
    vec4 tint = partColor(part);
    if (tint.a < 0.0) {gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return;} //a part not drawn: outside the view
    mat4 skin = vertexBoneWeights.x * boneMatrices[int(vertexBoneIds.x)]
              + vertexBoneWeights.y * boneMatrices[int(vertexBoneIds.y)]
              + vertexBoneWeights.z * boneMatrices[int(vertexBoneIds.z)]
              + vertexBoneWeights.w * boneMatrices[int(vertexBoneIds.w)];
    vec3 n = vec3(0.0, 1.0, 0.0);
    vec4 position = skin * vec4(bent(vertexPosition, n), 1.0);
    if (cameraRelative != 0) {
        vec4 worldPos = matModel * position;
        gl_Position = matProjection * vec4(mat3(matView) * (worldPos.xyz - viewPos), 1.0);
    } else {
        gl_Position = mvp * position;
    }
}
)";

   // unlit, as raylib's default shader: for skinned meshes when there are no lights
   constexpr char FLAT_FS[] = R"(
#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
out vec4 finalColor;
void main() {
    finalColor = texture(texture0, fragTexCoord) * colDiffuse * fragColor;
}
)";

   /// RAII guard for Reversed-Z GL state (clip control, depth func, clear depth).
   struct DepthStateScope {
      explicit DepthStateScope(bool reversedZ) : _reversedZ(reversedZ) {
         if (!_reversedZ) return;
         rlDrawRenderBatchActive();
         Internal::setClipControlZeroToOne(true);
         glDepthFunc(GL_GEQUAL);
         glClearDepth(0.0);
      }
      ~DepthStateScope() {
         if (!_reversedZ) return;
         rlDrawRenderBatchActive();
         Internal::setClipControlZeroToOne(false);
         glDepthFunc(GL_LEQUAL);
         glClearDepth(1.0);
      }
      DepthStateScope(const DepthStateScope&) = delete;
      DepthStateScope& operator=(const DepthStateScope&) = delete;
   private:
      bool _reversedZ;
   };

   Vec3<float> colorToVec3(const ColorRGBA& c, float scale = 1.0f) {
      return {c.r / 255.0f * scale, c.g / 255.0f * scale, c.b / 255.0f * scale};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::loadGpuResources() {
   auto make = [](const char* vs, const char* fs, bool cameraRelative){
      auto shader = ReyShader::makeShader(ShaderPrototype::fromMemory(vs, fs));
      shader->setLocation(SHADER_LOC_MATRIX_MODEL, "matModel");
      shader->setLocation(SHADER_LOC_MATRIX_NORMAL, "matNormal");
      if (cameraRelative) {
         shader->setLocation(SHADER_LOC_MATRIX_VIEW, "matView");
         shader->setLocation(SHADER_LOC_MATRIX_PROJECTION, "matProjection");
      }
      return shader;
   };
   _lightShader = make(LIGHT_VS, LIGHT_FS, true);
   // (the skinned ones take their colour flat: see SKINNED_VS)
   auto flat = [](std::string fs){
      const std::string from = "in vec4 fragColor;";
      fs.replace(fs.find(from), from.size(), "flat in vec4 fragColor;");
      return fs;
   };
   _skinnedLightShader = make(SKINNED_VS, flat(LIGHT_FS).c_str(), true);
   _skinnedFlatShader = make(SKINNED_FLAT_VS, flat(FLAT_FS).c_str(), false);
   for (size_t i = 0; i < _uniforms.size(); i++) {
      auto& shader = i == 0 ? *_lightShader : *_skinnedLightShader;
      shader.setLocation(SHADER_LOC_COLOR_SPECULAR, "finish");
      auto& u = _uniforms[i];
      u.viewPos     = shader.getUniform<Vec3<float>>("viewPos");
      u.ambient     = shader.getUniform<Vec3<float>>("ambient");
      u.lightCount  = shader.getUniform<int>("lightCount");
      u.lightType   = shader.getUniform<int>("lightType[0]");
      u.lightVector = shader.getUniform<Vec3<float>>("lightVector[0]");
      u.lightColor  = shader.getUniform<Vec3<float>>("lightColor[0]");
      u.lightRange  = shader.getUniform<float>("lightRange[0]");
   }
   _gpuLoaded = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::uploadLightUniforms(const std::vector<const Light3D*>& lights, const ColorRGBA& ambient) {
   std::array<int, MAX_LIGHTS> types{};
   std::array<Vec3<float>, MAX_LIGHTS> vectors;
   std::array<Vec3<float>, MAX_LIGHTS> colors;
   std::array<float, MAX_LIGHTS> ranges{};
   int count = 0;
   for (const auto& light : lights) {
      if (count == MAX_LIGHTS) {
         Logger::warn() << "Canvas3D " << getName() << ": only the first " << MAX_LIGHTS << " lights are used" << endl;
         break;
      }
      if (light->getType() == Light3D::Type::DIRECTIONAL) {
         types[count]   = 0;
         vectors[count] = static_cast<const DirectionalLight3D*>(light)->getGlobalDirection();
      } else {
         types[count]   = 1;
         vectors[count] = light->getGlobalPosition();
         ranges[count]  = static_cast<const PointLight3D*>(light)->getRange();
      }
      colors[count] = colorToVec3(light->getColor(), light->getIntensity());
      count++;
   }
   for (auto& u : _uniforms) {
      u.viewPos.setValue(_camera3D.position);
      u.ambient.setValue(colorToVec3(ambient));
      u.lightCount.setValue(count);
      u.lightType.setValues(std::span(types).first(count));
      u.lightVector.setValues(std::span(vectors).first(count));
      u.lightColor.setValues(std::span(colors).first(count));
      u.lightRange.setValues(std::span(ranges).first(count));
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
// Depth textures are owned by the framebuffers. Only meshes take part, never panels, overlays or particles.
struct Canvas3D::DepthMaps {
   int size, width, height;
   bool reversedZ;
   unsigned fbo[3]{}, depth[3]{};
   Matrix vp[2]{};
   std::shared_ptr<ReyShader> rigid, skinned;
   bool ready = true;
   DepthMaps(int resolution, int w, int h, bool revZ): size(resolution), width(w), height(h), reversedZ(revZ) {
      const char* fs = "#version 330\nvoid main(){}";
      auto makeDepth = [&](const char* vs) {
         auto shader = ReyShader::makeShader(ShaderPrototype::fromMemory(vs, fs));
         shader->setLocation(SHADER_LOC_MATRIX_MODEL, "matModel");
         shader->setLocation(SHADER_LOC_MATRIX_VIEW, "matView");
         shader->setLocation(SHADER_LOC_MATRIX_PROJECTION, "matProjection");
         return shader;
      };
      rigid = makeDepth(DEPTH_VS);
      skinned = makeDepth(SKINNED_DEPTH_VS);
      for (int i = 0; i < 3; ++i) {
         const bool camera = i == 2;
         if (camera ? width == 0 : size == 0) continue;
         fbo[i] = rlLoadFramebuffer();
         if (camera && reversedZ) {
            glGenTextures(1, &depth[i]);
            glBindTexture(GL_TEXTURE_2D, depth[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
         } else {
            depth[i] = rlLoadTextureDepth(camera ? width : size, camera ? height : size, false);
            glBindTexture(GL_TEXTURE_2D, depth[i]);
         }
         glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, camera ? GL_NONE : GL_COMPARE_REF_TO_TEXTURE);
         glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
         glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, camera ? GL_NEAREST : GL_LINEAR);
         glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, camera ? GL_NEAREST : GL_LINEAR);
         glBindTexture(GL_TEXTURE_2D, 0);
         rlFramebufferAttach(fbo[i], depth[i], RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
         rlEnableFramebuffer(fbo[i]);
         glDrawBuffer(GL_NONE);
         glReadBuffer(GL_NONE);
         ready &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
      }
   }
   ~DepthMaps(){
      if (!IsWindowReady()) return;
      unsigned previous = rlGetActiveFramebuffer();
      for (auto id : fbo) if (id) rlUnloadFramebuffer(id);
      rlEnableFramebuffer(previous);
   }
};

void Canvas3D::renderDepth(RenderContext3D& context, Internal::Drawable3D* node) {
   if (!node->getVisible() || node->getOwnViewOnly() || node->getForeground()) return;
   context.push(node->getLocalTransform());
   if (node->getBlend() == Blend3D::OPAQUE && node->getCastsShadow() &&
       (dynamic_cast<MeshInstance3D*>(node) || dynamic_cast<ModelInstance3D*>(node) || dynamic_cast<SkinnedModelInstance3D*>(node))) {
      const auto box = node->getLocalBounds();
      if (!box || context.mayShow(*box)) node->render3D(context);
   }
   for (auto& child : node->getChildren())
      if (auto drawable = child->as<Internal::Drawable3D>()) renderDepth(context, drawable.value());
   context.pop();
}

void Canvas3D::prepareEnvironment(Canvas3D& scene, const std::vector<const Light3D*>& lights,
                                  const Matrix& view, const Matrix& baseProj, float nearPlane, float farPlane, bool reversedZ) {
   const auto& env = scene._environment;
   int sun = -1;
   if (!_borrowing && env.nearShadow > 0 && env.farShadow > env.nearShadow && env.resolution > 0) {
      for (size_t i = 0; i < std::min(lights.size(), MAX_LIGHTS); ++i)
         if (lights[i]->getType() == Light3D::Type::DIRECTIONAL) {sun = (int)i; break;}
   }
   bool ao = env.occlusion && !_borrowing;
   // AO starts at 0.8 m. Spend more depth precision on the visible scene without clipping main-pass geometry.
   const float aoNear = std::max(nearPlane, .25f);
   const float aoFar = farPlane > aoNear ? farPlane : std::max(aoNear + 1.f, (float)rlGetCullDistanceFar());
   const Matrix aoProjection = ao ? projectionWithClipPlanes(baseProj, aoNear, aoFar, reversedZ) : baseProj;
   if (sun >= 0 || ao) {
      rlDrawRenderBatchActive();
      ScopeScissor::ScopeSuspend clip;
      const unsigned previous = rlGetActiveFramebuffer();
      int viewport[4];
      rlGetViewport(viewport); //(as rlgl last set them: asking OpenGL makes a threaded driver catch up first)
      const bool depthEnabled = rlIsDepthTestEnabled();
      const int size = sun >= 0 ? std::clamp(env.resolution, 256, 4096) : 0;
      const int w = ao ? std::max(1, viewport[2]/2) : 0, h = ao ? std::max(1, viewport[3]/2) : 0;
      if (!_depthMaps || _depthMaps->size != size || _depthMaps->width != w || _depthMaps->height != h || _depthMaps->reversedZ != reversedZ)
         _depthMaps = std::make_shared<DepthMaps>(size, w, h, reversedZ);
      auto& maps = *_depthMaps;
      const Vector3 dir = sun < 0 ? Vector3{} : (Vector3)static_cast<const DirectionalLight3D*>(lights[sun])->getGlobalDirection();
      const Vector3 up = std::abs(dir.y) > 0.98f ? Vector3{0,0,1} : Vector3{0,1,0};
      rlEnableDepthTest();
      rlViewport(0, 0, size, size);
      if (!maps.ready) {sun = -1; ao = false;}
      auto setDepthMode = [&](int camRel) {
         for (const auto& program : {maps.rigid, maps.skinned}) {
            const Shader& s = program->getShader();
            SetShaderValue(s, program->location("cameraRelative"), &camRel, SHADER_UNIFORM_INT);
            if (camRel) SetShaderValue(s, program->location("viewPos"), &_camera3D.position, SHADER_UNIFORM_VEC3);
         }
      };
      auto drawDepth = [&](int i, Matrix modelView, Matrix proj, bool zeroToOne){
         rlEnableFramebuffer(maps.fbo[i]);
         glClear(GL_DEPTH_BUFFER_BIT);
         rlSetMatrixModelview(modelView);
         rlSetMatrixProjection(proj);
         RenderContext3D depth(maps.rigid, maps.skinned);
         depth.setReversedZ(zeroToOne);
         depth.setFrustum(Frustum3D::fromCamera(modelView, proj, zeroToOne));
         // (drawn depth only: the rigid shader's view and projection set once, as DrawMesh would set them each draw)
         const Shader& rigid = maps.rigid->getShader();
         SetShaderValueMatrix(rigid, rigid.locs[SHADER_LOC_MATRIX_VIEW], modelView);
         SetShaderValueMatrix(rigid, rigid.locs[SHADER_LOC_MATRIX_PROJECTION], proj);
         depth.setDepthOnly(true);
         for (auto& child : scene.getChildren())
            if (auto drawable = child->as<Internal::Drawable3D>()) renderDepth(depth, drawable.value());
         RenderContext3D::endDepthOnly();
         rlDrawRenderBatchActive();
      };
      // Bias by projected triangle slope for the 3x3 filter, especially at grazing sun angles.
      const RenderContext3D::PolygonOffset before = RenderContext3D::polygonOffset;
      RenderContext3D::setPolygonOffset({true, 1.85f, 2.f});
      setDepthMode(0);
      for (int i = 0; sun >= 0 && i < 2; i++) {
         // Snap in light space. A stationary surface keeps its texels as the camera moves.
         const float r = i ? env.farShadow : env.nearShadow;
         const float step = 2 * r / size, reach = env.farShadow * 2;
         Matrix light = MatrixLookAt(Vector3Subtract(_camera3D.position, Vector3Scale(dir, reach)), _camera3D.position, up);
         light.m12 = std::round(light.m12 / step) * step;
         light.m13 = std::round(light.m13 / step) * step;
         const Matrix ortho = MatrixOrtho(-r, r, -r, r, 0.1, 2 * reach);
         maps.vp[i] = MatrixMultiply(light, ortho);
         drawDepth(i, light, ortho, false);
      }
      RenderContext3D::setPolygonOffset(before);
      if (ao) {
         rlViewport(0, 0, w, h);
         setDepthMode(1);
         DepthStateScope aoDepth(reversedZ);
         drawDepth(2, view, aoProjection, reversedZ);
      }
      rlSetMatrixModelview(view);
      rlSetMatrixProjection(baseProj);
      if (!depthEnabled) rlDisableDepthTest();
      rlEnableFramebuffer(previous);
      rlViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
   } else _depthMaps.reset();
   for (const auto& program : {_lightShader, _skinnedLightShader}) {
      const Shader& s = program->getShader();
      auto loc = [&](const char* name){return program->location(name);};
      const auto ground = colorToVec3(env.hemispheric ? env.ground : scene._ambient);
      const auto haze = colorToVec3(env.haze);
      SetShaderValue(s, loc("ground"), &ground, SHADER_UNIFORM_VEC3);
      SetShaderValue(s, loc("haze"), &haze, SHADER_UNIFORM_VEC3);
      SetShaderValue(s, loc("fogDensity"), &env.fogDensity, SHADER_UNIFORM_FLOAT);
      SetShaderValue(s, loc("sunIndex"), &sun, SHADER_UNIFORM_INT);
      const float radius = ao ? env.occlusionRadius : 0;
      const float grade[] = {env.contrast, env.saturation};
      SetShaderValue(s, loc("grade"), grade, SHADER_UNIFORM_VEC2);
      SetShaderValue(s, loc("aoRadius"), &radius, SHADER_UNIFORM_FLOAT);
      if (ao) {
         const int cameraSlot = 14;
         const float depthMap[] = {reversedZ ? 1.f : 2.f, reversedZ ? 0.f : -1.f};
         SetShaderValue(s, loc("cameraDepth"), &cameraSlot, SHADER_UNIFORM_INT);
         SetShaderValue(s, loc("aoDepthMap"), depthMap, SHADER_UNIFORM_VEC2);
         SetShaderValueMatrix(s, loc("aoView"), view);
         SetShaderValueMatrix(s, loc("aoProjection"), aoProjection);
         SetShaderValueMatrix(s, loc("aoInverseProjection"), MatrixInvert(aoProjection));
      }
      const int nearSlot = 12, farSlot = 13;
      SetShaderValue(s, loc("nearMap"), &nearSlot, SHADER_UNIFORM_INT);
      SetShaderValue(s, loc("farMap"), &farSlot, SHADER_UNIFORM_INT);
      if (sun >= 0) {
         const float radii[] = {env.nearShadow, env.farShadow};
         SetShaderValue(s, loc("shadowExtent"), radii, SHADER_UNIFORM_VEC2);
         SetShaderValueMatrix(s, loc("nearVP"), _depthMaps->vp[0]);
         SetShaderValueMatrix(s, loc("farVP"), _depthMaps->vp[1]);
      }
   }
   if (ao) {
      rlActiveTextureSlot(14);
      rlEnableTexture(_depthMaps->depth[2]);
      rlActiveTextureSlot(0);
   }
   if (sun >= 0) {
      for (int i = 0; i < 2; i++) {
         rlActiveTextureSlot(12 + i);
         rlEnableTexture(_depthMaps->depth[i]);
      }
      rlActiveTextureSlot(0);
   }
}

void Canvas3D::renderBackgroundLayer(RenderContext& renderContext) {
   renderScene3D(renderContext);
   //then any 2D widgets in the background layer
   Canvas::renderBackgroundLayer(renderContext);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::renderScene3D(RenderContext& renderContext) {
   if (!_gpuLoaded) loadGpuResources();
   Internal::flushOrphaned3DResources();
   //a borrowed scene isn't drawn within another borrowed scene (only one monitor deep)
   if (_sceneSource && _borrowing) return;
   Canvas3D& scene = _sceneSource ? *_sceneSource : *this;
   struct Borrow {
      explicit Borrow(Canvas3D* by) : mine(by->_sceneSource != nullptr) {if (mine) _borrowing = by;}
      ~Borrow(){if (mine) _borrowing = nullptr;}
      bool mine;
   } borrow(this);

   //materials without a shader of their own get lit when there are lights, and are drawn flat otherwise
   std::vector<const Light3D*> lights;
   for (auto& child : scene.getChildren()) {
      if (auto drawable = child->as<Internal::Drawable3D>()) collectLights(drawable.value(), lights);
   }
   //panels have to be drawn into their textures before the 3D pass begins, since that can't be interrupted
   //(not while a scene is borrowed: they keep their last picture then)
   if (!_borrowing) {
      for (auto& child : scene.getChildren()) {
         if (auto drawable = child->as<Internal::Drawable3D>()) renderPanels(renderContext, drawable.value());
      }
   }

   std::shared_ptr<ReyShader> defaultShader;
   if (!lights.empty()) {
      uploadLightUniforms(lights, scene._ambient);
      defaultShader = _lightShader;
   }

   {
      RenderContext3D context3D(defaultShader, lights.empty() ? _skinnedFlatShader : _skinnedLightShader);
      context3D.setEye(Vec3<float>(_camera3D.position));
      auto cameraMode = renderContext.cameraContext(_camera3D);
      const Matrix view = rlGetMatrixModelview(), baseProj = rlGetMatrixProjection();
      const bool useReversedZ = _reversedZ && Internal::supportsReversedZ();
      const float nearPlane = _nearPlane > 0 ? _nearPlane : (float)rlGetCullDistanceNear();
      const float farPlane = _farPlane > 0 ? _farPlane : (float)rlGetCullDistanceFar();
      const Matrix worldProj = projectionWithClipPlanes(baseProj, nearPlane, farPlane, useReversedZ);
      if (!lights.empty()) prepareEnvironment(scene, lights, view, baseProj, nearPlane, farPlane, useReversedZ);
      {
         DepthStateScope depthState(useReversedZ);
         glClear(GL_DEPTH_BUFFER_BIT);
         rlSetMatrixProjection(worldProj);
         context3D.setReversedZ(useReversedZ);
         //what this camera sees, from the matrices it's drawn with (the camera's view, the projection for this target)
         if (_frustumCulling) context3D.setFrustum(Frustum3D::fromCamera(view, worldProj, useReversedZ));
         std::vector<Deferred3D> deferred;
         std::vector<Foreground3D> foreground;
         // the sky first, behind everything; then the rest
         for (auto& child : scene.getChildren()) {
            if (auto sky = child->as<Sky3D>()) doRender3D(context3D, sky.value(), nullptr, nullptr);
         }
         for (auto& child : scene.getChildren()) {
            if (child->as<Sky3D>()) continue;
            if (auto drawable = child->as<Internal::Drawable3D>()) {
               doRender3D(context3D, drawable.value(), &deferred, &foreground);
            }
         }
         renderDeferred(context3D, deferred);
         if (!foreground.empty() && !_borrowing) {
            rlDrawRenderBatchActive();
            glClear(GL_DEPTH_BUFFER_BIT);
            const Matrix fgProj = projectionWithClipPlanes(baseProj, _foregroundNear, _foregroundFar, useReversedZ);
            rlSetMatrixProjection(fgProj);
            if (_frustumCulling) context3D.setFrustum(Frustum3D::fromCamera(view, fgProj, useReversedZ));
            std::vector<Deferred3D> fgDeferred;
            for (const Foreground3D& fg : foreground) {
               context3D.push(fg.parentTransform);
               doRender3D(context3D, fg.drawable, &fgDeferred, nullptr);
               context3D.pop();
            }
            renderDeferred(context3D, fgDeferred);
            rlDrawRenderBatchActive();
         }
         rlSetMatrixProjection(baseProj);
      }
      _drawCounts = context3D.counts;
      if (_depthMaps) {
         for (int slot : {12, 13, 14}) {rlActiveTextureSlot(slot); rlDisableTexture();}
         rlActiveTextureSlot(0);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::doRender3D(RenderContext3D& context, Internal::Drawable3D* drawable,
                          std::vector<Deferred3D>* deferred, std::vector<Foreground3D>* foreground) {
   if (!drawable->_visible) return;
   if (_borrowing && (drawable->_ownViewOnly || drawable->_foreground)) return; //(another's camera: not seen by it)
   if (drawable->_foreground && foreground) {
      foreground->push_back({drawable, context.getTransform()});
      return;
   }
   context.push(drawable->getLocalTransform());
   //out of the camera's sight: not drawn (its children may be in it, so they're still asked)
   const auto bounds = drawable->getLocalBounds();
   if (bounds && !context.mayShow(*bounds)) {
      context.counts.culled++;
   } else if (deferred && drawable->_blend != Blend3D::OPAQUE) {
      context.counts.drawn++;
      const Transform3D at = context.getTransform();
      const Vec3<float> d = at.transform({0, 0, 0}) - context.getEye();
      deferred->push_back({drawable, at, d.dot(d)});
   } else {
      context.counts.drawn++;
      drawable->render3DBegin(context);
      drawable->render3D(context);
      drawable->render3DEnd(context);
   }
   for (auto& child : drawable->getChildren()) {
      if (auto childDrawable = child->as<Internal::Drawable3D>()) {
         doRender3D(context, childDrawable.value(), deferred, foreground);
      } else if (auto isPanel = child->as<Canvas>()) {
         drawPanel(context, isPanel.value());
      }
   }
   context.pop();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::renderDeferred(RenderContext3D& context, std::vector<Deferred3D>& deferred) {
   if (deferred.empty()) return;
   std::stable_sort(deferred.begin(), deferred.end(), [](const Deferred3D& l, const Deferred3D& r){
      const bool flat = l.drawable->_blend == Blend3D::DECAL, otherFlat = r.drawable->_blend == Blend3D::DECAL;
      return flat != otherFlat ? flat : !flat && l.far > r.far; //(decals first, in the tree's order)
   });
   const auto firstOther = std::ranges::find_if(deferred, [](const Deferred3D& d){return d.drawable->_blend != Blend3D::DECAL;});
   rlDrawRenderBatchActive(); //(what's batched so far was drawn writing depth)
   rlDisableDepthMask();
   auto draw = [&context](const Deferred3D& d){
      context.push(d.transform); //(the stack's empty: this is where it was)
      d.drawable->render3DBegin(context);
      d.drawable->render3D(context);
      d.drawable->render3DEnd(context);
      context.pop();
      rlDrawRenderBatchActive();
   };
   // decals: what they look like, each over the last; then their depth alone, so they hide what's under them from the rest
   // (blended by their alpha, so an edge can fade out; the scene's own alpha left whole, as for what's see-through below)
   if (firstOther != deferred.begin()) {
      rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
      BeginBlendMode(BLEND_CUSTOM_SEPARATE);
      for (auto d = deferred.begin(); d != firstOther; ++d) draw(*d);
      EndBlendMode();
   }
   if (firstOther != deferred.begin()) {
      rlEnableDepthMask();
      rlColorMask(false, false, false, false);
      for (auto d = deferred.begin(); d != firstOther; ++d) draw(*d);
      rlColorMask(true, true, true, true);
      rlDisableDepthMask();
   }
   for (const Deferred3D& d : std::ranges::subrange(firstOther, deferred.end())) {
      // Blended by its alpha, the scene's own alpha left whole: plain BLEND_ALPHA blends alpha too (a over a), so
      // what's see-through left the frame part see-through where it was drawn, and the window's background showed
      // through it (a dark mark drawn over a wall came out pale grey).
      if (d.drawable->_blend == Blend3D::ADDITIVE) BeginBlendMode(BLEND_ADDITIVE);
      else {
         rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
         BeginBlendMode(BLEND_CUSTOM_SEPARATE);
      }
      draw(d);
      EndBlendMode(); //(drawing what's batched, with it)
   }
   rlEnableDepthMask();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::renderPanels(RenderContext& renderContext, Internal::Drawable3D* drawable) {
   //hidden nodes hide their descendants, panels included
   if (!drawable->_visible) return;
   for (auto& child : drawable->getChildren()) {
      if (auto childDrawable = child->as<Internal::Drawable3D>()) {
         renderPanels(renderContext, childDrawable.value());
      } else if (auto isPanel = child->as<Canvas>()) {
         auto panel = isPanel.value();
         if (!panel->getVisible() || !renderTargetOf(panel).ready()) continue;
         if (auto isCanvas3D = panel->as<Canvas3D>(); isCanvas3D && !isCanvas3D.value()->dueForRedraw()) continue;
         renderOffscreen(renderContext, panel);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::drawPanel(const RenderContext3D& context, Canvas* panel) {
   if (!panel->getVisible()) return;
   if (panel == _borrowing) return; //(its texture's what's being drawn into)
   auto& target = renderTargetOf(panel);
   if (!target.ready()) return;
   auto size = panel->getSize();
   //counter-clockwise as seen from +Z, starting at the bottom left
   const Pos<R_FLOAT> corners[] = {{0, size.y}, {size.x, size.y}, {size.x, 0}, {0, 0}};
   rlPushMatrix();
   rlMultMatrixf(MatrixToFloat(context.getTransform().matrix));
   rlDisableBackfaceCulling(); //so the panel can be seen from behind too
   rlSetTexture(target.getTexture().id);
   rlBegin(RL_QUADS);
   rlColor4ub(255, 255, 255, 255);
   rlNormal3f(0, 0, 1);
   for (const auto& corner : corners) {
      //render targets are upside down
      rlTexCoord2f(corner.x / size.x, 1 - corner.y / size.y);
      auto nodePos = panelToNodePos(panel, corner);
      rlVertex3f(nodePos.x, nodePos.y, nodePos.z);
   }
   rlEnd();
   rlSetTexture(0);
   rlEnableBackfaceCulling();
   rlPopMatrix();
}

/////////////////////////////////////////////////////////////////////////////////////////
Pos3<R_FLOAT> Canvas3D::panelToNodePos(const Canvas* panel, const Pos<R_FLOAT>& panelPos) {
   auto planePos = panel->getLocalTransform().transform(panelPos);
   return {planePos.x / PIXELS_PER_UNIT, -planePos.y / PIXELS_PER_UNIT, 0};
}

/////////////////////////////////////////////////////////////////////////////////////////
Pos<R_FLOAT> Canvas3D::nodeToPanelPos(const Canvas* panel, const Pos3<R_FLOAT>& nodePos) {
   Pos<R_FLOAT> planePos(nodePos.x * PIXELS_PER_UNIT, -nodePos.y * PIXELS_PER_UNIT);
   return Pos<R_FLOAT>(panel->getLocalTransform().inverse().transform(planePos));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<R_FLOAT> Canvas3D::intersectPanelPlane(const Ray3D& nodeRay) {
   //the plane is z = 0
   if (nodeRay.direction.z == 0) return {};
   auto distance = -nodeRay.origin.z / nodeRay.direction.z;
   if (distance < 0) return {};
   return distance;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::collectLights(Internal::Drawable3D* drawable, std::vector<const Light3D*>& lights) {
   //hidden nodes hide their descendants, so their lights are off too
   if (!drawable->_visible) return;
   if (auto isLight = drawable->getNode()->as<Light3D>()) lights.push_back(isLight.value());
   for (auto& child : drawable->getChildren()) {
      if (auto childDrawable = child->as<Internal::Drawable3D>()) {
         collectLights(childDrawable.value(), lights);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::__on_descendant_added_to_tree(TypeNode* n) {
   //assign 3D drawables to their owning canvas, as Canvas does for 2D drawables
   if (auto isDrawable = n->as<Internal::Drawable3D>()) {
      if (!isDrawable.value()->_canvas3D) {
         isDrawable.value()->_canvas3D = this;
      }
   }
   Canvas::__on_descendant_added_to_tree(n);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas3D::__on_descendant_removed_from_tree(TypeNode* n) {
   if (auto isNode = n->as<Node3D>()) _removeInputStatus(isNode.value());
   if (auto isDrawable = n->as<Internal::Drawable3D>()) {
      if (isDrawable.value()->_canvas3D == this) {
         isDrawable.value()->_canvas3D = nullptr;
      }
   }
   Canvas::__on_descendant_removed_from_tree(n);
}

/////////////////////////////////////////////////////////////////////////////////////////
Ray3D Canvas3D::toBackgroundRay(const Pos<float>& canvasPos) const {
   auto size = getSize();
   return GetScreenToWorldRayEx((Vector2)canvasPos, _camera3D, (int)size.x, (int)size.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
Pos<float> Canvas3D::toForegroundPos(const Pos3<float>& scenePos) const {
   auto size = getSize();
   return GetWorldToScreenEx(scenePos, _camera3D, (int)size.x, (int)size.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Hit3D> Canvas3D::pick(const Ray3D& sceneRay) const {
   std::optional<Hit3D> nearest;
   std::function<void(TypeNode*)> visit = [&](TypeNode* n) {
      auto isNode = n->as<Node3D>();
      if (!isNode) return;
      auto node = isNode.value();
      if (!node->getVisible()) return;
      auto consider = [&](R_FLOAT distance) {
         if (!nearest || distance < nearest->distance) nearest = Hit3D{node, sceneRay, distance};
      };
      if (node->getPickable()) {
         if (auto distance = node->intersectRay(sceneRay)) consider(distance.value());
      }
      for (auto& child : n->getChildren()) {
         //a panel is part of its node, as far as the mouse is concerned (like a child node it can't tell apart)
         if (auto isPanel = child->as<Canvas>()) {
            auto panel = isPanel.value();
            if (!panel->getVisible()) continue;
            auto global = node->getGlobalTransform();
            auto nodeRay = sceneRay.transform(global.inverse().matrix);
            if (auto distance = intersectPanelPlane(nodeRay)) {
               auto nodePos = nodeRay.at(distance.value());
               if (panel->getSizeRect().contains(nodeToPanelPos(panel, nodePos))) {
                  consider(nodePos.transform(global.matrix).distanceTo(sceneRay.origin));
               }
            }
         } else {
            visit(child);
         }
      }
   };
   for (auto& child : const_cast<Canvas3D*>(this)->getChildren()) visit(child);
   return nearest;
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled Canvas3D::_processBackgroundInput(const InputEvent& event) {
   //2D widgets in the background layer are drawn over the scene, so they get the input first
   if (auto handled = Canvas::_processBackgroundInput(event)) return handled;

   //express the mouse in scene space, and find what's under it once so each node can tell whether it's inside
   std::optional<MouseEvent::ScopeTransformer3D> intoScene;
   if (auto mouse = event.isMouse()) {
      auto sceneRay = toBackgroundRay(mouse.value()->getLocalPos());
      auto hit = pick(sceneRay);
      _mousePick = hit ? hit->node : nullptr;
      intoScene.emplace(*mouse.value(), sceneRay, hit ? std::optional(hit->getScenePos()) : std::nullopt);
   }
   Handled handled;
   for (auto& child : getChildren()) {
      if (auto isNode = child->as<Node3D>()) {
         if ((handled = Node3D::__pass_input(isNode.value(), event))) break;
      }
   }
   _mousePick = nullptr;
   return handled;
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::drawDepthOnly(const ReyMesh& reyMesh, const ReyMaterial& material) const {
   if (!_defaultShader) return;
   PolygonOffsetScope offset(material, _reversedZ);
   const Mesh& mesh = reyMesh.getMesh();
   const Shader& shader = _defaultShader->getShader();
   rlEnableShader(shader.id); //(raylib's DrawMesh, of a skinned mesh or one with its own shader, unbinds it)
   // the matrices as DrawMesh works them out, so the depth is the same to the bit
   const Matrix model = MatrixMultiply(getTransform().matrix, rlGetMatrixTransform());
   if (shader.locs[SHADER_LOC_MATRIX_MODEL] != -1) rlSetUniformMatrix(shader.locs[SHADER_LOC_MATRIX_MODEL], model);
   rlSetUniformMatrix(shader.locs[SHADER_LOC_MATRIX_MVP], MatrixMultiply(MatrixMultiply(model, rlGetMatrixModelview()), rlGetMatrixProjection()));
   rlEnableVertexArray(mesh.vaoId);
   if (mesh.indices) rlDrawVertexArrayElements(0, mesh.triangleCount * 3, nullptr);
   else rlDrawVertexArray(0, mesh.vertexCount);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::endDepthOnly() {
   rlDisableVertexArray();
   rlDisableShader();
}

/////////////////////////////////////////////////////////////////////////////////////////
RenderContext3D::PolygonOffset RenderContext3D::polygonOffset;
void RenderContext3D::setPolygonOffset(const PolygonOffset& offset) {
   if (offset.on != polygonOffset.on) {
      if (offset.on) glEnable(GL_POLYGON_OFFSET_FILL);
      else glDisable(GL_POLYGON_OFFSET_FILL);
   }
   if (offset.factor != polygonOffset.factor || offset.units != polygonOffset.units) glPolygonOffset(offset.factor, offset.units);
   polygonOffset = offset;
}

/////////////////////////////////////////////////////////////////////////////////////////
RenderContext3D::PolygonOffsetScope::PolygonOffsetScope(const ReyMaterial& material, bool reversedZ) {
   if (!material.hasPolygonOffset()) return;
   _active = true;
   rlDrawRenderBatchActive();
   _before = polygonOffset;
   const float sign = reversedZ ? -1.f : 1.f;
   setPolygonOffset({true, sign * material.getPolygonOffsetFactor(), sign * material.getPolygonOffsetUnits()});
}

/////////////////////////////////////////////////////////////////////////////////////////
RenderContext3D::PolygonOffsetScope::~PolygonOffsetScope() {
   if (!_active) return;
   rlDrawRenderBatchActive();
   setPolygonOffset(_before);
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
TriangleBatch3D::TriangleBatch3D(const Transform3D& transform, const TriangleOptions& options)
: _options(options)
{
   rlPushMatrix();
   rlMultMatrixf(MatrixToFloat(transform.matrix));
   if (!_options.cullBackFaces) rlDisableBackfaceCulling();
   if (!_options.depthTest) {
      rlDrawRenderBatchActive(); //(what's batched before it, drawn with depth)
      rlDisableDepthTest();
   }
   rlBegin(RL_TRIANGLES);
}

/////////////////////////////////////////////////////////////////////////////////////////
TriangleBatch3D::~TriangleBatch3D() {
   rlEnd();
   rlDrawRenderBatchActive(); //now, while the options and the transform still hold
   if (!_options.cullBackFaces) rlEnableBackfaceCulling();
   if (!_options.depthTest) rlEnableDepthTest();
   rlPopMatrix();
}

/////////////////////////////////////////////////////////////////////////////////////////
void TriangleBatch3D::add(const ColoredVertex3D& v) {
   rlColor4ub(v.color.r, v.color.g, v.color.b, v.color.a);
   rlVertex3f(v.pos.x, v.pos.y, v.pos.z);
}

/////////////////////////////////////////////////////////////////////////////////////////
void TriangleBatch3D::add(std::span<const ColoredVertex3D> vertices) {
   for (const auto& v : vertices) add(v);
}

namespace {
   /// unit spheres, made once for each detail asked for
   const std::vector<Vec3<float>>& unitSphere(int rings, int slices) {
      static std::map<std::pair<int, int>, std::vector<Vec3<float>>> made;
      auto [at, added] = made.try_emplace({rings, slices});
      if (added) at->second = Shapes3D::sphere(rings, slices);
      return at->second;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void TriangleBatch3D::addSphere(const Vec3<float>& center, float radius, const ColorRGBA& color, int rings, int slices) {
   rlColor4ub(color.r, color.g, color.b, color.a);
   for (const auto& p : unitSphere(rings, slices)) rlVertex3f(center.x + p.x * radius, center.y + p.y * radius, center.z + p.z * radius);
}

/////////////////////////////////////////////////////////////////////////////////////////
void TriangleBatch3D::addBox(const Vec3<float>& center, const Size3<float>& size, const ColorRGBA& color) {
   static const std::vector<Vec3<float>> unit = Shapes3D::box();
   rlColor4ub(color.r, color.g, color.b, color.a);
   for (const auto& p : unit) rlVertex3f(center.x + p.x * size.x, center.y + p.y * size.y, center.z + p.z * size.z);
}

/////////////////////////////////////////////////////////////////////////////////////////
void TriangleBatch3D::addCylinder(const Vec3<float>& a, const Vec3<float>& b, float ra, float rb, const ColorRGBA& color, int slices) {
   rlColor4ub(color.r, color.g, color.b, color.a);
   for (const auto& p : Shapes3D::cylinder(a, b, ra, rb, slices)) rlVertex3f(p.x, p.y, p.z);
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
LineBatch3D::LineBatch3D(const Transform3D& transform) {
   rlPushMatrix();
   rlMultMatrixf(MatrixToFloat(transform.matrix));
   rlBegin(RL_LINES);
}

/////////////////////////////////////////////////////////////////////////////////////////
LineBatch3D::~LineBatch3D() {
   rlEnd();
   rlDrawRenderBatchActive(); //now, while the transform still holds
   rlPopMatrix();
}

/////////////////////////////////////////////////////////////////////////////////////////
void LineBatch3D::add(const Vec3<float>& a, const Vec3<float>& b, const ColorRGBA& color) {
   rlColor4ub(color.r, color.g, color.b, color.a);
   rlVertex3f(a.x, a.y, a.z);
   rlVertex3f(b.x, b.y, b.z);
}

/////////////////////////////////////////////////////////////////////////////////////////
void LineBatch3D::add(std::span<const Vec3<float>> points, const ColorRGBA& color) {
   for (size_t i = 0; i + 1 < points.size(); i += 2) add(points[i], points[i + 1], color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void LineBatch3D::addBoxEdges(const Vec3<float>& center, const std::array<Vec3<float>, 3>& axes, const Vec3<float>& half, const ColorRGBA& color) {
   add(Shapes3D::boxEdges(center, axes, half), color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void LineBatch3D::addCapsuleEdges(const Vec3<float>& a, const Vec3<float>& b, float radius, const ColorRGBA& color, int slices, int rings) {
   add(Shapes3D::capsuleEdges(a, b, radius, slices, rings), color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::setPartColors(std::span<const Vector4> partColors) const {
   static unsigned int texture = 0; //made once there's a GL context, kept for as long as the program runs
   if (!texture) {
      const std::vector<float> clear(MAX_SKINNED_PARTS * 4, 1.0f);
      texture = rlLoadTexture(clear.data(), (int)MAX_SKINNED_PARTS, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, 1);
   }
   const Shader shader = _defaultSkinnedShader->getShader();
   const int count = (int)std::min(partColors.size(), MAX_SKINNED_PARTS);
   const int countAt = _defaultSkinnedShader->location("partCount"), colorsAt = _defaultSkinnedShader->location("partColors");
   if (countAt >= 0) SetShaderValue(shader, countAt, &count, SHADER_UNIFORM_INT);
   if (!count || colorsAt < 0) return;
   rlUpdateTexture(texture, 0, 0, count, 1, PIXELFORMAT_UNCOMPRESSED_R32G32B32A32, partColors.data());
   const int slot = SKIN_PARTS_SLOT;
   SetShaderValue(shader, colorsAt, &slot, SHADER_UNIFORM_INT);
   rlActiveTextureSlot(slot);
   rlEnableTexture(texture);
   rlActiveTextureSlot(0);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::unbindPartColors() {
   rlActiveTextureSlot(SKIN_PARTS_SLOT);
   rlDisableTexture();
   rlActiveTextureSlot(0);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::setLattice(const SkinLattice* lattice) const {
   const Shader shader = _defaultSkinnedShader->getShader();
   const int on = lattice && lattice->texture && lattice->nx >= 2 && lattice->ny >= 2 && lattice->nz >= 2 ? 1 : 0;
   const int onAt = _defaultSkinnedShader->location("latticeOn");
   if (onAt >= 0) SetShaderValue(shader, onAt, &on, SHADER_UNIFORM_INT);
   if (!on) return;
   const int size[3] = {lattice->nx, lattice->ny, lattice->nz};
   const int slot = SKIN_LATTICE_SLOT;
   const int originAt = _defaultSkinnedShader->location("latticeOrigin"), stepAt = _defaultSkinnedShader->location("latticeStep");
   const int sizeAt = _defaultSkinnedShader->location("latticeSize"), movesAt = _defaultSkinnedShader->location("latticeMoves");
   if (originAt >= 0) SetShaderValue(shader, originAt, &lattice->origin, SHADER_UNIFORM_VEC3);
   if (stepAt >= 0) SetShaderValue(shader, stepAt, &lattice->step, SHADER_UNIFORM_VEC3);
   if (sizeAt >= 0) SetShaderValue(shader, sizeAt, size, SHADER_UNIFORM_IVEC3);
   if (movesAt >= 0) SetShaderValue(shader, movesAt, &slot, SHADER_UNIFORM_INT);
   rlActiveTextureSlot(slot);
   rlEnableTexture(lattice->texture);
   rlActiveTextureSlot(0);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RenderContext3D::unbindLattice() {
   rlActiveTextureSlot(SKIN_LATTICE_SLOT);
   rlDisableTexture();
   rlActiveTextureSlot(0);
}
