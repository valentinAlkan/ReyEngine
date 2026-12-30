#include "SkinnedModel3D.h"
#include <algorithm>
#include <cstring>
#include "rlgl.h"

using namespace ReyEngine;
using namespace ReyEngine::Animation3D;

namespace {
   /// raylib's Matrix names its elements column major, as Mat4 keeps them (m[column * 4 + row])
   Matrix toRaylib(const Mat4& a){
      Matrix m;
      m.m0 = a.m[0]; m.m1 = a.m[1]; m.m2 = a.m[2]; m.m3 = a.m[3];
      m.m4 = a.m[4]; m.m5 = a.m[5]; m.m6 = a.m[6]; m.m7 = a.m[7];
      m.m8 = a.m[8]; m.m9 = a.m[9]; m.m10 = a.m[10]; m.m11 = a.m[11];
      m.m12 = a.m[12]; m.m13 = a.m[13]; m.m14 = a.m[14]; m.m15 = a.m[15];
      return m;
   }

   template <typename T>
   T* copy(const void* source, size_t bytes){
      T* out = (T*)MemAlloc((unsigned int)bytes);
      std::memcpy(out, source, bytes);
      return out;
   }

   /// a part's mesh, indexed, with its bones and weights, uploaded (and its CPU copy let go)
   std::expected<std::shared_ptr<ReyMesh>, std::string> uploadPart(const SkinnedMeshData& part){
      const size_t n = part.vertexCount();
      if (n == 0 || part.indices.empty()) return std::unexpected(part.name + " is empty");
      if (n > 65536) return std::unexpected(part.name + " has more vertices than 16 bit indices reach");
      Mesh mesh = {};
      mesh.vertexCount = (int)n;
      mesh.triangleCount = (int)(part.indices.size() / 3);
      mesh.vertices = copy<float>(part.positions.data(), n * sizeof(V3));
      if (!part.normals.empty()) mesh.normals = copy<float>(part.normals.data(), n * sizeof(V3));
      std::vector<std::array<float, 2>> zeros(part.texcoords.empty() ? n : 0);
      mesh.texcoords = copy<float>((part.texcoords.empty() ? zeros : part.texcoords).data(), n * 2 * sizeof(float));
      mesh.indices = (unsigned short*)MemAlloc((unsigned int)(part.indices.size() * sizeof(unsigned short)));
      for (size_t i = 0; i < part.indices.size(); i++) mesh.indices[i] = (unsigned short)part.indices[i];
      mesh.boneIds = (unsigned char*)MemAlloc((unsigned int)(n * 4));
      for (size_t v = 0; v < n; v++) for (int k = 0; k < 4; k++) mesh.boneIds[v * 4 + k] = (unsigned char)part.joints[v][k];
      mesh.boneWeights = copy<float>(part.weights.data(), n * 4 * sizeof(float));
      UploadMesh(&mesh, false);
      // The GPU has it: let the CPU copy go (UnloadMesh, later, frees what's left), but for the indices: DrawMesh draws
      // indexed only while the mesh still has them.
      for (void** a : {(void**)&mesh.vertices, (void**)&mesh.normals, (void**)&mesh.texcoords, (void**)&mesh.boneIds, (void**)&mesh.boneWeights}) {
         MemFree(*a);
         *a = nullptr;
      }
      V3 low = part.positions.front(), high = low;
      for (const V3& p : part.positions) {
         low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
         high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
      }
      return ReyMesh::adopt(mesh, Box<float>(Pos3<float>(low), Size3<float>(high - low)));
   }

