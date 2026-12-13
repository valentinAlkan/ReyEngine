#include "Particles3D.h"

using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void Particles3D::render3D(RenderContext3D& context) const {
   if (_particles.empty()) return;
   // those the camera can see (all, if it isn't culling)
   const Transform3D toScene = context.getTransform();
   const auto& frustum = context.getFrustum();
   const float scale = Frustum3D::largestScale(toScene.matrix);
   std::vector<size_t> seen;
   seen.reserve(_particles.size());
   for (size_t i = 0; i < _particles.size(); i++) {
      const Particle& p = _particles[i];
      if (getBlend() != Blend3D::OPAQUE && p.color.a == 0) continue; //(shows nothing, alpha or added)
      if (frustum && !frustum->mayShow(toScene.transform(p.at), p.radius * scale)) continue;
      seen.push_back(i);
   }
   if (seen.empty()) return;
   auto batch = context.beginTriangles();
   if (getBlend() == Blend3D::OPAQUE) {
      for (size_t i : seen) batch.addSphere(_particles[i].at, _particles[i].radius, _particles[i].color, _rings, _slices);
      return;
   }
   // see-through: the furthest first, so the nearer are blended over them (the eye in its own space, to sort by)
   const Vec3<float> eye = toScene.inverse().transform(context.getEye());
   std::vector<Vec3<float>> at(seen.size());
   for (size_t k = 0; k < seen.size(); k++) at[k] = _particles[seen[k]].at;
   for (size_t k : Shapes3D::backToFront(at, eye)) {
      const Particle& p = _particles[seen[k]];
      batch.addSphere(p.at, p.radius, p.color, _rings, _slices);
   }
}
