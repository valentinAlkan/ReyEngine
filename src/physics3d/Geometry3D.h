#pragma once
// The geometry the physics is built on: bounding boxes, triangles, and closest points and intersections between them,
// segments, rays and capsules. Maths only, nothing of raylib (see ReyMath3D.h).
#include <array>
#include <cmath>
#include <optional>
#include "ReyMath3D.h"

namespace ReyEngine::Physics3D {
   using V3 = Vec3<float>;

   /// an axis aligned bounding box, by its corners (unlike Box, which is a corner and a size)
   struct Aabb {
      V3 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
      V3 hi{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
      Aabb() = default;
      Aabb(const V3& lo, const V3& hi): lo(lo), hi(hi){}
      [[nodiscard]] bool empty() const {return lo.x > hi.x;}
      void add(const V3& p){lo = lo.min(p); hi = hi.max(p);}
      void add(const Aabb& b){if (!b.empty()) {lo = lo.min(b.lo); hi = hi.max(b.hi);}}
      [[nodiscard]] Aabb grown(float by) const {return {lo - V3(by, by, by), hi + V3(by, by, by)};}
      [[nodiscard]] V3 center() const {return (lo + hi) * 0.5f;}
      [[nodiscard]] V3 size() const {return hi - lo;}
      [[nodiscard]] bool overlaps(const Aabb& b) const {
         return lo.x <= b.hi.x && b.lo.x <= hi.x && lo.y <= b.hi.y && b.lo.y <= hi.y && lo.z <= b.hi.z && b.lo.z <= hi.z;
      }
      [[nodiscard]] bool contains(const V3& p) const {
         return p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y && p.z >= lo.z && p.z <= hi.z;
      }
      /// where a ray (origin + direction * t) is inside the box: [tEnter, tExit], clipped to [0, maxT]; none if it misses
      [[nodiscard]] std::optional<std::pair<float, float>> rayRange(const V3& origin, const V3& direction, float maxT) const;
      [[nodiscard]] Box<float> toBox() const {return {Pos3<float>(lo), Size3<float>(hi - lo)};}
      static Aabb fromBox(const Box<float>& b){return {V3(b.min()), V3(b.max())};}
   };

   struct Triangle {
      V3 a, b, c;
      [[nodiscard]] V3 normal() const {return (b - a).cross(c - a).normalize().value_or(V3(0, 1, 0));}
      [[nodiscard]] Aabb bounds() const {Aabb box; box.add(a); box.add(b); box.add(c); return box;}
      [[nodiscard]] V3 centroid() const {return (a + b + c) / 3.f;}
   };

   /// the point on a triangle nearest p
   [[nodiscard]] V3 closestPointOnTriangle(const V3& p, const Triangle& t);
   /// the point on segment pq nearest x
   [[nodiscard]] V3 closestPointOnSegment(const V3& x, const V3& p, const V3& q);

   /// the nearest points between two segments, p1q1 and p2q2
   struct SegmentPair {V3 onFirst, onSecond; float distanceSquared;};
   [[nodiscard]] SegmentPair closestPointsSegmentSegment(const V3& p1, const V3& q1, const V3& p2, const V3& q2);

   /// the nearest points between a segment pq and a triangle (distance 0, at where it crosses, if it does)
   struct SegmentTrianglePair {V3 onSegment, onTriangle; float distanceSquared;};
   [[nodiscard]] SegmentTrianglePair closestPointsSegmentTriangle(const V3& p, const V3& q, const Triangle& t);

   /// how far along a ray (in lengths of direction) it crosses a triangle, from either side; none if it misses
   [[nodiscard]] std::optional<float> rayTriangle(const V3& origin, const V3& direction, const Triangle& t, float maxT);

   /// A capsule: every point within radius of the segment from a to b (a sphere, if a == b).
   struct Capsule {
      V3 a, b;
      float radius = 0.5f;
      [[nodiscard]] Aabb bounds() const {Aabb box; box.add(a); box.add(b); return box.grown(radius);}
      [[nodiscard]] Capsule moved(const V3& by) const {return {a + by, b + by, radius};}
   };

   /// A box turned any way: its center, half its size along each of its axes, and those axes (unit vectors, at right
   /// angles, its local x, y and z in world space).
   struct Obb {
      V3 center;
      V3 halfExtents{0.5f, 0.5f, 0.5f};
      std::array<V3, 3> axes{V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
      [[nodiscard]] Aabb bounds() const {
         const V3 reach(std::fabs(axes[0].x) * halfExtents.x + std::fabs(axes[1].x) * halfExtents.y + std::fabs(axes[2].x) * halfExtents.z,
                        std::fabs(axes[0].y) * halfExtents.x + std::fabs(axes[1].y) * halfExtents.y + std::fabs(axes[2].y) * halfExtents.z,
                        std::fabs(axes[0].z) * halfExtents.x + std::fabs(axes[1].z) * halfExtents.y + std::fabs(axes[2].z) * halfExtents.z);
         return {center - reach, center + reach};
      }
   };

   /// where a ray meets a solid's surface: how far along (in lengths of its direction), and the surface's outward normal
   /// there. A ray starting inside meets it at 0, facing back along the ray.
   struct RaySurfaceHit {float t; V3 normal;};
   /// a ray (origin + direction * t) against a capsule: the first point of it, no further than maxT
   [[nodiscard]] std::optional<RaySurfaceHit> rayCapsule(const V3& origin, const V3& direction, const Capsule& capsule, float maxT);
   /// a ray against a turned box
   [[nodiscard]] std::optional<RaySurfaceHit> rayObb(const V3& origin, const V3& direction, const Obb& box, float maxT);

   /// where a capsule and a triangle overlap: which way to push the capsule out (a unit vector), and how far
   struct Contact {
      V3 normal;        //out of the surface, towards the capsule
      float depth = 0;  //how far the capsule is in, along normal
      V3 point;         //on the surface, nearest the capsule's core
      V3 faceNormal;    //of the triangle's face, on the capsule's side: the same as normal unless it's met an edge or corner
   };
   /// the contact between a capsule and a triangle, if they overlap
   [[nodiscard]] std::optional<Contact> capsuleTriangleContact(const Capsule& capsule, const Triangle& t);

   /// the 12 triangles of a box's faces, wound so their normals face out
   [[nodiscard]] std::array<Triangle, 12> boxTriangles(const V3& lo, const V3& hi);
}
