#include "Convex3D.h"
#include <algorithm>
#include <limits>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

namespace {
   /// which comes first, a or b, by x then y then z (so an edge is cut the same whichever way it's walked)
   bool before(const V3& a, const V3& b){
      if (a.x != b.x) return a.x < b.x;
      if (a.y != b.y) return a.y < b.y;
      return a.z < b.z;
   }

   /// two unit vectors at right angles to n and each other, with u x v == n
   std::pair<V3, V3> basis(const V3& n){
      const V3 other = std::fabs(n.x) < 0.6f ? V3(1, 0, 0) : V3(0, 1, 0);
      const V3 u = n.cross(other).normalize().value_or(V3(0, 0, 1));
      return {u, n.cross(u)};
   }

   /// Points on a plane facing n, as the corners of the convex polygon round them, anticlockwise seen from the side n
   /// faces (Andrew's monotone chain, in the plane). Near duplicates and points in the middle of an edge are left out.
   Polygon convexHull(const std::vector<V3>& points, const V3& n){
      const auto [u, v] = basis(n);
      struct P {float x, y; V3 at;};
      thread_local std::vector<P> ps, unique, hull; //(kept from one to the next: nothing allocated)
      ps.clear();
      for (const V3& p : points) ps.push_back({p.dot(u), p.dot(v), p});
      std::sort(ps.begin(), ps.end(), [](const P& a, const P& b){return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : before(a.at, b.at));});
      // near duplicates: one stands for all of them
      unique.clear();
      for (const P& p : ps) {
         if (std::any_of(unique.begin(), unique.end(), [&p](const P& q){return (q.at - p.at).magnitude() <= PLANE_EPSILON;})) continue;
         unique.push_back(p);
      }
      if (unique.size() < 3) return {};
      auto cross = [](const P& o, const P& a, const P& b){return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);};
      // a turn is counted only if it's clearly one: a point within a hair of the line is in the middle of the edge
      auto turnsLeft = [&cross](const P& o, const P& a, const P& b){
         const float length = std::max(std::fabs(b.x - o.x), std::fabs(b.y - o.y));
         return cross(o, a, b) > PLANE_EPSILON * length;
      };
      hull.assign(unique.size() * 2, P{});
      size_t k = 0;
      for (const P& p : unique) {
         while (k >= 2 && !turnsLeft(hull[k - 2], hull[k - 1], p)) k--;
         hull[k++] = p;
      }
      for (size_t i = unique.size() - 1, lower = k + 1; i-- > 0;) {
         while (k >= lower && !turnsLeft(hull[k - 2], hull[k - 1], unique[i])) k--;
         hull[k++] = unique[i];
      }
      hull.resize(k - 1);
      if (hull.size() < 3) return {};
      Polygon out;
      out.reserve(hull.size());
      for (const P& p : hull) out.push_back(p.at);
      return out;
   }

   /// a polygon with corners repeated (within PLANE_EPSILON of the one before) taken out; empty if that leaves fewer than 3
   void tidy(Polygon& p){
      size_t n = 0;
      for (size_t i = 0; i < p.size(); i++) {
         const V3 c = p[i];
         if (n > 0 && (c - p[n - 1]).magnitude() <= PLANE_EPSILON) continue;
         p[n++] = c;
      }
      p.resize(n);
      while (p.size() > 1 && (p.front() - p.back()).magnitude() <= PLANE_EPSILON) p.pop_back();
      if (p.size() < 3 || polygonArea(p) <= PLANE_EPSILON * PLANE_EPSILON) p.clear();
   }

   /// where an edge from a to b, da and db in front of a plane, is cut by it: from the end that comes first, so it's cut
   /// at the same point whichever way it's walked
   V3 cutAt(const V3& a, const V3& b, float da, float db){
      const bool forward = before(a, b);
      const V3& p = forward ? a : b;
      const V3& q = forward ? b : a;
      const float dp = forward ? da : db, dq = forward ? db : da;
      return p + (q - p) * (dp / (dp - dq));
   }

   /// splitPolygon's inside, in the polygon's place
   void keepInside(Polygon& polygon, const Plane& plane){
      thread_local std::vector<float> d;
      thread_local Polygon inside;
      const size_t n = polygon.size();
      d.resize(n);
      bool anyIn = false, anyOut = false;
      for (size_t i = 0; i < n; i++) {
         d[i] = plane.distance(polygon[i]);
         anyIn |= d[i] < -PLANE_EPSILON;
         anyOut |= d[i] > PLANE_EPSILON;
      }
      if (!anyIn) {polygon.clear(); return;}
      if (!anyOut) return;
      inside.clear();
      for (size_t i = 0; i < n; i++) {
         const size_t j = (i + 1) % n;
         if (d[i] <= PLANE_EPSILON) inside.push_back(polygon[i]);
         if ((d[i] < -PLANE_EPSILON && d[j] > PLANE_EPSILON) || (d[i] > PLANE_EPSILON && d[j] < -PLANE_EPSILON)) inside.push_back(cutAt(polygon[i], polygon[j], d[i], d[j]));
      }
      tidy(inside);
      polygon.assign(inside.begin(), inside.end());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
PolygonSplit Physics3D::splitPolygon(const Polygon& polygon, const Plane& plane) {
   const size_t n = polygon.size();
   thread_local std::vector<float> d;
   d.resize(n);
   bool anyIn = false, anyOut = false;
   for (size_t i = 0; i < n; i++) {
      d[i] = plane.distance(polygon[i]);
      anyIn |= d[i] < -PLANE_EPSILON;
      anyOut |= d[i] > PLANE_EPSILON;
   }
   if (!anyIn) return {{}, polygon};
   if (!anyOut) return {polygon, {}};
   PolygonSplit s;
   for (size_t i = 0; i < n; i++) {
      const size_t j = (i + 1) % n;
      const V3& a = polygon[i];
      const float da = d[i], db = d[j];
      if (da <= PLANE_EPSILON) s.inside.push_back(a);
      if (da >= -PLANE_EPSILON) s.outside.push_back(a);
      if ((da < -PLANE_EPSILON && db > PLANE_EPSILON) || (da > PLANE_EPSILON && db < -PLANE_EPSILON)) {
         const V3 cut = cutAt(a, polygon[j], da, db);
         s.inside.push_back(cut);
         s.outside.push_back(cut);
      }
   }
   tidy(s.inside);
   tidy(s.outside);
   return s;
}

/////////////////////////////////////////////////////////////////////////////////////////
float Physics3D::polygonArea(const Polygon& polygon) {
   if (polygon.size() < 3) return 0;
   V3 sum;
   for (size_t i = 1; i + 1 < polygon.size(); i++) sum += (polygon[i] - polygon[0]).cross(polygon[i + 1] - polygon[0]);
   return sum.magnitude() * 0.5f;
}

/////////////////////////////////////////////////////////////////////////////////////////
Aabb Physics3D::polygonBounds(const Polygon& polygon) {
   Aabb box;
   for (const V3& p : polygon) box.add(p);
   return box;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Physics3D::triangulate(const Polygon& polygon, std::vector<Triangle>& out) {
   for (size_t i = 1; i + 1 < polygon.size(); i++) out.push_back({polygon[0], polygon[i], polygon[i + 1]});
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron ConvexPolyhedron::box(const V3& center, const V3& halfExtents, const std::array<V3, 3>& axes) {
   ConvexPolyhedron box;
   const float half[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
   for (int axis = 0; axis < 3; axis++) {
      for (int side = -1; side <= 1; side += 2) {
         const V3 n = axes[axis] * (float)side;
         const V3 faceCenter = center + n * half[axis];
         const V3& a = axes[(axis + 1) % 3];
         const V3& b = axes[(axis + 2) % 3];
         const float ha = half[(axis + 1) % 3], hb = half[(axis + 2) % 3];
         const std::vector<V3> corners{faceCenter - a * ha - b * hb, faceCenter + a * ha - b * hb, faceCenter + a * ha + b * hb, faceCenter - a * ha + b * hb};
         box.addFace(Plane::through(faceCenter, n), convexHull(corners, n));
      }
   }
   box.updateBounds();
   return box;
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron ConvexPolyhedron::fromPlanes(const std::vector<Plane>& planes, const Aabb& within) {
   if (within.empty()) return {};
   ConvexPolyhedron out = box(within.center(), within.size() * 0.5f);
   for (const Plane& p : planes) {
      if (!out.clip(p)) break;
   }
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron ConvexPolyhedron::transformed(const Mat3& rotation, const V3& translation) const {
   ConvexPolyhedron out;
   for (size_t i = 0; i < _faces.size(); i++) {
      Polygon f;
      f.reserve(_faces[i].size());
      for (const V3& p : _faces[i]) f.push_back(rotation * p + translation);
      const V3 n = rotation * _planes[i].normal;
      out.addFace({n, _planes[i].offset + n.dot(translation)}, std::move(f));
   }
   out.updateBounds();
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ConvexPolyhedron> ConvexPolyhedron::mergedWith(const ConvexPolyhedron& other) const {
   if (empty() || other.empty() || !_bounds.grown(PLANE_EPSILON * 2).overlaps(other._bounds)) return {};
   // the plane they meet on: a face of each, back to back
   int mine = -1, theirs = -1;
   for (size_t i = 0; i < _planes.size() && mine < 0; i++) {
      for (size_t j = 0; j < other._planes.size(); j++) {
         if (_planes[i].normal.dot(other._planes[j].normal) < -0.99999f && std::fabs(_planes[i].offset + other._planes[j].offset) <= PLANE_EPSILON) {
            mine = (int)i;
            theirs = (int)j;
            break;
         }
      }
   }
   if (mine < 0) return {};
   // neither past any other face of the other's: then together they're the space behind all those faces
   auto within = [](const ConvexPolyhedron& a, int skip, const ConvexPolyhedron& b){
      for (size_t i = 0; i < a._planes.size(); i++) {
         if ((int)i == skip) continue;
         for (const Polygon& f : b._faces) for (const V3& p : f) if (a._planes[i].distance(p) > PLANE_EPSILON) return false;
      }
      return true;
   };
   if (!within(*this, mine, other) || !within(other, theirs, *this)) return {};
   std::vector<Plane> planes;
   for (size_t i = 0; i < _planes.size(); i++) if ((int)i != mine) planes.push_back(_planes[i]);
   for (size_t j = 0; j < other._planes.size(); j++) if ((int)j != theirs) planes.push_back(other._planes[j]);
   Aabb box = _bounds;
   box.add(other._bounds);
   ConvexPolyhedron merged = fromPlanes(planes, box.grown(0.01f));
   // (it must be all of both, and only them: their faces must have been back to back over the whole of each)
   const float together = volume() + other.volume();
   if (merged.empty() || std::fabs(merged.volume() - together) > 1e-3f * together + 1e-7f) return {};
   return merged;
}

/////////////////////////////////////////////////////////////////////////////////////////
float ConvexPolyhedron::thickness() const {
   float thinnest = std::numeric_limits<float>::max();
   for (const Plane& p : _planes) {
      float deepest = 0;
      for (const Polygon& f : _faces) for (const V3& c : f) deepest = std::max(deepest, -p.distance(c));
      thinnest = std::min(thinnest, deepest);
   }
   return empty() ? 0 : thinnest;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ConvexPolyhedron::addFace(const Plane& plane, Polygon face) {
   if (face.size() < 3) return;
   _planes.push_back(plane);
   _faces.push_back(std::move(face));
}

/////////////////////////////////////////////////////////////////////////////////////////
void ConvexPolyhedron::updateBounds() {
   _bounds = {};
   for (const Polygon& f : _faces) for (const V3& p : f) _bounds.add(p);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool ConvexPolyhedron::contains(const V3& p, float margin) const {
   if (empty()) return false;
   return std::all_of(_planes.begin(), _planes.end(), [&](const Plane& plane){return plane.distance(p) < -margin;});
}

/////////////////////////////////////////////////////////////////////////////////////////
float ConvexPolyhedron::volume() const {
   if (empty()) return 0;
   const V3 ref = _faces[0][0];
   float six = 0;
   for (const Polygon& f : _faces) {
      for (size_t i = 1; i + 1 < f.size(); i++) six += (f[0] - ref).dot((f[i] - ref).cross(f[i + 1] - ref));
   }
   return six / 6;
}

/////////////////////////////////////////////////////////////////////////////////////////
V3 ConvexPolyhedron::centroid() const {
   if (empty()) return {};
   const V3 ref = _faces[0][0];
   float total = 0;
   V3 sum;
   for (const Polygon& f : _faces) {
      for (size_t i = 1; i + 1 < f.size(); i++) {
         const float v = (f[0] - ref).dot((f[i] - ref).cross(f[i + 1] - ref));
         total += v;
         sum += (ref + f[0] + f[i] + f[i + 1]) * (v / 4);
      }
   }
   return total > 0 ? sum / total : _bounds.center();
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<Triangle> ConvexPolyhedron::triangles() const {
   std::vector<Triangle> out;
   for (const Polygon& f : _faces) triangulate(f, out);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::pair<ConvexPolyhedron, ConvexPolyhedron> ConvexPolyhedron::split(const Plane& plane) const {
   if (empty()) return {};
   bool anyIn = false, anyOut = false;
   for (const Polygon& f : _faces) {
      for (const V3& p : f) {
         const float d = plane.distance(p);
         anyIn |= d < -PLANE_EPSILON;
         anyOut |= d > PLANE_EPSILON;
      }
   }
   if (!anyIn) return {{}, *this};
   if (!anyOut) return {*this, {}};
   ConvexPolyhedron inside, outside;
   std::vector<V3> onPlane; //the corners of the new face, where it's cut
   for (size_t i = 0; i < _faces.size(); i++) {
      PolygonSplit s = splitPolygon(_faces[i], plane);
      for (const V3& p : s.inside) if (std::fabs(plane.distance(p)) <= PLANE_EPSILON * 2) onPlane.push_back(p);
      inside.addFace(_planes[i], std::move(s.inside));
      outside.addFace(_planes[i], std::move(s.outside));
   }
   Polygon cap = convexHull(onPlane, plane.normal);
   if (cap.size() >= 3) {
      Polygon reversed(cap.rbegin(), cap.rend());
      inside.addFace(plane, std::move(cap));
      outside.addFace(plane.flipped(), std::move(reversed));
   }
   // a sliver too thin to be a solid (all of it within a hair of the plane) is nothing
   if (inside._faces.size() < 4) inside = {};
   if (outside._faces.size() < 4) outside = {};
   inside.updateBounds();
   outside.updateBounds();
   return {std::move(inside), std::move(outside)};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::pair<bool, bool> ConvexPolyhedron::sidesOf(const Plane& plane) const {
   bool anyIn = false, anyOut = false;
   for (const Polygon& f : _faces) {
      for (const V3& p : f) {
         const float d = plane.distance(p);
         anyIn |= d < -PLANE_EPSILON;
         anyOut |= d > PLANE_EPSILON;
      }
   }
   return {anyIn, anyOut};
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron ConvexPolyhedron::clipped(const Plane& plane) const {
   ConvexPolyhedron out = *this;
   out.clip(plane);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool ConvexPolyhedron::clip(const Plane& plane) {
   // (exactly split's inside)
   if (empty()) return false;
   const auto [anyIn, anyOut] = sidesOf(plane);
   if (!anyIn) {
      *this = {};
      return false;
   }
   if (!anyOut) return true;
   thread_local std::vector<V3> onPlane; //the corners of the new face, where it's cut
   onPlane.clear();
   size_t n = 0;
   for (size_t i = 0; i < _faces.size(); i++) {
      keepInside(_faces[i], plane);
      for (const V3& p : _faces[i]) if (std::fabs(plane.distance(p)) <= PLANE_EPSILON * 2) onPlane.push_back(p);
      if (_faces[i].size() < 3) continue;
      if (n != i) {
         std::swap(_faces[n], _faces[i]);
         _planes[n] = _planes[i];
      }
      n++;
   }
   _faces.resize(n);
   _planes.resize(n);
   addFace(plane, convexHull(onPlane, plane.normal));
   if (_faces.size() < 4) {
      *this = {};
      return false;
   }
   updateBounds();
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron ConvexPolyhedron::intersection(const ConvexPolyhedron& other) const {
   if (empty() || other.empty() || !_bounds.overlaps(other._bounds)) return {};
   // clear of it, in front of one of its faces: seen before anything's cut (no cut moves a corner a whole PLANE_EPSILON,
   // so cut first by the others, it would come to nothing there all the same)
   for (const Plane& p : other._planes) {
      if (std::all_of(_faces.begin(), _faces.end(), [&p](const Polygon& f){return std::all_of(f.begin(), f.end(), [&p](const V3& c){return p.distance(c) > 0;});})) return {};
   }
   ConvexPolyhedron result = *this;
   for (const Plane& p : other._planes) if (!result.clip(p)) break;
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> ConvexPolyhedron::minus(const ConvexPolyhedron& other, const V3& up) const {
   if (empty()) return {};
   if (other.empty() || !_bounds.overlaps(other._bounds)) return {*this};
   std::vector<ConvexPolyhedron> pieces;
   ConvexPolyhedron remaining = *this;
   std::vector<Plane> planes = other._planes;
   if (up.x != 0 || up.y != 0 || up.z != 0) {
      std::stable_sort(planes.begin(), planes.end(), [&](const Plane& a, const Plane& b){
         return std::abs(a.normal.dot(up)) > std::abs(b.normal.dot(up));
      });
   }
   for (const Plane& p : planes) {
      const auto [anyIn, anyOut] = remaining.sidesOf(p);
      if (!anyOut) continue; //(all of it behind this one)
      if (!anyIn) {
         pieces.push_back(std::move(remaining));
         break;
      }
      auto [in, out] = remaining.split(p);
      if (!out.empty()) pieces.push_back(std::move(out));
      remaining = std::move(in);
      if (remaining.empty()) break;
   }
   return pieces; //(what's left is inside the other)
}

/////////////////////////////////////////////////////////////////////////////////////////
void Physics3D::subtractPolygon(const Polygon& polygon, const ConvexPolyhedron& solid, std::vector<Polygon>& out, bool solidWinsTies) {
   if (polygon.size() < 3) return;
   if (solid.empty() || !polygonBounds(polygon).overlaps(solid.bounds())) {
      out.push_back(polygon);
      return;
   }
   // wholly in front of one of its faces: clear of it, and kept whole (rather than cut up by its other faces first)
   for (const Plane& p : solid.planes()) {
      if (std::all_of(polygon.begin(), polygon.end(), [&p](const V3& c){return p.distance(c) >= -PLANE_EPSILON;})
       && std::any_of(polygon.begin(), polygon.end(), [&p](const V3& c){return p.distance(c) > PLANE_EPSILON;})) {
         out.push_back(polygon);
         return;
      }
   }
   V3 facing; //(not normalized: only its sign against a plane's is wanted)
   for (size_t i = 1; i + 1 < polygon.size(); i++) facing += (polygon[i] - polygon[0]).cross(polygon[i + 1] - polygon[0]);
   Polygon remaining = polygon;
   for (const Plane& p : solid.planes()) {
      const bool onIt = std::all_of(remaining.begin(), remaining.end(), [&p](const V3& c){return std::fabs(p.distance(c)) <= PLANE_EPSILON;});
      if (onIt) {
         // on this face of it: in it (as far as this face goes), or out of it
         const float way = facing.dot(p.normal);
         if (way > 0 || solidWinsTies) continue;
         out.push_back(std::move(remaining));
         return;
      }
      PolygonSplit s = splitPolygon(remaining, p);
      if (!s.outside.empty()) out.push_back(std::move(s.outside));
      remaining = std::move(s.inside);
      if (remaining.empty()) return;
   }
   //(what's left is inside it)
}

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   /// the planes square to a polygon along its sides, facing out of it
   void sidePlanes(const Polygon& polygon, const V3& normal, std::vector<Plane>& out){
      out.clear();
      for (size_t i = 0; i < polygon.size(); i++) {
         const V3& p = polygon[i];
         const V3& q = polygon[(i + 1) % polygon.size()];
         if (const auto n = (q - p).cross(normal).normalize()) out.push_back(Plane::through(p, *n));
      }
   }
}

void Physics3D::subtractCoplanar(const Polygon& polygon, const Polygon& other, const V3& otherNormal, std::vector<Polygon>& out) {
   if (polygon.size() < 3) return;
   thread_local std::vector<Plane> sides;
   sidePlanes(other, otherNormal, sides);
   // clear of one of its sides: kept whole
   for (const Plane& p : sides) {
      if (std::all_of(polygon.begin(), polygon.end(), [&p](const V3& c){return p.distance(c) >= -PLANE_EPSILON;})) {
         out.push_back(polygon);
         return;
      }
   }
   Polygon remaining = polygon;
   for (const Plane& p : sides) {
      PolygonSplit s = splitPolygon(remaining, p);
      if (!s.outside.empty()) out.push_back(std::move(s.outside));
      remaining = std::move(s.inside);
      if (remaining.empty()) return;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
float Physics3D::contactArea(const Polygon& a, const Plane& planeA, const Polygon& b, const Plane& planeB, float gap, float minCos) {
   const Polygon contact = contactPolygon(a, planeA, b, planeB, gap, minCos);
   return contact.empty() ? 0 : polygonArea(contact);
}

/////////////////////////////////////////////////////////////////////////////////////////
Polygon Physics3D::contactPolygon(const Polygon& a, const Plane& planeA, const Polygon& b, const Plane& planeB, float gap, float minCos) {
   if (a.size() < 3 || b.size() < 3 || -planeA.normal.dot(planeB.normal) < minCos) return {};
   Polygon remaining = b;
   // near a's plane...
   keepInside(remaining, {planeA.normal, planeA.offset + gap});
   if (remaining.empty()) return {};
   keepInside(remaining, {planeA.normal * -1.f, -(planeA.offset - gap)});
   // ...and over a
   thread_local std::vector<Plane> sides;
   sidePlanes(a, planeA.normal, sides);
   for (const Plane& p : sides) {
      if (remaining.empty()) return {};
      keepInside(remaining, p);
   }
   return remaining;
}

/////////////////////////////////////////////////////////////////////////////////////////
float Physics3D::touchingArea(const ConvexPolyhedron& a, const ConvexPolyhedron& b, float gap, float minCos, float minUp) {
   if (a.empty() || b.empty() || !a.bounds().grown(gap).overlaps(b.bounds())) return 0;
   float area = 0;
   for (size_t i = 0; i < a.faces().size(); i++) {
      const Plane& pa = a.planes()[i];
      if (pa.normal.y < minUp) continue;
      for (size_t j = 0; j < b.faces().size(); j++) area += contactArea(a.faces()[i], pa, b.faces()[j], b.planes()[j], gap, minCos);
   }
   return area;
}

/////////////////////////////////////////////////////////////////////////////////////////
float Physics3D::joinedArea(const ConvexPolyhedron& a, const ConvexPolyhedron& b, float gap) {
   if (a.empty() || b.empty() || gap <= 0 || !a.bounds().grown(gap).overlaps(b.bounds())) return 0;
   ConvexPolyhedron in; //(a copy only once something cuts it)
   bool cut = false;
   for (const Plane& p : b.planes()) {
      const Plane moved{p.normal, p.offset + gap};
      if (!cut) {
         const auto [anyIn, anyOut] = a.sidesOf(moved);
         if (!anyIn) return 0;
         if (!anyOut) continue;
         in = a;
         cut = true;
      }
      if (!in.clip(moved)) return 0;
   }
   return (cut ? in : a).volume() / gap;
}

/////////////////////////////////////////////////////////////////////////////////////////
V3 SplitMix64::direction() {
   for (;;) {
      // (one draw a statement, as arguments' order is the compiler's; z first, as GCC had it, so seeds give what they did)
      const float z = range(-1, 1);
      const float y = range(-1, 1);
      const float x = range(-1, 1);
      const V3 v(x, y, z);
      const float lengthSquared = v.dot(v);
      if (lengthSquared > 0.01f && lengthSquared <= 1) return v / std::sqrt(lengthSquared);
   }
}
