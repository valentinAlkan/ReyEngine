#include "SkinnedModel3D.h"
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
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<std::shared_ptr<SkinnedModel3D>, std::string> SkinnedModel3D::upload(const SkinnedModelData& data) {
   if (!data.skeleton) return std::unexpected(std::string("no skeleton"));
   if (data.skeleton->size() > MAX_BONES) return std::unexpected("more than " + std::to_string(MAX_BONES) + " bones");
   std::shared_ptr<SkinnedModel3D> model(new SkinnedModel3D);
   model->_skeleton = data.skeleton;
   model->_clips.assign(data.clips.begin(), data.clips.end());
   std::optional<Box<float>> bounds;
   for (const SkinnedMeshData& part : data.meshes) {
      auto mesh = uploadPart(part);
      if (!mesh) return std::unexpected(mesh.error());
      const auto& c = part.baseColor;
      auto material = std::make_shared<ReyMaterial>(ColorRGBA((unsigned char)(c[0] * 255 + 0.5f), (unsigned char)(c[1] * 255 + 0.5f), (unsigned char)(c[2] * 255 + 0.5f), (unsigned char)(c[3] * 255 + 0.5f)));
      const Box<float> b = (*mesh)->getBoundingBox();
      if (!bounds) {
         bounds = b;
      } else {
         const auto low = Vec3<float>(std::min(bounds->x, b.x), std::min(bounds->y, b.y), std::min(bounds->z, b.z));
         const auto high = Vec3<float>(std::max(bounds->x + bounds->width, b.x + b.width), std::max(bounds->y + bounds->height, b.y + b.height), std::max(bounds->z + bounds->depth, b.z + b.depth));
         bounds = Box<float>(Pos3<float>(low), Size3<float>(high - low));
      }
      model->_parts.push_back({part.name, std::move(*mesh), std::move(material)});
   }
   model->_bounds = bounds.value_or(Box<float>());
   return model;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<std::shared_ptr<SkinnedModel3D>, std::string> SkinnedModel3D::load(const std::filesystem::path& path, const GltfImportOptions& options) {
   auto data = importGltf(path, options);
   if (!data) return std::unexpected(data.error());
   auto model = upload(*data);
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
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setRestPose() {
   setPose(_model->getSkeleton()->restModel());
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::setPartColor(size_t part, const ColorRGBA& color) {
   auto& material = _partMaterial.at(part);
   if (!material) material = std::make_shared<ReyMaterial>(color);
   else material->setColor(color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void SkinnedModelInstance3D::render3D(RenderContext3D& context) const {
   const auto& parts = _model->getParts();
   for (size_t i = 0; i < parts.size(); i++) {
      if (!_partVisible[i]) continue;
      context.drawSkinnedMesh(*parts[i].mesh, _partMaterial[i] ? *_partMaterial[i] : *parts[i].material, _skinning);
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
