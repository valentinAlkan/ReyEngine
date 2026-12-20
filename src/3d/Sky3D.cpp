#include "Sky3D.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>
#include "Resources3D.h"
#include "Parallel.h"
#include "rlgl.h"

using namespace ReyEngine;

namespace {
   constexpr float HALF_TURN = std::numbers::pi_v<float>;

   struct Rgb {
      float r, g, b;
      Rgb() = default;
      Rgb(float r, float g, float b): r(r), g(g), b(b){}
      explicit Rgb(const ColorRGBA& c): r(c.r / 255.f), g(c.g / 255.f), b(c.b / 255.f){}
      Rgb operator+(const Rgb& o) const {return {r + o.r, g + o.g, b + o.b};}
      Rgb operator*(float k) const {return {r * k, g * k, b * k};}
      [[nodiscard]] ColorRGBA color() const {
         auto byte = [](float v){return (int)std::lround(std::clamp(v, 0.f, 1.f) * 255);};
         return {byte(r), byte(g), byte(b), 255};
      }
   };
   Rgb mix(const Rgb& a, const Rgb& b, float t){return a * (1 - t) + b * t;}
   float smooth(float lo, float hi, float x){
      const float t = std::clamp((x - lo) / (hi - lo), 0.f, 1.f);
      return t * t * (3 - 2 * t);
   }

   /// value noise: a hash at each whole point, eased between
   struct Noise {
      uint32_t seed;
      [[nodiscard]] float at(int x, int y) const {
         uint32_t h = (uint32_t)x * 0x8da6b343u ^ (uint32_t)y * 0xd8163841u ^ seed * 0xcb1ab31fu;
         h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
         return (float)(h & 0xffffff) / (float)0xffffff;
      }
      [[nodiscard]] float operator()(float x, float y) const {
         const float fx = std::floor(x), fy = std::floor(y);
         const int ix = (int)fx, iy = (int)fy;
         float tx = x - fx, ty = y - fy;
         tx = tx * tx * (3 - 2 * tx);
         ty = ty * ty * (3 - 2 * ty);
         const float a = at(ix, iy), b = at(ix + 1, iy), c = at(ix, iy + 1), d = at(ix + 1, iy + 1);
         return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
      }
      /// octaves of it, each twice as fine and half as strong: from 0 to 1, about 0.5
      [[nodiscard]] float fbm(float x, float y, int octaves) const {
         float sum = 0, weight = 0.5f, total = 0;
         for (int i = 0; i < octaves; i++) {
            sum += (*this)(x, y) * weight;
            total += weight;
            weight *= 0.5f;
            const float nx = x * 1.6f - y * 1.2f + 17.3f, ny = x * 1.2f + y * 1.6f - 9.1f; //(turned, so the grid doesn't show)
            x = nx; y = ny;
         }
         return sum / total;
      }
   };
}