   /// every part in one mesh, in order, each vertex's part in its colour's red (low byte) and green channels; none if they're too many, of too
   /// many vertices for 16 bit indices, or any is without normals (each part's mesh is drawn then)
   std::shared_ptr<ReyMesh> uploadMerged(const std::vector<SkinnedMeshData>& parts, std::vector<std::array<int, 2>>& runs){
      if (parts.size() < 2 || parts.size() > RenderContext3D::MAX_SKINNED_PARTS) return {};
      size_t n = 0, indices = 0;
      for (const auto& part : parts) {
         if (part.normals.empty() || part.vertexCount() == 0) return {};
         n += part.vertexCount();
         indices += part.indices.size();
      }
      if (n > 65536) return {};
      Mesh mesh = {};
      mesh.vertexCount = (int)n;
      mesh.triangleCount = (int)(indices / 3);
      mesh.vertices = (float*)MemAlloc((unsigned int)(n * 3 * sizeof(float)));
      mesh.normals = (float*)MemAlloc((unsigned int)(n * 3 * sizeof(float)));
      mesh.texcoords = (float*)MemAlloc((unsigned int)(n * 2 * sizeof(float)));
      mesh.colors = (unsigned char*)MemAlloc((unsigned int)(n * 4));
      mesh.boneIds = (unsigned char*)MemAlloc((unsigned int)(n * 4));
      mesh.boneWeights = (float*)MemAlloc((unsigned int)(n * 4 * sizeof(float)));
      mesh.indices = (unsigned short*)MemAlloc((unsigned int)(indices * sizeof(unsigned short)));
      size_t v = 0, i = 0;
      V3 low = parts.front().positions.front(), high = low;
      runs.clear();
      for (size_t p = 0; p < parts.size(); p++) {
         const auto& part = parts[p];
         runs.push_back({(int)i, (int)part.indices.size()});
         for (size_t k = 0; k < part.indices.size(); k++) mesh.indices[i++] = (unsigned short)(v + part.indices[k]);
         for (size_t k = 0; k < part.vertexCount(); k++, v++) {
            const V3& a = part.positions[k];
            const V3& b = part.normals[k];
            mesh.vertices[v * 3] = a.x; mesh.vertices[v * 3 + 1] = a.y; mesh.vertices[v * 3 + 2] = a.z;
            mesh.normals[v * 3] = b.x; mesh.normals[v * 3 + 1] = b.y; mesh.normals[v * 3 + 2] = b.z;
            mesh.texcoords[v * 2] = part.texcoords.empty() ? 0.f : part.texcoords[k][0];
            mesh.texcoords[v * 2 + 1] = part.texcoords.empty() ? 0.f : part.texcoords[k][1];
            mesh.colors[v * 4] = (unsigned char)(p & 255); mesh.colors[v * 4 + 1] = (unsigned char)(p >> 8); mesh.colors[v * 4 + 2] = 0; mesh.colors[v * 4 + 3] = 255;
            for (int j = 0; j < 4; j++) {
               mesh.boneIds[v * 4 + j] = (unsigned char)part.joints[k][j];
               mesh.boneWeights[v * 4 + j] = part.weights[k][j];
            }
            low = {std::min(low.x, a.x), std::min(low.y, a.y), std::min(low.z, a.z)};
            high = {std::max(high.x, a.x), std::max(high.y, a.y), std::max(high.z, a.z)};
         }
      }
      UploadMesh(&mesh, false);
      // (as uploadPart: the GPU has it, but for the indices)
      for (void** a : {(void**)&mesh.vertices, (void**)&mesh.normals, (void**)&mesh.texcoords, (void**)&mesh.colors, (void**)&mesh.boneIds, (void**)&mesh.boneWeights}) {
         MemFree(*a);
         *a = nullptr;
      }
      return ReyMesh::adopt(mesh, Box<float>(Pos3<float>(low), Size3<float>(high - low)));
   }

