#pragma once
#include <array>
#include <cmath>
#include "raylib.h"
#include "raymath.h"
#include "ReyMath3D.h"

namespace ReyEngine {
   /// Rebuild the depth entries of a raylib perspective or orthographic projection matrix for the given clip planes,
   /// optionally using Reversed-Z in [0, 1] clip depth (near -> 1, far -> 0; farPlane <= 0 selects an infinite far plane
   /// for perspective Reversed-Z).
   [[nodiscard]] inline Matrix projectionWithClipPlanes(const Matrix& projection, float nearPlane, float farPlane, bool reversedZ) {
      Matrix out = projection;
      if (nearPlane <= 0) return out;
      if (projection.m11 == -1.f && projection.m15 == 0.f) {
         if (reversedZ) {
            if (farPlane > nearPlane) {
               const float invRange = 1.f / (farPlane - nearPlane);
               out.m10 = nearPlane * invRange;
               out.m14 = nearPlane * farPlane * invRange;
            } else {
               out.m10 = 0.f;
               out.m14 = nearPlane;
            }
         } else if (farPlane > nearPlane) {
            const float invRange = 1.f / (farPlane - nearPlane);
            out.m10 = -(farPlane + nearPlane) * invRange;
            out.m14 = -(2.f * farPlane * nearPlane) * invRange;
         }
      } else if (projection.m11 == 0.f && projection.m15 == 1.f && farPlane > nearPlane) {
         const float invRange = 1.f / (farPlane - nearPlane);
         if (reversedZ) {
            out.m10 = invRange;
            out.m14 = farPlane * invRange;
         } else {
            out.m10 = -2.f * invRange;
            out.m14 = -(farPlane + nearPlane) * invRange;
         }
      }
      return out;
   }

   /// What a camera sees: the six planes bounding it (left, right, bottom, top, near, far), facing in, made from the
   /// matrix taking the scene into clip space: the view times the projection, as raylib composes them
   /// (MatrixMultiply(view, projection)); taken from rlgl's own matrices it's exactly what's drawn with. Its tests are
   /// cautious: what they call outside is outside, but something near a corner, outside, can be called in.
   class Frustum3D {
   public:
      /// zeroToOne: true when clip depth spans [0, 1] (glClipControl GL_ZERO_TO_ONE / Reversed-Z), false for OpenGL's
      /// default [-1, 1].
      explicit Frustum3D(const Matrix& sceneToClip, bool zeroToOne = false) {
         const Matrix& m = sceneToClip;
         // the rows of the matrix as applied to a column vector (raylib's mN run down the columns)
         const std::array<float, 4> row0{m.m0, m.m4, m.m8, m.m12}, row1{m.m1, m.m5, m.m9, m.m13};
         const std::array<float, 4> row2{m.m2, m.m6, m.m10, m.m14}, row3{m.m3, m.m7, m.m11, m.m15};
         auto normalizePlane = [](Plane p) {
            const float length = std::sqrt(p.a * p.a + p.b * p.b + p.c * p.c);
            if (length > 0) {p.a /= length; p.b /= length; p.c /= length; p.d /= length;}
            return p;
         };
         auto plane = [&](const std::array<float, 4>& r, float sign) {
            return normalizePlane({row3[0] + sign * r[0], row3[1] + sign * r[1], row3[2] + sign * r[2], row3[3] + sign * r[3]});
         };
         const Plane zMin = zeroToOne
            ? normalizePlane({row2[0], row2[1], row2[2], row2[3]})
            : plane(row2, 1);
         _planes = {plane(row0, 1), plane(row0, -1), plane(row1, 1), plane(row1, -1), zMin, plane(row2, -1)};
      }
      [[nodiscard]] static Frustum3D fromCamera(const Matrix& view, const Matrix& projection, bool zeroToOne = false) {
         return Frustum3D(MatrixMultiply(view, projection), zeroToOne);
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