/////////////////////////////////////////////////////////////////////////////////////////
Vec3<float> ReyEngine::skyDirection(float u, float v) {
   const float yaw = u * 2 * HALF_TURN;
   const float elevation = (0.5f - v) * HALF_TURN;
   const float across = std::cos(elevation);
   return {std::sin(yaw) * across, std::sin(elevation), -std::cos(yaw) * across};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ColorRGBA> ReyEngine::paintSky(const SkyLook& look, int width, int height) {
   std::vector<ColorRGBA> pixels((size_t)width * (size_t)height);
   const Vec3<float> toSun = look.toSun.normalize().value_or(Vec3<float>(0, 1, 0));
   const float sunCos = std::cos(look.sunDegrees * 0.5f * HALF_TURN / 180);
   const float edgeCos = std::cos(look.sunDegrees * 0.8f * HALF_TURN / 180);
   const Rgb zenith(look.zenith), horizon(look.horizon), below(look.below), sun(look.sun);
   const Rgb lit(look.cloudLit), shade(look.cloudShade);
   const Noise noise{look.seed};
   // which way the light comes across the clouds' layer (for their shading)
   const float sunFlat = std::sqrt(toSun.x * toSun.x + toSun.z * toSun.z);
   const float sunX = sunFlat > 1e-4f ? toSun.x / sunFlat : 0, sunZ = sunFlat > 1e-4f ? toSun.z / sunFlat : 0;
   parallelFor((size_t)std::max(0, height), [&](size_t row){
      const float v = ((float)row + 0.5f) / (float)height;
      for (int col = 0; col < width; col++) {
         const Vec3<float> d = skyDirection(((float)col + 0.5f) / (float)width, v);
         const float up = d.y;
         Rgb c;
         if (up < 0) {
            // under the horizon: the haze, then what's below
            c = mix(horizon, below, smooth(0, 0.02f, -up));
         } else {
            c = mix(horizon, zenith, std::pow(up, 0.5f));
            // about the sun, brighter; and the haze at the horizon, brighter toward it
            const float toward = std::max(0.f, d.dot(toSun));
            c = c + sun * (look.glow * (0.25f * std::pow(toward, 6.f) + 0.6f * std::pow(toward, 90.f)));
            // clouds: a layer overhead, seen in perspective (bunched up toward the horizon, thinning into its haze)
            if (look.cloudCover > 0 && up > 0.005f) {
               const float k = 2.6f / ((up + 0.1f) * look.cloudScale);
               const float x = d.x * k, z = d.z * k;
               const float warp = noise.fbm(x * 0.5f + 31, z * 0.5f - 12, 3);
               const float n = noise.fbm(x + warp * 0.8f, z + warp * 0.8f, 6);
               const float threshold = 1 - look.cloudCover;
               float density = smooth(threshold * 0.85f, threshold * 0.85f + 0.12f, n);
               density *= smooth(0.0f, 0.18f, up);
               if (density > 0) {
                  // lit where the cloud thins toward the sun; shaded where it's thick
                  const float toLight = noise.fbm(x + warp * 0.8f + sunX * 0.1f, z + warp * 0.8f + sunZ * 0.1f, 6);
                  const float light = std::clamp(0.62f + (n - toLight) * 5 - (n - threshold) * 0.6f, 0.f, 1.f);
                  Rgb cloud = mix(shade, lit, light);
                  cloud = cloud + sun * (0.35f * std::pow(toward, 12.f)); //(edges lit by the sun behind)
                  c = mix(c, cloud, std::min(1.f, density * 0.95f));
               }
            }
            // the sun's disc, over all of it
            const float cosine = d.dot(toSun);
            if (cosine > edgeCos) c = mix(c, sun * 1.1f, smooth(edgeCos, sunCos, cosine));
         }
         pixels[row * (size_t)width + (size_t)col] = c.color();
      }
   });
   return pixels;
}

/////////////////////////////////////////////////////////////////////////////////////////
struct Sky3D::Picture {
   SkyLook look;
   std::shared_ptr<ReyMesh> mesh;
   std::shared_ptr<ReyTexture> texture;
   Material material{};
   Picture() = default;
   Picture(const Picture&) = delete;
   ~Picture(){if (material.maps) MemFree(material.maps);} //(not UnloadMaterial: the texture's the ReyTexture's to free)
};

/////////////////////////////////////////////////////////////////////////////////////////
void Sky3D::render3D(RenderContext3D& context) const {
   if (!_picture) {
      // painted once for each look, the last few looks' pictures kept (about 11 MB each) for the next sky of the look
      constexpr size_t KEPT = 6;
      static auto& painted = *new std::vector<std::shared_ptr<Picture>>; //(never freed: the window's gone before it could be)
      for (auto it = painted.begin(); it != painted.end(); ++it) {
         if ((*it)->look != _look) continue;
         std::rotate(it, it + 1, painted.end()); //(the last used last)
         _picture = painted.back();
         break;
      }
      if (!_picture) {
         auto picture = std::make_shared<Picture>();
         picture->look = _look;
         std::vector<ColorRGBA> pixels = paintSky(_look, WIDTH, HEIGHT);
         Image image{pixels.data(), WIDTH, HEIGHT, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
         Texture2D texture = LoadTextureFromImage(image);
         GenTextureMipmaps(&texture);
         SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
         SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
         picture->texture = std::make_shared<ReyTexture>(texture);
         // a ball about the eye, seen from inside, its picture on it as paintSky lays it out
         constexpr int SLICES = 64, RINGS = 32;
         MeshData data;
         auto corner = [&](int slice, int ring){
            const float u = (float)slice / SLICES, v = (float)ring / RINGS;
            const Vec3<float> d = skyDirection(u, v);
            data.positions.emplace_back(d.x, d.y, d.z);
            data.texcoords.emplace_back(u, v);
         };
         for (int ring = 0; ring < RINGS; ring++) {
            for (int slice = 0; slice < SLICES; slice++) {
               // (counterclockwise seen from inside)
               corner(slice, ring); corner(slice + 1, ring); corner(slice, ring + 1);
               corner(slice + 1, ring); corner(slice + 1, ring + 1); corner(slice, ring + 1);
            }
         }
         picture->mesh = ReyMesh::upload(data);
         picture->material = LoadMaterialDefault();
         picture->material.maps[MATERIAL_MAP_DIFFUSE].texture = picture->texture->getTexture();
         if (painted.size() >= KEPT) painted.erase(painted.begin());
         painted.push_back(picture);
         _picture = picture;
      }
   }
   // about the eye, nearer than anything's cut off, behind everything: written nowhere in depth, tested against nothing
   constexpr float RADIUS = 100;
   const Vec3<float> eye = context.getEye();
   const Matrix at = MatrixMultiply(MatrixScale(RADIUS, RADIUS, RADIUS), MatrixTranslate(eye.x, eye.y, eye.z));
   rlDrawRenderBatchActive();
   rlDisableDepthMask();
   rlDisableDepthTest();
   rlDisableBackfaceCulling();
   DrawMesh(_picture->mesh->getMesh(), _picture->material, at);
   rlEnableBackfaceCulling();
   rlEnableDepthTest();
   rlEnableDepthMask();
}
