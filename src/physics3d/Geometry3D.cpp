#include "Geometry3D.h"
#include <algorithm>
#include <cmath>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<std::pair<float, float>> Aabb::rayRange(const V3& origin, const V3& direction, float maxT) const {
   float tEnter = 0, tExit = maxT;
   const float o[3] = {origin.x, origin.y, origin.z}, d[3] = {direction.x, direction.y, direction.z};
   const float l[3] = {lo.x, lo.y, lo.z}, h[3] = {hi.x, hi.y, hi.z};
   for (int i = 0; i < 3; i++) {
      if (d[i] == 0) {
         if (o[i] < l[i] || o[i] > h[i]) return {};
         continue;
      }
      const float inverse = 1 / d[i];
      float t0 = (l[i] - o[i]) * inverse, t1 = (h[i] - o[i]) * inverse;
      if (t0 > t1) std::swap(t0, t1);
      tEnter = std::max(tEnter, t0);
      tExit = std::min(tExit, t1);
      if (tEnter > tExit) return {};
   }
   return std::pair(tEnter, tExit);
}

/////////////////////////////////////////////////////////////////////////////////////////
// (after Ericson, Real-Time Collision Detection, 5.1.5)
V3 Physics3D::closestPointOnTriangle(const V3& p, const Triangle& t) {
   const V3 ab = t.b - t.a, ac = t.c - t.a, ap = p - t.a;
   const float d1 = ab.dot(ap), d2 = ac.dot(ap);
   if (d1 <= 0 && d2 <= 0) return t.a;
   const V3 bp = p - t.b;
   const float d3 = ab.dot(bp), d4 = ac.dot(bp);
   if (d3 >= 0 && d4 <= d3) return t.b;
   const float vc = d1 * d4 - d3 * d2;
   if (vc <= 0 && d1 >= 0 && d3 <= 0) return t.a + ab * (d1 / (d1 - d3));
   const V3 cp = p - t.c;
   const float d5 = ab.dot(cp), d6 = ac.dot(cp);
   if (d6 >= 0 && d5 <= d6) return t.c;
   const float vb = d5 * d2 - d1 * d6;
   if (vb <= 0 && d2 >= 0 && d6 <= 0) return t.a + ac * (d2 / (d2 - d6));
   const float va = d3 * d6 - d5 * d4;
   if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return t.b + (t.c - t.b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
   const float denom = 1 / (va + vb + vc);
   return t.a + ab * (vb * denom) + ac * (vc * denom);
}

/////////////////////////////////////////////////////////////////////////////////////////
V3 Physics3D::closestPointOnSegment(const V3& x, const V3& p, const V3& q) {
   const V3 d = q - p;
   const float length2 = d.dot(d);
   if (length2 <= 0) return p;
   return p + d * std::clamp((x - p).dot(d) / length2, 0.f, 1.f);
}

/////////////////////////////////////////////////////////////////////////////////////////
// (after Ericson, 5.1.9)
SegmentPair Physics3D::closestPointsSegmentSegment(const V3& p1, const V3& q1, const V3& p2, const V3& q2) {
   constexpr float EPS = 1e-12f;
   const V3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
   const float a = d1.dot(d1), e = d2.dot(d2), f = d2.dot(r);
   float s = 0, t = 0;
   if (a <= EPS && e <= EPS) {
      s = t = 0;
   } else if (a <= EPS) {
      t = std::clamp(f / e, 0.f, 1.f);
   } else {
      const float c = d1.dot(r);
      if (e <= EPS) {
         s = std::clamp(-c / a, 0.f, 1.f);
      } else {
         const float b = d1.dot(d2), denom = a * e - b * b;
         s = denom > EPS ? std::clamp((b * f - c * e) / denom, 0.f, 1.f) : 0;
         t = (b * s + f) / e;
         if (t < 0) {t = 0; s = std::clamp(-c / a, 0.f, 1.f);}
         else if (t > 1) {t = 1; s = std::clamp((b - c) / a, 0.f, 1.f);}
      }
   }
   const V3 c1 = p1 + d1 * s, c2 = p2 + d2 * t;
   const V3 between = c1 - c2;
   return {c1, c2, between.dot(between)};
}

/////////////////////////////////////////////////////////////////////////////////////////
SegmentTrianglePair Physics3D::closestPointsSegmentTriangle(const V3& p, const V3& q, const Triangle& t) {
   // crossing it: they meet
   if (auto crossing = rayTriangle(p, q - p, t, 1)) {
      const V3 at = p + (q - p) * *crossing;
      return {at, at, 0};
   }
   // otherwise the nearest is from an end of the segment to the face, or between the segment and an edge
   SegmentTrianglePair best;
   auto consider = [&best, first = true](const V3& onSegment, const V3& onTriangle) mutable {
      const V3 d = onSegment - onTriangle;
      const float d2 = d.dot(d);
      if (first || d2 < best.distanceSquared) {best = {onSegment, onTriangle, d2}; first = false;}
   };
   consider(p, closestPointOnTriangle(p, t));
   consider(q, closestPointOnTriangle(q, t));
   const V3* corners[3] = {&t.a, &t.b, &t.c};
   for (int i = 0; i < 3; i++) {
      const auto pair = closestPointsSegmentSegment(p, q, *corners[i], *corners[(i + 1) % 3]);
      consider(pair.onFirst, pair.onSecond);
   }
   return best;
}

/////////////////////////////////////////////////////////////////////////////////////////
// (Moller-Trumbore)
std::optional<float> Physics3D::rayTriangle(const V3& origin, const V3& direction, const Triangle& t, float maxT) {
   const V3 e1 = t.b - t.a, e2 = t.c - t.a;
   const V3 pvec = direction.cross(e2);
   const float det = e1.dot(pvec);
   if (std::fabs(det) < 1e-12f) return {}; //parallel to it (or it has no area)
   const float inverse = 1 / det;
   const V3 tvec = origin - t.a;
   const float u = tvec.dot(pvec) * inverse;
   if (u < 0 || u > 1) return {};
   const V3 qvec = tvec.cross(e1);
   const float v = direction.dot(qvec) * inverse;
   if (v < 0 || u + v > 1) return {};
   const float along = e2.dot(qvec) * inverse;
   if (along < 0 || along > maxT) return {};
   return along;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Contact> Physics3D::capsuleTriangleContact(const Capsule& capsule, const Triangle& t) {
   const auto pair = closestPointsSegmentTriangle(capsule.a, capsule.b, t);
   if (pair.distanceSquared >= capsule.radius * capsule.radius) return {};
   const float distance = std::sqrt(pair.distanceSquared);
   constexpr float TOUCHING = 1e-5f;
   if (distance > TOUCHING) {
      const V3 normal = (pair.onSegment - pair.onTriangle) / distance;
      V3 face = t.normal();
      if (face.dot(normal) < 0) face = -face;
      return Contact{normal, capsule.radius - distance, pair.onTriangle, face};
   }
   // the core itself touches or crosses the triangle: push out of its face, on the side the capsule's middle is, far
   // enough to clear the end of the core that's furthest through
   V3 normal = t.normal();
   const V3 middle = (capsule.a + capsule.b) * 0.5f;
   if (normal.dot(middle - t.a) < 0) normal = -normal;
   const float behind = std::max({0.f, -normal.dot(capsule.a - t.a), -normal.dot(capsule.b - t.a)});
   return Contact{normal, capsule.radius + behind, pair.onTriangle, normal};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::array<Triangle, 12> Physics3D::boxTriangles(const V3& lo, const V3& hi) {
   auto corner = [&](int i){return V3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);};
   // each face by its four corners, going round
   constexpr int FACES[6][4] = {{0, 2, 6, 4}, {1, 5, 7, 3}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 6, 7, 5}};
   const V3 middle = (lo + hi) * 0.5f;
   std::array<Triangle, 12> triangles;
   for (int f = 0; f < 6; f++) {
      const V3 p0 = corner(FACES[f][0]), p1 = corner(FACES[f][1]), p2 = corner(FACES[f][2]), p3 = corner(FACES[f][3]);
      Triangle first{p0, p1, p2}, second{p0, p2, p3};
      for (Triangle* tri : {&first, &second}) {
         // wound to face out, whichever way round the table has it
         if ((tri->b - tri->a).cross(tri->c - tri->a).dot(tri->centroid() - middle) < 0) std::swap(tri->b, tri->c);
      }
      triangles[f * 2] = first;
      triangles[f * 2 + 1] = second;
   }
   return triangles;
}

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   /// the smaller t >= 0 where a ray meets a sphere, if it does
   std::optional<float> raySphere(const V3& origin, const V3& direction, const V3& center, float radius) {
      const V3 m = origin - center;
      const float a = direction.dot(direction), b = m.dot(direction), c = m.dot(m) - radius * radius;
      if (c <= 0) return 0.f;              //starts inside
      if (b > 0 || a == 0) return {};      //outside and going away
      const float discriminant = b * b - a * c;
      if (discriminant < 0) return {};
      return (-b - std::sqrt(discriminant)) / a;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<RaySurfaceHit> Physics3D::rayCapsule(const V3& origin, const V3& direction, const Capsule& capsule, float maxT) {
   const V3 axis = capsule.b - capsule.a;
   const float r = capsule.radius;
   // inside already?
   if (const V3 out = origin - closestPointOnSegment(origin, capsule.a, capsule.b); out.dot(out) <= r * r) {
      const V3 back = (direction * -1.f).normalize().value_or(V3(0, 1, 0));
      return RaySurfaceHit{0, back};
   }
   std::optional<float> best;
   // the side of the cylinder between the ends: the ray and the axis, with their parts along the axis taken out
   const float axisLength2 = axis.dot(axis);
   if (axisLength2 > 0) {
      const V3 m = origin - capsule.a;
      const V3 d = direction - axis * (direction.dot(axis) / axisLength2);
      const V3 n = m - axis * (m.dot(axis) / axisLength2);
      const float a = d.dot(d), b = n.dot(d), c = n.dot(n) - r * r;
      const float discriminant = b * b - a * c;
      if (a > 0 && discriminant >= 0) {
         const float t = (-b - std::sqrt(discriminant)) / a;
         const float along = (m + direction * t).dot(axis) / axisLength2;
         if (t >= 0 && along >= 0 && along <= 1) best = t;
      }
   }
   // and the ends
   for (const V3& end : {capsule.a, capsule.b}) {
      if (auto t = raySphere(origin, direction, end, r); t && (!best || *t < *best)) best = t;
   }
   if (!best || *best > maxT) return {};
   const V3 point = origin + direction * *best;
   const V3 normal = (point - closestPointOnSegment(point, capsule.a, capsule.b)).normalize().value_or(V3(0, 1, 0));
   return RaySurfaceHit{*best, normal};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<RaySurfaceHit> Physics3D::rayObb(const V3& origin, const V3& direction, const Obb& box, float maxT) {
   // in the box's own frame, it's a slab test, keeping which slab it entered through
   const V3 rel = origin - box.center;
   const float o[3] = {rel.dot(box.axes[0]), rel.dot(box.axes[1]), rel.dot(box.axes[2])};
   const float d[3] = {direction.dot(box.axes[0]), direction.dot(box.axes[1]), direction.dot(box.axes[2])};
   const float h[3] = {box.halfExtents.x, box.halfExtents.y, box.halfExtents.z};
   float tEnter = 0, tExit = maxT;
   int enterAxis = -1;
   float enterSign = 0;
   for (int i = 0; i < 3; i++) {
      if (d[i] == 0) {
         if (o[i] < -h[i] || o[i] > h[i]) return {};
         continue;
      }
      float t0 = (-h[i] - o[i]) / d[i], t1 = (h[i] - o[i]) / d[i];
      float sign = -1; //entering through the -h face
      if (t0 > t1) {std::swap(t0, t1); sign = 1;}
      if (t0 > tEnter) {tEnter = t0; enterAxis = i; enterSign = sign;}
      tExit = std::min(tExit, t1);
      if (tEnter > tExit) return {};
   }
   if (enterAxis < 0) {
      const V3 back = (direction * -1.f).normalize().value_or(V3(0, 1, 0));
      return RaySurfaceHit{0, back}; //started inside
   }
   return RaySurfaceHit{tEnter, box.axes[enterAxis] * enterSign};
}
