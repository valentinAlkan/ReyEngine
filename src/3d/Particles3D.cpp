#include "Particles3D.h"

using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void Particles3D::render3D(RenderContext3D& context) const {
   if (_particles.empty()) return;
   auto batch = context.beginTriangles();
   if (getBlend() == Blend3D::OPAQUE) {
      for (const Particle& p : _particles) batch.addSphere(p.at, p.radius, p.color, _rings, _slices);
      return;
   }
   // see-through: the furthest first, so the nearer are blended over them (the eye in its own space, to sort by)
   const Vec3<float> eye = context.getTransform().inverse().transform(context.getEye());
   std::vector<Vec3<float>> at(_particles.size());
   for (size_t i = 0; i < _particles.size(); i++) at[i] = _particles[i].at;
   for (size_t i : Shapes3D::backToFront(at, eye)) {
      const Particle& p = _particles[i];
      if (p.color.a == 0) continue; //(shows nothing, alpha or added)
      batch.addSphere(p.at, p.radius, p.color, _rings, _slices);
   }
}