   /// an image decoded, as 8 bit RGBA
   std::expected<Image, std::string> decode(const SkinnedImage& image){
      std::string type = ".png";
      if (image.mimeType == "image/jpeg") type = ".jpg";
      else if (image.mimeType == "image/bmp") type = ".bmp";
      else if (image.mimeType == "image/tga") type = ".tga";
      Image decoded = LoadImageFromMemory(type.c_str(), (const unsigned char*)image.bytes.data(), (int)image.bytes.size());
      if (!decoded.data || decoded.width <= 0 || decoded.height <= 0) {
         if (decoded.data) UnloadImage(decoded);
         return std::unexpected("an image (" + (image.mimeType.empty() ? std::string("of no type given") : image.mimeType) + ") can't be read");
      }
      ImageFormat(&decoded, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
      return decoded;
   }

   /// a part's colour over its surface (its texture's texels at each triangle's middle, by area; white without one),
   /// and its area
   std::pair<std::array<float, 3>, float> meanOf(const SkinnedMeshData& part, const Image* image){
      double sum[3] = {0, 0, 0}, area = 0;
      for (size_t t = 0; t + 2 < part.indices.size(); t += 3) {
         const V3& a = part.positions[part.indices[t]];
         const V3& b = part.positions[part.indices[t + 1]];
         const V3& c = part.positions[part.indices[t + 2]];
         const double each = (b - a).cross(c - a).magnitude() * 0.5;
         float texel[3] = {1, 1, 1};
         if (image && part.texcoords.size() == part.vertexCount()) {
            float u = 0, v = 0;
            for (int k = 0; k < 3; k++) {u += part.texcoords[part.indices[t + k]][0] / 3; v += part.texcoords[part.indices[t + k]][1] / 3;}
            const int x = std::clamp((int)(std::clamp(u, 0.f, 1.f) * (float)image->width), 0, image->width - 1);
            const int y = std::clamp((int)(std::clamp(v, 0.f, 1.f) * (float)image->height), 0, image->height - 1);
            const unsigned char* px = (const unsigned char*)image->data + ((size_t)y * (size_t)image->width + (size_t)x) * 4;
            for (int k = 0; k < 3; k++) texel[k] = (float)px[k] / 255.f;
         }
         for (int k = 0; k < 3; k++) sum[k] += texel[k] * each;
         area += each;
      }
      if (area <= 0) return {{1, 1, 1}, 0};
      return {{(float)(sum[0] / area), (float)(sum[1] / area), (float)(sum[2] / area)}, (float)area};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::array<float, 2> SkinnedModel3D::atlasCoordinate(const std::vector<std::array<int, 2>>& images, int image, std::array<float, 2> uv) {
   int wide = 1, high = ATLAS_WHITE_ROWS, above = 0;
   for (size_t i = 0; i < images.size(); i++) {
      wide = std::max(wide, images[i][0]);
      high += images[i][1];
      if ((int)i < image) above += images[i][1];
   }
   if (image < 0 || image >= (int)images.size()) return {0.5f, ((float)(high - ATLAS_WHITE_ROWS) + ATLAS_WHITE_ROWS * 0.5f) / (float)high};
   const float u = std::clamp(uv[0], 0.f, 1.f), v = std::clamp(uv[1], 0.f, 1.f);
   return {u * (float)images[(size_t)image][0] / (float)wide, ((float)above + v * (float)images[(size_t)image][1]) / (float)high};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<std::shared_ptr<SkinnedModel3D>, std::string> SkinnedModel3D::upload(const SkinnedModelData& data, TextureFilter filter) {
   if (!data.skeleton) return std::unexpected(std::string("no skeleton"));
   if (data.skeleton->size() > MAX_BONES) return std::unexpected("more than " + std::to_string(MAX_BONES) + " bones");
   std::shared_ptr<SkinnedModel3D> model(new SkinnedModel3D);
   model->_skeleton = data.skeleton;
   model->_clips.assign(data.clips.begin(), data.clips.end());
   // the images, if any part has one, in one texture: one under another, white under them; each part's texture
   // coordinates moved to where its image went (to the white, for a part without one)
   const SkinnedModelData* source = &data;
   SkinnedModelData moved;
   std::vector<std::pair<std::array<float, 3>, float>> means; //(each part's, as its texture has it)
   const bool textured = std::any_of(data.meshes.begin(), data.meshes.end(), [&](const SkinnedMeshData& m){return m.image >= 0 && m.image < (int)data.images.size();});
   if (textured) {
      std::vector<Image> images;
      std::vector<std::array<int, 2>> sizes;
      for (const SkinnedImage& image : data.images) {
         auto decoded = decode(image);
         if (!decoded) {
            for (Image& i : images) UnloadImage(i);
            return std::unexpected(decoded.error());
         }
         images.push_back(*decoded);
         sizes.push_back({decoded->width, decoded->height});
      }
      int wide = 1, high = ATLAS_WHITE_ROWS;
      for (const auto& size : sizes) {wide = std::max(wide, size[0]); high += size[1];}
      std::vector<unsigned char> pixels((size_t)wide * (size_t)high * 4, 255);
      for (const SkinnedMeshData& part : data.meshes) {
         const bool has = part.image >= 0 && part.image < (int)images.size();
         means.push_back(meanOf(part, has ? &images[(size_t)part.image] : nullptr));
      }
      int row = 0;
      for (const Image& image : images) {
         for (int y = 0; y < image.height; y++) {
            std::memcpy(&pixels[((size_t)(row + y) * (size_t)wide) * 4], (const unsigned char*)image.data + (size_t)y * (size_t)image.width * 4, (size_t)image.width * 4);
         }
         row += image.height;
         UnloadImage(image);
      }
      Image atlas{pixels.data(), wide, high, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
      Texture2D texture = LoadTextureFromImage(atlas);
      if (texture.id == 0) return std::unexpected(std::string("its texture can't be made"));
      GenTextureMipmaps(&texture);
      SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
      if (filter == TextureFilter::NEAREST) {
         // sharp texels close up; further off, mipmaps blended (raylib's point filter would switch between them)
         rlTextureParameters(texture.id, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
         rlTextureParameters(texture.id, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST_MIP_LINEAR);
      } else {
         SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
         SetTextureFilter(texture, TEXTURE_FILTER_ANISOTROPIC_8X);
      }
      model->_texture = std::make_shared<ReyTexture>(texture);
      model->_atlasImages = sizes;
      model->_mergedMaterial = std::make_shared<ReyMaterial>();
      model->_mergedMaterial->setTexture(model->_texture);
      moved.meshes = data.meshes;
      for (SkinnedMeshData& part : moved.meshes) {
         const int image = part.image >= 0 && part.image < (int)sizes.size() ? part.image : -1;
         if (part.texcoords.empty()) part.texcoords.resize(part.vertexCount(), {0.f, 0.f});
         for (auto& uv : part.texcoords) uv = atlasCoordinate(sizes, image, uv);
      }
      source = &moved;
   }
   if (means.empty()) for (const SkinnedMeshData& part : data.meshes) means.push_back(meanOf(part, nullptr));
   std::optional<Box<float>> bounds;
   for (size_t index = 0; index < source->meshes.size(); index++) {
      const SkinnedMeshData& part = source->meshes[index];
      auto mesh = uploadPart(part);
      if (!mesh) return std::unexpected(mesh.error());
      const auto& c = part.baseColor;
      auto material = std::make_shared<ReyMaterial>(ColorRGBA((unsigned char)(c[0] * 255 + 0.5f), (unsigned char)(c[1] * 255 + 0.5f), (unsigned char)(c[2] * 255 + 0.5f), (unsigned char)(c[3] * 255 + 0.5f)));
      if (model->_texture && part.image >= 0) material->setTexture(model->_texture);
      const Box<float> b = (*mesh)->getBoundingBox();
      if (!bounds) {
         bounds = b;
      } else {
         const auto low = Vec3<float>(std::min(bounds->x, b.x), std::min(bounds->y, b.y), std::min(bounds->z, b.z));
         const auto high = Vec3<float>(std::max(bounds->x + bounds->width, b.x + b.width), std::max(bounds->y + bounds->height, b.y + b.height), std::max(bounds->z + bounds->depth, b.z + b.depth));
         bounds = Box<float>(Pos3<float>(low), Size3<float>(high - low));
      }
      const auto& [texel, area] = means[index];
      const auto channel = [](float v){return (unsigned char)(std::clamp(v, 0.f, 1.f) * 255 + 0.5f);};
      const ColorRGBA mean(channel(texel[0] * c[0]), channel(texel[1] * c[1]), channel(texel[2] * c[2]), channel(c[3]));
      model->_parts.push_back({part.name, std::move(*mesh), std::move(material), mean, area});
   }
   model->_merged = uploadMerged(source->meshes, model->_mergedRuns);
   model->_bounds = bounds.value_or(Box<float>());
   model->_boneBounds = boneBounds(data);
   return model;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<std::optional<Box<float>>> SkinnedModel3D::boneBounds(const SkinnedModelData& data) {
   if (!data.skeleton) return {};
   // each bone's box: around the vertices it moves, in its space as bound
   const Skeleton& skeleton = *data.skeleton;
   std::vector<std::optional<std::pair<V3, V3>>> range(skeleton.size()); //low, high
   for (const SkinnedMeshData& part : data.meshes) {
      for (size_t v = 0; v < part.vertexCount(); v++) {
         for (int k = 0; k < 4; k++) {
            if (part.weights[v][k] <= 0) continue;
            const size_t bone = part.joints[v][k];
            if (bone >= skeleton.size()) continue;
            const V3 p = skeleton.bone(bone).inverseBind.point(part.positions[v]);
            auto& r = range[bone];
            if (!r) r = std::pair{p, p};
            else r = std::pair{r->first.min(p), r->second.max(p)};
         }
      }
   }
   std::vector<std::optional<Box<float>>> boxes(skeleton.size());
   for (size_t b = 0; b < skeleton.size(); b++) {
      if (range[b]) boxes[b] = Box<float>(Pos3<float>(range[b]->first), Size3<float>(range[b]->second - range[b]->first));
   }
   return boxes;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Box<float>> SkinnedModel3D::boundsInPose(const std::vector<std::optional<Box<float>>>& boneBounds, const std::vector<Mat4>& model) {
   std::optional<std::pair<V3, V3>> all;
   for (size_t b = 0; b < boneBounds.size() && b < model.size(); b++) {
      if (!boneBounds[b]) continue;
      // the bone's box moved by the bone: its centre moved, and its half size along each of the bone's axes, as they lie
      const Mat4& m = model[b];
      const V3 c = m.point(boneBounds[b]->center());
      const V3 h = V3(boneBounds[b]->size()) * 0.5f;
      const V3 reach(h.x * std::abs(m.m[0]) + h.y * std::abs(m.m[4]) + h.z * std::abs(m.m[8]),
                     h.x * std::abs(m.m[1]) + h.y * std::abs(m.m[5]) + h.z * std::abs(m.m[9]),
                     h.x * std::abs(m.m[2]) + h.y * std::abs(m.m[6]) + h.z * std::abs(m.m[10]));
      const V3 low = c - reach, high = c + reach;
      if (!all) all = std::pair{low, high};
      else all = std::pair{all->first.min(low), all->second.max(high)};
   }
   if (!all) return {};
   return Box<float>(Pos3<float>(all->first), Size3<float>(all->second - all->first));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<std::shared_ptr<SkinnedModel3D>, std::string> SkinnedModel3D::load(const std::filesystem::path& path, const GltfImportOptions& options, TextureFilter filter) {
   auto data = importGltf(path, options);
   if (!data) return std::unexpected(data.error());
   auto model = upload(*data, filter);
   if (!model) return std::unexpected(path.string() + ": " + model.error());
   return model;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<const AnimationClip> SkinnedModel3D::getClip(const std::string& name) const {
   for (auto& c : _clips) if (c->name == name) return c;
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<size_t> SkinnedModel3D::findPart(const std::string& name) const {
   for (size_t i = 0; i < _parts.size(); i++) if (_parts[i].name == name) return i;
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
SkinnedModelInstance3D::SkinnedModelInstance3D(std::shared_ptr<SkinnedModel3D> model)
: _model(std::move(model))
, _partVisible(_model->getParts().size(), true)
, _partMaterial(_model->getParts().size())
{
   setRestPose();
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setPose(const std::vector<Mat4>& model) {
   const Skeleton& skeleton = *_model->getSkeleton();
   if (model.size() != skeleton.size()) return; //another skeleton's
   _pose = model;
   _skinning.resize(skeleton.size());
   for (size_t i = 0; i < skeleton.size(); i++) _skinning[i] = toRaylib(model[i] * skeleton.bone(i).inverseBind);
   _bounds = _model->boundsInPose(model);
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setRestPose() {
   setPose(_model->getSkeleton()->restModel());
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setPartColor(size_t part, const ColorRGBA& color) {
   auto& material = _partMaterial.at(part);
   if (!material) {
      material = std::make_shared<ReyMaterial>(color);
      material->setTexture(_model->getParts().at(part).material->getTexture());
   } else {
      material->setColor(color);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::render3D(RenderContext3D& context) const {
   const auto& parts = _model->getParts();
   // its lattice uploaded as it's changed (as a float texture, a texel a grid point), drawn with it once it has one
   if (_latticeChanged) {
      _latticeChanged = false;
      const int high = _lattice.ny * _lattice.nz;
      if (_latticeMoves.empty()) {
         if (_lattice.texture) rlUnloadTexture(_lattice.texture);
         _lattice.texture = 0;
      } else if (_lattice.texture && _latticeSize[0] == _lattice.nx && _latticeSize[1] == high) {
         rlUpdateTexture(_lattice.texture, 0, 0, _lattice.nx, high, PIXELFORMAT_UNCOMPRESSED_R32G32B32, _latticeMoves.data());
      } else {
         if (_lattice.texture) rlUnloadTexture(_lattice.texture);
         _lattice.texture = rlLoadTexture(_latticeMoves.data(), _lattice.nx, high, PIXELFORMAT_UNCOMPRESSED_R32G32B32, 1);
         _latticeSize[0] = _lattice.nx;
         _latticeSize[1] = high;
      }
   }
   const RenderContext3D::SkinLattice* lattice = _lattice.texture ? &_lattice : nullptr;
   // One draw for the whole model where it can be (each part a draw costs about as much as a whole model): each part's
   // colour, as its material's would be, white the material's (with the model's texture, if it has one: the parts
   // without one sample its white); only when no part's material is more than a colour, and the model's texture.
   static const ReyMaterial plainWhite;
   const ReyMaterial& white = _model->_mergedMaterial ? *_model->_mergedMaterial : plainWhite;
   bool merged = _merging && _model->getMergedMesh();
   bool any = false;
   _partColors.resize(parts.size());
   for (size_t i = 0; i < parts.size() && merged; i++) {
      const ReyMaterial& material = _partMaterial[i] ? *_partMaterial[i] : *parts[i].material;
      const Color finish = material.getMaterial().maps[MATERIAL_MAP_SPECULAR].color, plain = white.getMaterial().maps[MATERIAL_MAP_SPECULAR].color;
      if (material.getShader() || (material.getTexture() && material.getTexture() != _model->_texture) || material.hasPolygonOffset() || finish.r != plain.r || finish.g != plain.g || finish.b != plain.b || finish.a != plain.a) {merged = false; break;}
      const Color c = material.getMaterial().maps[MATERIAL_MAP_DIFFUSE].color;
      any |= _partVisible[i];
      _partColors[i] = _partVisible[i] ? Vector4{(float)c.r / 255.0f, (float)c.g / 255.0f, (float)c.b / 255.0f, (float)c.a / 255.0f} : Vector4{0, 0, 0, -1};
   }
   if (merged) {
      // only the parts shown (a gib: one or two of a body's): their runs of the merged mesh's indices, those next to each
      // other as one, so the vertices of the parts hidden aren't worked through at all (in every pass)
      _runs.clear();
      const auto& runs = _model->_mergedRuns;
      bool all = runs.size() == parts.size();
      for (size_t i = 0; i < parts.size() && all; i++) {
         if (!_partVisible[i] || runs[i][1] == 0) continue;
         if (!_runs.empty() && _runs.back()[0] + _runs.back()[1] == runs[i][0]) _runs.back()[1] += runs[i][1];
         else _runs.push_back(runs[i]);
      }
      if (_runs.size() == 1 && _runs.front()[0] == 0 && (size_t)_runs.front()[1] == (size_t)_model->getMergedMesh()->getMesh().triangleCount * 3) _runs.clear(); //(all of it)
      if (any) context.drawSkinnedParts(*_model->getMergedMesh(), white, _skinning, _partColors, lattice, _runs);
   } else {
      for (size_t i = 0; i < parts.size(); i++) {
         if (!_partVisible[i]) continue;
         context.drawSkinnedMesh(*parts[i].mesh, _partMaterial[i] ? *_partMaterial[i] : *parts[i].material, _skinning, lattice);
      }
   }
   if (_showSkeleton) {
      // over everything: drawn now, without the depth test
      const Transform3D transform = context.getTransform();
      const Skeleton& skeleton = *_model->getSkeleton();
      rlDrawRenderBatchActive();
      rlDisableDepthTest();
      for (size_t i = 0; i < skeleton.size(); i++) {
         const V3 at = _pose[i].translation();
         const Vector3 here = (Vector3)transform.transform({at.x, at.y, at.z});
         DrawSphere(here, 0.015f, YELLOW);
         const int parent = skeleton.bone(i).parent;
         if (parent == NO_BONE) continue;
         const V3 p = _pose[(size_t)parent].translation();
         DrawLine3D((Vector3)transform.transform({p.x, p.y, p.z}), here, ORANGE);
      }
      rlDrawRenderBatchActive();
      rlEnableDepthTest();
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
SkinnedModelInstance3D::~SkinnedModelInstance3D() {
   if (_lattice.texture && IsWindowReady()) rlUnloadTexture(_lattice.texture);
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setLattice(const Vec3<float>& origin, const Vec3<float>& step, int nx, int ny, int nz, const std::vector<Vec3<float>>& moves) {
   if (nx < 2 || ny < 2 || nz < 2 || moves.size() != (size_t)nx * (size_t)ny * (size_t)nz) {clearLattice(); return;}
   _lattice.origin = {origin.x, origin.y, origin.z};
   _lattice.step = {step.x, step.y, step.z};
   _lattice.nx = nx;
   _lattice.ny = ny;
   _lattice.nz = nz;
   _latticeMoves.clear();
   _latticeMoves.reserve(moves.size() * 3);
   for (const auto& m : moves) {
      _latticeMoves.push_back(m.x);
      _latticeMoves.push_back(m.y);
      _latticeMoves.push_back(m.z);
   }
   _latticeChanged = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::clearLattice() {
   if (_latticeMoves.empty() && !_lattice.texture) return;
   _latticeMoves.clear();
   _latticeChanged = true;
}