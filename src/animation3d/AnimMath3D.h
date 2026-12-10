#pragma once
// The maths animation is made of: rotations (quaternions), bone transforms (translation, rotation, scale), and affine
// 4x4 matrices. Nothing of raylib, and nothing but +, -, *, / and sqrt once built (building a rotation from an angle
// uses DMath), so poses come out the same on every platform: hit zones on animated bones are simulation.
#include <array>
#include <cmath>
#include "DMath.h"
#include "ReyMath3D.h"

namespace ReyEngine::Animation3D {
   using V3 = Vec3<float>;

   /// a rotation: a unit quaternion (x, y, z the axis times sin(angle/2), w cos(angle/2))
   struct Quat {
      float x = 0, y = 0, z = 0, w = 1;
      /// about a unit axis, by radians (right handed: counterclockwise looking down the axis at the origin)
      static Quat axisAngle(const V3& axis, float radians){
         const float s = DMath::sin(radians * 0.5f);
         return {axis.x * s, axis.y * s, axis.z * s, DMath::cos(radians * 0.5f)};
      }
      /// this after other: (a * b).rotate(v) == a.rotate(b.rotate(v))
      [[nodiscard]] Quat operator*(const Quat& o) const {
         return {w * o.x + x * o.w + y * o.z - z * o.y,
                 w * o.y - x * o.z + y * o.w + z * o.x,
                 w * o.z + x * o.y - y * o.x + z * o.w,
                 w * o.w - x * o.x - y * o.y - z * o.z};
      }
      [[nodiscard]] Quat conjugate() const {return {-x, -y, -z, w};}
      [[nodiscard]] float dot(const Quat& o) const {return x * o.x + y * o.y + z * o.z + w * o.w;}
      [[nodiscard]] Quat normalized() const {
         const float length = std::sqrt(dot(*this));
         if (length == 0) return {};
         const float inverse = 1 / length;
         return {x * inverse, y * inverse, z * inverse, w * inverse};
      }
      [[nodiscard]] V3 rotate(const V3& v) const {
         const V3 q(x, y, z);
         const V3 t = q.cross(v) * 2.f;
         return v + t * w + q.cross(t);
      }
      /// Between a and b by t, the short way round, renormalised (nlerp): not quite constant speed through the turn,
      /// but close for the small steps between keyframes, needs no trig, and blends of many poses commute.
      static Quat nlerp(const Quat& a, Quat b, float t){
         if (a.dot(b) < 0) b = {-b.x, -b.y, -b.z, -b.w};
         return Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}.normalized();
      }
   };

   /// a bone's transform from its parent's space: scale, then rotate, then translate
   struct Trs {
      V3 translation;
      Quat rotation;
      V3 scale{1, 1, 1};
      [[nodiscard]] V3 apply(const V3& p) const {return translation + rotation.rotate({p.x * scale.x, p.y * scale.y, p.z * scale.z});}
      static Trs lerp(const Trs& a, const Trs& b, float t){
         return {a.translation + (b.translation - a.translation) * t, Quat::nlerp(a.rotation, b.rotation, t), a.scale + (b.scale - a.scale) * t};
      }
   };

   /// An affine 4x4 matrix, column major (m[column * 4 + row]), acting on column vectors: m * p. The same layout as
   /// OpenGL and raylib's MatrixToFloat, so it goes to a shader as it is.
   struct Mat4 {
      std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      static Mat4 identity(){return {};}
      static Mat4 fromTrs(const Trs& t){
         Mat4 r;
         const V3 cx = t.rotation.rotate({t.scale.x, 0, 0}), cy = t.rotation.rotate({0, t.scale.y, 0}), cz = t.rotation.rotate({0, 0, t.scale.z});
         r.m = {cx.x, cx.y, cx.z, 0, cy.x, cy.y, cy.z, 0, cz.x, cz.y, cz.z, 0, t.translation.x, t.translation.y, t.translation.z, 1};
         return r;
      }
      [[nodiscard]] float at(int row, int column) const {return m[column * 4 + row];}
      [[nodiscard]] Mat4 operator*(const Mat4& o) const {
         Mat4 r;
         for (int c = 0; c < 4; c++) {
            for (int row = 0; row < 4; row++) {
               r.m[c * 4 + row] = at(row, 0) * o.at(0, c) + at(row, 1) * o.at(1, c) + at(row, 2) * o.at(2, c) + at(row, 3) * o.at(3, c);
            }
         }
         return r;
      }
      [[nodiscard]] V3 point(const V3& p) const {
         return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
      }
      [[nodiscard]] V3 direction(const V3& d) const {
         return {m[0] * d.x + m[4] * d.y + m[8] * d.z, m[1] * d.x + m[5] * d.y + m[9] * d.z, m[2] * d.x + m[6] * d.y + m[10] * d.z};
      }
      [[nodiscard]] V3 translation() const {return {m[12], m[13], m[14]};}
      /// the inverse of an affine matrix (identity if it can't be inverted)
      [[nodiscard]] Mat4 inverse() const;
      /// back into scale, rotation and translation (exact for any rotation and positive scale, without shear)
      [[nodiscard]] Trs toTrs() const;
   };

   /////////////////////////////////////////////////////////////////////////////////////////
   inline Mat4 Mat4::inverse() const {
      // the 3x3 part's inverse, by cofactors, then the translation taken back through it
      const float a = at(0, 0), b = at(0, 1), c = at(0, 2), d = at(1, 0), e = at(1, 1), f = at(1, 2), g = at(2, 0), h = at(2, 1), i = at(2, 2);
      const float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
      const float determinant = a * A + b * B + c * C;
      if (determinant == 0) return {};
      const float s = 1 / determinant;
      Mat4 r;
      const float inv[3][3] = {
         {A * s, -(b * i - c * h) * s, (b * f - c * e) * s},
         {B * s, (a * i - c * g) * s, -(a * f - c * d) * s},
         {C * s, -(a * h - b * g) * s, (a * e - b * d) * s},
      };
      for (int row = 0; row < 3; row++) for (int col = 0; col < 3; col++) r.m[col * 4 + row] = inv[row][col];
      const V3 t = translation();
      for (int row = 0; row < 3; row++) r.m[12 + row] = -(inv[row][0] * t.x + inv[row][1] * t.y + inv[row][2] * t.z);
      return r;
   }

   /////////////////////////////////////////////////////////////////////////////////////////
   inline Trs Mat4::toTrs() const {
      Trs t;
      t.translation = translation();
      V3 cx(m[0], m[1], m[2]), cy(m[4], m[5], m[6]), cz(m[8], m[9], m[10]);
      t.scale = {cx.magnitude(), cy.magnitude(), cz.magnitude()};
      if (t.scale.x == 0 || t.scale.y == 0 || t.scale.z == 0) return t;
      cx = cx * (1 / t.scale.x);
      cy = cy * (1 / t.scale.y);
      cz = cz * (1 / t.scale.z);
      // a rotation matrix to a quaternion, from its largest component (Shepperd's method): sqrt only
      const float trace = cx.x + cy.y + cz.z;
      Quat q;
      if (trace > 0) {
         const float s = std::sqrt(trace + 1) * 2;
         q = {(cy.z - cz.y) / s, (cz.x - cx.z) / s, (cx.y - cy.x) / s, s / 4};
      } else if (cx.x > cy.y && cx.x > cz.z) {
         const float s = std::sqrt(1 + cx.x - cy.y - cz.z) * 2;
         q = {s / 4, (cy.x + cx.y) / s, (cz.x + cx.z) / s, (cy.z - cz.y) / s};
      } else if (cy.y > cz.z) {
         const float s = std::sqrt(1 + cy.y - cx.x - cz.z) * 2;
         q = {(cy.x + cx.y) / s, s / 4, (cz.y + cy.z) / s, (cz.x - cx.z) / s};
      } else {
         const float s = std::sqrt(1 + cz.z - cx.x - cy.y) * 2;
         q = {(cz.x + cx.z) / s, (cz.y + cy.z) / s, s / 4, (cx.y - cy.x) / s};
      }
      t.rotation = q.normalized();
      return t;
   }
}
