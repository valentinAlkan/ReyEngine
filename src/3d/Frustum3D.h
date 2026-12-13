#pragma once
#include <array>
#include <cmath>
#include "raylib.h"
#include "raymath.h"
#include "ReyMath3D.h"

namespace ReyEngine {
   /// What a camera sees: the six planes bounding it (left, right, bottom, top, near, far), facing in, made from the
   /// matrix taking the scene into clip space: the view times the projection, as raylib composes them
   /// (MatrixMultiply(view, projection)); taken from rlgl's own matrices it's exactly what's drawn with. Its tests are
   /// cautious: what they call outside is outside, but something near a corner, outside, can be called in.
   class Frustum3D {
   public:
      explicit Frustum3D(const Matrix& sceneToClip) {
         const Matrix& m = sceneToClip;
         // the rows of the matrix as applied to a column vector (raylib's mN run down the columns)
         const std::array<float, 4> row0{m.m0, m.m4, m.m8, m.m12}, row1{m.m1, m.m5, m.m9, m.m13};
         const std::array<float, 4> row2{m.m2, m.m6, m.m10, m.m14}, row3{m.m3, m.m7, m.m11, m.m15};
         auto plane = [&](const std::array<float, 4>& r, float sign) {
            Plane p{row3[0] + sign * r[0], row3[1] + sign * r[1], row3[2] + sign * r[2], row3[3] + sign * r[3]};
            const float length = std::sqrt(p.a * p.a + p.b * p.b + p.c * p.c);
            if (length > 0) {p.a /= length; p.b /= length; p.c /= length; p.d /= length;}
            return p;
         };
         _planes = {plane(row0, 1), plane(row0, -1), plane(row1, 1), plane(row1, -1), plane(row2, 1), plane(row2, -1)};
      }
      [[nodiscard]] static Frustum3D fromCamera(const Matrix& view, const Matrix& projection) {
         return Frustum3D(MatrixMultiply(view, projection));
      }
      /// whether any of a box, in a node's local space, can be seen, toScene taking that space into the scene's
      [[nodiscard]] bool mayShow(const Box<float>& local, const Matrix& toScene) const {
         const Matrix& t = toScene;
         const Vec3<float> c = local.center(), e = Vec3<float>(local.size()) * 0.5f;
         const float cx = t.m0 * c.x + t.m4 * c.y + t.m8 * c.z + t.m12;
         const float cy = t.m1 * c.x + t.m5 * c.y + t.m9 * c.z + t.m13;
         const float cz = t.m2 * c.x + t.m6 * c.y + t.m10 * c.z + t.m14;
         for (const Plane& p : _planes) {
            // how far the box reaches along the plane's normal: each of its axes, as moved into the scene, by its half size
            const float reach = e.x * std::abs(p.a * t.m0 + p.b * t.m1 + p.c * t.m2)
                              + e.y * std::abs(p.a * t.m4 + p.b * t.m5 + p.c * t.m6)
                              + e.z * std::abs(p.a * t.m8 + p.b * t.m9 + p.c * t.m10);
            if (p.a * cx + p.b * cy + p.c * cz + p.d < -reach) return false;
         }
         return true;
      }
      /// whether any of a ball, in the scene's space, can be seen
      [[nodiscard]] bool mayShow(const Vec3<float>& center, float radius) const {
         for (const Plane& p : _planes) if (p.a * center.x + p.b * center.y + p.c * center.z + p.d < -radius) return false;
         return true;
      }
      /// how much a transform enlarges a length, at most: its longest axis (a ball's radius, moved by it)
      [[nodiscard]] static float largestScale(const Matrix& t) {
         const float x = t.m0 * t.m0 + t.m1 * t.m1 + t.m2 * t.m2;
         const float y = t.m4 * t.m4 + t.m5 * t.m5 + t.m6 * t.m6;
         const float z = t.m8 * t.m8 + t.m9 * t.m9 + t.m10 * t.m10;
         return std::sqrt(std::max(x, std::max(y, z)));
      }
   private:
      struct Plane {float a, b, c, d;}; //ax + by + cz + d: the distance in front of it
      std::array<Plane, 6> _planes;
   };
}
