#pragma once
// The maths rigid bodies turn with: a 3x3 matrix (rotations, inertia) and a quaternion (orientation). Deterministic:
// only +, -, *, /, sqrt and DMath.
#include <cmath>
#include <optional>
#include "DMath.h"
#include "Geometry3D.h"

namespace ReyEngine::Physics3D {
   /// a 3x3 matrix, by its rows
   struct Mat3 {
      V3 r0{1, 0, 0}, r1{0, 1, 0}, r2{0, 0, 1};
      [[nodiscard]] static Mat3 zero(){return {V3(), V3(), V3()};}
      [[nodiscard]] static Mat3 diagonal(const V3& d){return {{d.x, 0, 0}, {0, d.y, 0}, {0, 0, d.z}};}
      /// the matrix with these columns
      [[nodiscard]] static Mat3 columns(const V3& a, const V3& b, const V3& c){return {{a.x, b.x, c.x}, {a.y, b.y, c.y}, {a.z, b.z, c.z}};}
      /// a bᵀ
      [[nodiscard]] static Mat3 outer(const V3& a, const V3& b){return {b * a.x, b * a.y, b * a.z};}
      [[nodiscard]] V3 operator*(const V3& v) const {return {r0.dot(v), r1.dot(v), r2.dot(v)};}
      [[nodiscard]] Mat3 operator*(const Mat3& m) const {
         const Mat3 t = m.transposed();
         return {{r0.dot(t.r0), r0.dot(t.r1), r0.dot(t.r2)}, {r1.dot(t.r0), r1.dot(t.r1), r1.dot(t.r2)}, {r2.dot(t.r0), r2.dot(t.r1), r2.dot(t.r2)}};
      }
      [[nodiscard]] Mat3 operator+(const Mat3& m) const {return {r0 + m.r0, r1 + m.r1, r2 + m.r2};}
      [[nodiscard]] Mat3 operator-(const Mat3& m) const {return {r0 - m.r0, r1 - m.r1, r2 - m.r2};}
      [[nodiscard]] Mat3 operator*(float s) const {return {r0 * s, r1 * s, r2 * s};}
      [[nodiscard]] Mat3 transposed() const {return columns(r0, r1, r2);}
      [[nodiscard]] float trace() const {return r0.x + r1.y + r2.z;}
      [[nodiscard]] float determinant() const {return r0.dot(r1.cross(r2));}
      /// none if it's singular (or nearly)
      [[nodiscard]] std::optional<Mat3> inverse() const {
         const float d = determinant();
         if (!(std::fabs(d) > 1e-30f)) return {};
         return columns(r1.cross(r2) / d, r2.cross(r0) / d, r0.cross(r1) / d);
      }
   };

   /// a rotation, as a unit quaternion
   struct Quat {
      float w = 1, x = 0, y = 0, z = 0;
      /// about a unit axis, by an angle (radians, right handed)
      [[nodiscard]] static Quat axisAngle(const V3& axis, float radians){
         const float s = DMath::sin(radians / 2);
         return {DMath::cos(radians / 2), axis.x * s, axis.y * s, axis.z * s};
      }
      /// the rotation a rotation matrix makes (its rows at right angles, unit, right handed)
      [[nodiscard]] static Quat fromMatrix(const Mat3& m){
         const float trace = m.r0.x + m.r1.y + m.r2.z;
         Quat q;
         if (trace > 0) {
            const float s = std::sqrt(trace + 1) * 2;
            q = {s / 4, (m.r2.y - m.r1.z) / s, (m.r0.z - m.r2.x) / s, (m.r1.x - m.r0.y) / s};
         } else if (m.r0.x > m.r1.y && m.r0.x > m.r2.z) {
            const float s = std::sqrt(1 + m.r0.x - m.r1.y - m.r2.z) * 2;
            q = {(m.r2.y - m.r1.z) / s, s / 4, (m.r0.y + m.r1.x) / s, (m.r0.z + m.r2.x) / s};
         } else if (m.r1.y > m.r2.z) {
            const float s = std::sqrt(1 + m.r1.y - m.r0.x - m.r2.z) * 2;
            q = {(m.r0.z - m.r2.x) / s, (m.r0.y + m.r1.x) / s, s / 4, (m.r1.z + m.r2.y) / s};
         } else {
            const float s = std::sqrt(1 + m.r2.z - m.r0.x - m.r1.y) * 2;
            q = {(m.r1.x - m.r0.y) / s, (m.r0.z + m.r2.x) / s, (m.r1.z + m.r2.y) / s, s / 4};
         }
         return q.normalized();
      }
      [[nodiscard]] Quat operator*(const Quat& o) const {
         return {w * o.w - x * o.x - y * o.y - z * o.z,
                 w * o.x + x * o.w + y * o.z - z * o.y,
                 w * o.y - x * o.z + y * o.w + z * o.x,
                 w * o.z + x * o.y - y * o.x + z * o.w};
      }
      [[nodiscard]] Quat conjugate() const {return {w, -x, -y, -z};}
      [[nodiscard]] Quat normalized() const {
         const float n = std::sqrt(w * w + x * x + y * y + z * z);
         return n > 0 ? Quat{w / n, x / n, y / n, z / n} : Quat{};
      }
      [[nodiscard]] V3 rotate(const V3& p) const {
         const V3 u(x, y, z);
         const V3 t = u.cross(p) * 2;
         return p + t * w + u.cross(t);
      }
      /// its rotation matrix
      [[nodiscard]] Mat3 matrix() const {
         return {{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                 {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                 {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
      }
      /// turned on by an angular velocity (radians a second, about a world axis) for dt seconds
      [[nodiscard]] Quat integrated(const V3& omega, float dt) const {
         const Quat spin = Quat{0, omega.x, omega.y, omega.z} * *this;
         const float h = dt / 2;
         return Quat{w + spin.w * h, x + spin.x * h, y + spin.y * h, z + spin.z * h}.normalized();
      }
   };
}
