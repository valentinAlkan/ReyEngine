#include "Lines3D.h"

using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void Lines3D::addBoxEdges(const Vec3<float>& center, const std::array<Vec3<float>, 3>& axes, const Vec3<float>& half, const ColorRGBA& color) {
   const auto points = Shapes3D::boxEdges(center, axes, half);
   for (size_t i = 0; i + 1 < points.size(); i += 2) add(points[i], points[i + 1], color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Lines3D::addCapsuleEdges(const Vec3<float>& a, const Vec3<float>& b, float radius, const ColorRGBA& color, int slices, int rings) {
   const auto points = Shapes3D::capsuleEdges(a, b, radius, slices, rings);
   for (size_t i = 0; i + 1 < points.size(); i += 2) add(points[i], points[i + 1], color);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Lines3D::render3D(RenderContext3D& context) const {
   if (_lines.empty()) return;
   auto batch = context.beginLines();
   for (const Line& l : _lines) {
      if (l.color.a == 0 && getBlend() != Blend3D::OPAQUE) continue;
      batch.add(l.a, l.b, l.color);
   }
}
