#include "MeshInstance3D.h"

using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void MeshInstance3D::render3D(RenderContext3D& context) const {
   if (!_mesh) return;
   if (_material) {
      context.drawMesh(*_mesh, *_material);
   } else {
      static const ReyMaterial defaultMaterial;
      context.drawMesh(*_mesh, defaultMaterial);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void MeshInstance3D::setMeshData(const MeshData& data) {
   if (data.empty()) {_mesh = nullptr; return;}
   if (_mesh && _mesh->getCapacity() && _mesh->update(data)) return;
   _mesh = ReyMesh::uploadDynamic(data, data.vertexCount() * 3 / 2 + 768);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<R_FLOAT> MeshInstance3D::intersectRay(const Ray3D& sceneRay) const {
   //cheap bounds test first
   auto boundsHit = Node3D::intersectRay(sceneRay);
   if (!boundsHit) return {};
   if (!_mesh->hasCpuCopy()) return boundsHit; //only its bounds are left to pick against (see ReyMesh::upload)
   auto collision = GetRayCollisionMesh(sceneRay, _mesh->getMesh(), getGlobalTransform().matrix);
   if (collision.hit) return collision.distance;
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
std::optional<R_FLOAT> ModelInstance3D::intersectRay(const Ray3D& sceneRay) const {
   if (!Node3D::intersectRay(sceneRay)) return {};
   const auto& model = _model->getModel();
   auto xform = MatrixMultiply(model.transform, getGlobalTransform().matrix);
   std::optional<R_FLOAT> nearest;
   for (int i = 0; i < model.meshCount; i++) {
      auto collision = GetRayCollisionMesh(sceneRay, model.meshes[i], xform);
      if (collision.hit && (!nearest || collision.distance < nearest.value())) nearest = collision.distance;
   }
   return nearest;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ModelInstance3D::render3D(RenderContext3D& context) const {
   if (_model && *_model) context.drawModel(*_model, _tint);
}
