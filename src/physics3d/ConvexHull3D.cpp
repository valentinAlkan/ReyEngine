#include "ConvexHull3D.h"
#include <numbers>
#include <algorithm>
#include <limits>

using namespace ReyEngine::Physics3D;

namespace {
   constexpr float LOWEST = std::numeric_limits<float>::lowest();
   /// how much better (further apart) another axis must be than a face's for it to be taken instead: faces make steadier
   /// contacts, and an axis that's only a hair better is as likely as not to flip back the next step
   constexpr float PREFER_FACE = 0.004f;

   struct MassSums {float volume = 0; V3 centroid; Mat3 moment = Mat3::zero();};
   /// volume, centroid and second moment about the centroid, summed over tetrahedra from the vertices' middle to each face
   MassSums massSums(const ConvexHull3D& h){
      MassSums m;
      if (h.vertices.empty()) return m;
      V3 o;
      for (const V3& v : h.vertices) o += v;
      o = o / (float)h.vertices.size();
      V3 first; //∫ q dV, from o
      Mat3 second = Mat3::zero();
      for (const auto& f : h.faces) {
         const V3 a = h.vertices[f.vertices[0]] - o;
         for (size_t i = 1; i + 1 < f.vertices.size(); i++) {
            const V3 b = h.vertices[f.vertices[i]] - o, c = h.vertices[f.vertices[i + 1]] - o;
            const float det = a.dot(b.cross(c)); //six times the tetrahedron's volume
            const V3 s = a + b + c;
            m.volume += det / 6;
            first += s * (det / 24);
            second = second + (Mat3::outer(a, a) + Mat3::outer(b, b) + Mat3::outer(c, c) + Mat3::outer(s, s)) * (det / 120);
         }
      }
      if (m.volume <= 0) return m;
      const V3 c = first / m.volume;
      m.centroid = o + c;
      m.moment = second - Mat3::outer(c, c) * m.volume;
      return m;
   }

   /// Where contacts are worked out: kept from one to the next (each thread's own), so that making one allocates nothing.
   struct Scratch {
      std::vector<V3> reference, incident, clipped;
      std::vector<ContactPoint> points;
   };
   Scratch& scratch(){
      thread_local Scratch s;
      return s;
   }

   /// the polygon's points on the inside of a plane (side·p <= offset), the edges crossing it cut where they cross
   void clipPolygon(const std::vector<V3>& polygon, const V3& side, float offset, std::vector<V3>& out){
      out.clear();
      for (size_t i = 0; i < polygon.size(); i++) {
         const V3& p = polygon[i];
         const V3& q = polygon[(i + 1) % polygon.size()];
         const float dp = side.dot(p) - offset, dq = side.dot(q) - offset;
         if (dp <= 0) out.push_back(p);
         if ((dp < 0 && dq > 0) || (dp > 0 && dq < 0)) out.push_back(p + (q - p) * (dp / (dp - dq)));
      }
   }

   /// the face's points, in order
   void facePolygon(const ConvexHull3D& h, const ConvexHull3D::Face& f, std::vector<V3>& out){
      out.clear();
      for (uint32_t i : f.vertices) out.push_back(h.vertices[i]);
   }

   /// the incident polygon clipped to within the reference face's edges (reference: counterclockwise about normal)
   void clipToFace(std::vector<V3>& incident, const std::vector<V3>& reference, const V3& normal, std::vector<V3>& clipped){
      for (size_t i = 0; i < reference.size() && !incident.empty(); i++) {
         const V3& p = reference[i];
         const V3& q = reference[(i + 1) % reference.size()];
         const V3 side = (q - p).cross(normal);
         clipPolygon(incident, side, side.dot(p), clipped);
         std::swap(incident, clipped);
      }
   }

   /// at most four of the points, spread as wide as they go: the deepest, the one furthest from it, then those adding
   /// the most area
   void reduce(std::vector<ContactPoint>& points, const V3& normal){
      if (points.size() <= 4) return;
      std::array<size_t, 4> pick{};
      pick[0] = 0;
      for (size_t i = 1; i < points.size(); i++) if (points[i].separation < points[pick[0]].separation) pick[0] = i;
      const V3 p0 = points[pick[0]].point;
      float best = -1;
      for (size_t i = 0; i < points.size(); i++) {
         const V3 d = points[i].point - p0;
         if (d.dot(d) > best) {best = d.dot(d); pick[1] = i;}
      }
      const V3 p1 = points[pick[1]].point;
      best = -1;
      for (size_t i = 0; i < points.size(); i++) {
         const float area = std::fabs((p1 - p0).cross(points[i].point - p0).dot(normal));
         if (area > best) {best = area; pick[2] = i;}
      }
      const V3 p2 = points[pick[2]].point;
      // the last: outside the triangle of those three, as far from them as any
      const float turn = (p1 - p0).cross(p2 - p0).dot(normal) < 0 ? -1.f : 1.f;
      best = -1;
      for (size_t i = 0; i < points.size(); i++) {
         const V3 p = points[i].point;
         const float a = turn * (p1 - p0).cross(p - p0).dot(normal), b = turn * (p2 - p1).cross(p - p1).dot(normal), c = turn * (p0 - p2).cross(p - p2).dot(normal);
         if (std::min({a, b, c}) >= 0) continue; //inside it: adds nothing
         const float spread = std::min({(p - p0).dot(p - p0), (p - p1).dot(p - p1), (p - p2).dot(p - p2)});
         if (spread > best) {best = spread; pick[3] = i;}
      }
      std::array<ContactPoint, 4> kept;
      size_t count = 0;
      for (size_t i = 0; i < 4; i++) {
         if (i == 3 && best < 0) break;
         if (std::find(pick.begin(), pick.begin() + (long)i, pick[i]) == pick.begin() + (long)i) kept[count++] = points[pick[i]];
      }
      points.assign(kept.begin(), kept.begin() + (long)count);
   }

   ContactManifold toManifold(const V3& normal, std::vector<ContactPoint>& points){
      reduce(points, normal);
      ContactManifold m;
      m.normal = normal;
      for (const ContactPoint& p : points) if (m.count < 4) m.points[m.count++] = p;
      return m;
   }

   /// the scratch's reference face touching its incident polygon: the polygon clipped to the face, each of its points
   /// within margin of the face's plane a contact (the scratch's points)
   void faceContacts(Scratch& scratch, const V3& normal, float offset, float margin, uint32_t featureBase){
      scratch.points.clear();
      clipToFace(scratch.incident, scratch.reference, normal, scratch.clipped);
      for (size_t i = 0; i < scratch.incident.size(); i++) {
         const V3& p = scratch.incident[i];
         const float s = normal.dot(p) - offset;
         if (s > margin) continue;
         scratch.points.push_back({p - normal * (s / 2), s, featureBase + (uint32_t)i});
      }
   }

   struct FaceQuery {float separation = LOWEST; int face = -1;};
   /// the face of a that b's furthest from (the largest separation of any face's plane)
   FaceQuery queryFaces(const ConvexHull3D& a, const ConvexHull3D& b){
      FaceQuery q;
      for (size_t i = 0; i < a.faces.size(); i++) {
         const auto& f = a.faces[i];
         const float s = b.vertices[b.support(f.normal * -1.f)].dot(f.normal) - f.offset;
         if (s > q.separation) q = {s, (int)i};
      }
      return q;
   }

   /// whether the arcs ab and cd (each between two face normals, on the sphere) cross: if so, the edges between those
   /// faces, one of each solid, make a face of their Minkowski difference, and their cross is an axis worth testing
   /// (bxa: b.cross(a), and dxc: d.cross(c), worked out beforehand, as each is the same for many pairs)
   bool isMinkowskiFace(const V3& a, const V3& b, const V3& bxa, const V3& c, const V3& d, const V3& dxc){
      const float cba = c.dot(bxa), dba = d.dot(bxa);
      if (!(cba * dba < 0)) return false;
      const float adc = a.dot(dxc), bdc = b.dot(dxc);
      return adc * bdc < 0 && cba * bdc > 0;
   }

   /// an edge's arc, for the solid turned inside out: its two faces' normals the other way, and their cross
   struct Arc {V3 c, d, dxc;};
   /// each of a solid's edges' (kept till the next call on this thread)
   const std::vector<Arc>& arcsOf(const ConvexHull3D& h){
      thread_local std::vector<Arc> arcs;
      arcs.clear();
      for (const auto& e : h.edges) {
         const V3 c = h.faces[e.left].normal * -1.f, d = h.faces[e.right].normal * -1.f;
         arcs.push_back({c, d, d.cross(c)});
      }
      return arcs;
   }

   struct EdgeQuery {float separation = LOWEST; int edgeA = -1, edgeB = -1; V3 axis;};
   EdgeQuery queryEdges(const ConvexHull3D& a, const ConvexHull3D& b, const V3& centerA){
      EdgeQuery q;
      const std::vector<Arc>& arcs = arcsOf(b);
      for (size_t i = 0; i < a.edges.size(); i++) {
         const auto& ea = a.edges[i];
         const V3 pa = a.vertices[ea.a], da = a.vertices[ea.b] - pa;
         const V3 na = a.faces[ea.left].normal, nb = a.faces[ea.right].normal;
         const V3 nbxna = nb.cross(na);
         for (size_t j = 0; j < b.edges.size(); j++) {
            const auto& eb = b.edges[j];
            const Arc& arc = arcs[j];
            if (!isMinkowskiFace(na, nb, nbxna, arc.c, arc.d, arc.dxc)) continue;
            const V3 pb = b.vertices[eb.a], db = b.vertices[eb.b] - pb;
            V3 axis = da.cross(db);
            const float length = axis.magnitude();
            if (length <= 1e-6f * std::sqrt(da.dot(da) * db.dot(db))) continue; //parallel: the faces' axes see to them
            axis = axis / length;
            if (axis.dot(pa - centerA) < 0) axis = axis * -1.f;
            const float s = axis.dot(pb - pa);
            if (s > q.separation) q = {s, (int)i, (int)j, axis};
         }
      }
      return q;
   }

   V3 middle(const ConvexHull3D& h){
      V3 c;
      for (const V3& v : h.vertices) c += v;
      return h.vertices.empty() ? c : c / (float)h.vertices.size();
   }

   ContactPoint edgeContact(const V3& p1, const V3& q1, const V3& p2, const V3& q2, float separation, uint32_t feature){
      const auto pair = closestPointsSegmentSegment(p1, q1, p2, q2);
      return {(pair.onFirst + pair.onSecond) * 0.5f, separation, feature};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ConvexHull3D> ConvexHull3D::fromPolygons(const std::vector<std::vector<V3>>& polygons, float weld) {
   ConvexHull3D h;
   auto index = [&](const V3& p) -> uint32_t {
      for (size_t i = 0; i < h.vertices.size(); i++) {
         const V3 d = h.vertices[i] - p;
         if (d.dot(d) <= weld * weld) return (uint32_t)i;
      }
      h.vertices.push_back(p);
      return (uint32_t)h.vertices.size() - 1;
   };
   for (const auto& polygon : polygons) {
      Face f;
      for (const V3& p : polygon) {
         const uint32_t i = index(p);
         if (f.vertices.empty() || f.vertices.back() != i) f.vertices.push_back(i);
      }
      while (f.vertices.size() > 1 && f.vertices.front() == f.vertices.back()) f.vertices.pop_back();
      if (f.vertices.size() < 3) continue;
      V3 n; //Newell's: steady for any planar polygon
      for (size_t i = 0; i < f.vertices.size(); i++) {
         const V3& a = h.vertices[f.vertices[i]];
         const V3& b = h.vertices[f.vertices[(i + 1) % f.vertices.size()]];
         n += V3((a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y));
      }
      const auto unit = n.normalize();
      if (!unit) continue;
      f.normal = *unit;
      float offset = 0;
      for (uint32_t i : f.vertices) offset += f.normal.dot(h.vertices[i]);
      f.offset = offset / (float)f.vertices.size();
      h.faces.push_back(std::move(f));
   }
   if (h.faces.size() < 4) return {};
   // edges: each side of each face, paired with the side of the face across it (which runs the other way)
   struct Side {uint32_t lo, hi, face; bool forward;};
   std::vector<Side> sides;
   for (size_t fi = 0; fi < h.faces.size(); fi++) {
      const auto& vs = h.faces[fi].vertices;
      for (size_t i = 0; i < vs.size(); i++) {
         const uint32_t a = vs[i], b = vs[(i + 1) % vs.size()];
         sides.push_back({std::min(a, b), std::max(a, b), (uint32_t)fi, a < b});
      }
   }
   std::sort(sides.begin(), sides.end(), [](const Side& x, const Side& y){
      return x.lo != y.lo ? x.lo < y.lo : x.hi != y.hi ? x.hi < y.hi : x.face < y.face;
   });
   for (size_t i = 0; i < sides.size();) {
      size_t j = i;
      while (j < sides.size() && sides[j].lo == sides[i].lo && sides[j].hi == sides[i].hi) j++;
      // the side running lo→hi has its face on the left; one running hi→lo, the right (or the same face, if none)
      uint32_t left = sides[i].face, right = sides[i].face;
      for (size_t k = i; k < j; k++) (sides[k].forward ? left : right) = sides[k].face;
      if (j - i == 1) (sides[i].forward ? right : left) = sides[i].face;
      h.edges.push_back({sides[i].lo, sides[i].hi, left, right});
      i = j;
   }
   if (!(h.volume() > 1e-12f)) return {};
   return h;
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexHull3D ConvexHull3D::box(const V3& e, const V3& c) {
   auto at = [&](float sx, float sy, float sz){return c + V3(sx * e.x, sy * e.y, sz * e.z);};
   const std::vector<std::vector<V3>> polygons{
      {at(1, -1, -1), at(1, 1, -1), at(1, 1, 1), at(1, -1, 1)},
      {at(-1, -1, -1), at(-1, -1, 1), at(-1, 1, 1), at(-1, 1, -1)},
      {at(-1, 1, -1), at(-1, 1, 1), at(1, 1, 1), at(1, 1, -1)},
      {at(-1, -1, -1), at(1, -1, -1), at(1, -1, 1), at(-1, -1, 1)},
      {at(-1, -1, 1), at(1, -1, 1), at(1, 1, 1), at(-1, 1, 1)},
      {at(-1, -1, -1), at(-1, 1, -1), at(1, 1, -1), at(1, -1, -1)},
   };
   return *fromPolygons(polygons, 0);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ConvexHull3D> ConvexHull3D::capsule(const V3& a, const V3& b, float radius, int sides) {
   if (!(radius > 0) || sides < 3) return {};
   const V3 along = b - a;
   const V3 axis = along.normalize().value_or(V3(0, 1, 0));
   const V3 u = (std::fabs(axis.y) < 0.9f ? axis.cross(V3(0, 1, 0)) : axis.cross(V3(1, 0, 0))).normalize().value_or(V3(1, 0, 0));
   const V3 v = axis.cross(u);
   // rings, end to end: the taper in at a, round a, round b, the taper in at b (each a smaller circle, nearer the tip)
   constexpr float TAPER = 0.7f;
   const std::array<std::pair<V3, float>, 4> rings{{{a - axis * (radius * TAPER), radius * TAPER}, {a, radius}, {b, radius}, {b + axis * (radius * TAPER), radius * TAPER}}};
   std::vector<std::vector<V3>> ring(4);
   for (size_t r = 0; r < 4; r++) {
      for (int k = 0; k < sides; k++) {
         const float angle = 2 * std::numbers::pi_v<float> * (float)k / (float)sides;
         ring[r].push_back(rings[r].first + u * (rings[r].second * DMath::cos(angle)) + v * (rings[r].second * DMath::sin(angle)));
      }
   }
   std::vector<std::vector<V3>> polygons;
   // the ends: counterclockwise seen from outside (from beyond each tip)
   polygons.push_back(std::vector<V3>(ring[0].rbegin(), ring[0].rend()));
   polygons.push_back(ring[3]);
   for (size_t r = 0; r + 1 < 4; r++) {
      if (r == 1 && !(along.magnitude() > 1e-6f)) continue; //(a ball: no middle)
      for (int k = 0; k < sides; k++) {
         const int n = (k + 1) % sides;
         polygons.push_back({ring[r][(size_t)k], ring[r][(size_t)n], ring[r + 1][(size_t)n], ring[r + 1][(size_t)k]});
      }
   }
   return fromPolygons(polygons);
}

/////////////////////////////////////////////////////////////////////////////////////////
ConvexHull3D ConvexHull3D::transformed(const Mat3& rotation, const V3& translation) const {
   ConvexHull3D h = *this;
   for (V3& v : h.vertices) v = rotation * v + translation;
   for (Face& f : h.faces) {
      f.normal = rotation * f.normal;
      f.offset += f.normal.dot(translation);
   }
   return h;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ConvexHull3D::transformInto(ConvexHull3D& copy, const Mat3& rotation, const V3& translation) const {
   for (size_t i = 0; i < vertices.size(); i++) copy.vertices[i] = rotation * vertices[i] + translation;
   for (size_t i = 0; i < faces.size(); i++) {
      copy.faces[i].normal = rotation * faces[i].normal;
      copy.faces[i].offset = faces[i].offset + copy.faces[i].normal.dot(translation);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Aabb ConvexHull3D::bounds() const {
   Aabb box;
   for (const V3& v : vertices) box.add(v);
   return box;
}

/////////////////////////////////////////////////////////////////////////////////////////
uint32_t ConvexHull3D::support(const V3& direction) const {
   uint32_t best = 0;
   float most = LOWEST;
   for (size_t i = 0; i < vertices.size(); i++) {
      const float d = vertices[i].dot(direction);
      if (d > most) {most = d; best = (uint32_t)i;}
   }
   return best;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool ConvexHull3D::contains(const V3& p, float margin) const {
   for (const Face& f : faces) if (f.normal.dot(p) - f.offset > margin) return false;
   return !faces.empty();
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<RaySurfaceHit> ConvexHull3D::raycast(const V3& origin, const V3& direction, float maxT) const {
   float enter = 0, exit = maxT;
   V3 normal;
   bool inside = true;
   for (const Face& f : faces) {
      const float denom = f.normal.dot(direction), dist = f.normal.dot(origin) - f.offset;
      if (dist > 0) inside = false;
      if (denom == 0) {
         if (dist > 0) return {};
         continue;
      }
      const float t = -dist / denom;
      if (denom < 0) {
         if (t > enter) {enter = t; normal = f.normal;}
      } else if (t < exit) exit = t;
      if (enter > exit) return {};
   }
   if (faces.empty()) return {};
   if (inside) return RaySurfaceHit{0, (direction * -1.f).normalize().value_or(V3(0, 1, 0))};
   return RaySurfaceHit{enter, normal};
}

/////////////////////////////////////////////////////////////////////////////////////////
float ConvexHull3D::volume() const {return massSums(*this).volume;}
V3 ConvexHull3D::centroid() const {return massSums(*this).centroid;}
Mat3 ConvexHull3D::secondMoment() const {return massSums(*this).moment;}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ContactManifold> ReyEngine::Physics3D::collide(const ConvexHull3D& a, const ConvexHull3D& b, float margin) {
   const FaceQuery fa = queryFaces(a, b);
   if (fa.separation > margin) return {};
   const FaceQuery fb = queryFaces(b, a);
   if (fb.separation > margin) return {};
   const EdgeQuery ee = queryEdges(a, b, middle(a));
   if (ee.edgeA >= 0 && ee.separation > margin) return {};

   const float faceBest = std::max(fa.separation, fb.separation);
   Scratch& with = scratch();
   std::vector<ContactPoint>& points = with.points;
   points.clear();
   if (ee.edgeA >= 0 && ee.separation > faceBest + PREFER_FACE) {
      const auto& ea = a.edges[(size_t)ee.edgeA];
      const auto& eb = b.edges[(size_t)ee.edgeB];
      points.push_back(edgeContact(a.vertices[ea.a], a.vertices[ea.b], b.vertices[eb.a], b.vertices[eb.b], ee.separation,
                                   0x80000000u | ((uint32_t)ee.edgeA << 12) | (uint32_t)ee.edgeB));
      return toManifold(ee.axis, points);
   }
   // a face of one against the face of the other most turned away from it (a's, unless b's is clearly better)
   const bool onA = fa.separation + PREFER_FACE >= fb.separation;
   const ConvexHull3D& ref = onA ? a : b;
   const ConvexHull3D& inc = onA ? b : a;
   const auto& face = ref.faces[(size_t)(onA ? fa.face : fb.face)];
   size_t incident = 0;
   float least = std::numeric_limits<float>::max();
   for (size_t i = 0; i < inc.faces.size(); i++) {
      const float d = inc.faces[i].normal.dot(face.normal);
      if (d < least) {least = d; incident = i;}
   }
   const uint32_t base = ((onA ? 0u : 1u) << 30) | ((uint32_t)(onA ? fa.face : fb.face) << 20) | ((uint32_t)incident << 8);
   facePolygon(ref, face, with.reference);
   facePolygon(inc, inc.faces[incident], with.incident);
   faceContacts(with, face.normal, face.offset, margin, base);
   if (points.empty()) return {};
   return toManifold(onA ? face.normal : face.normal * -1.f, points);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ContactManifold> ReyEngine::Physics3D::collide(const Triangle& t, uint8_t activeEdges, const ConvexHull3D& s, float margin) {
   const V3 n = t.normal();
   const float offset = n.dot(t.a);
   const V3 center = middle(s);
   if (n.dot(center) < offset) return {}; //behind it: it's one sided (and something there's already through)
   const std::array<V3, 3> corners{t.a, t.b, t.c};

   // the triangle's face
   const float faceSeparation = s.vertices[s.support(n * -1.f)].dot(n) - offset;
   if (faceSeparation > margin) return {};
   // the solid's faces: each of them tests for a gap; one turned to the triangle's front may make the contact
   float solidBest = LOWEST;
   int solidFace = -1;
   for (size_t i = 0; i < s.faces.size(); i++) {
      const auto& f = s.faces[i];
      float least = std::numeric_limits<float>::max();
      for (const V3& c : corners) least = std::min(least, f.normal.dot(c));
      const float sep = least - f.offset;
      if (sep > margin) return {};
      if (f.normal.dot(n) <= 0 && sep > solidBest) {solidBest = sep; solidFace = (int)i;}
   }
   // pairs of edges, the triangle's with the solid's: each tests for a gap; one of a real corner may make the contact
   float edgeBest = LOWEST;
   int edgeT = -1, edgeS = -1;
   V3 edgeAxis;
   const V3 triangleMiddle = t.centroid();
   const V3 back = n * -1.f;
   const std::vector<Arc>& arcs = arcsOf(s);
   for (int i = 0; i < 3; i++) {
      const V3 p = corners[(size_t)i], d = corners[(size_t)(i + 1) % 3] - p;
      // the triangle's edge is between its front and its back, by way of its outward side: two quarter arcs
      const V3 out = d.cross(n).normalize().value_or(V3());
      const V3 outxn = out.cross(n), backxout = back.cross(out);
      for (size_t j = 0; j < s.edges.size(); j++) {
         const Arc& arc = arcs[j];
         if (!isMinkowskiFace(n, out, outxn, arc.c, arc.d, arc.dxc) && !isMinkowskiFace(out, back, backxout, arc.c, arc.d, arc.dxc)) continue;
         const V3 q = s.vertices[s.edges[j].a], e = s.vertices[s.edges[j].b] - q;
         V3 axis = d.cross(e);
         const float length = axis.magnitude();
         if (length <= 1e-6f * std::sqrt(d.dot(d) * e.dot(e))) continue;
         axis = axis / length;
         if (axis.dot(center - triangleMiddle) < 0) axis = axis * -1.f;
         float most = LOWEST;
         for (const V3& c : corners) most = std::max(most, axis.dot(c));
         const float sep = s.vertices[s.support(axis * -1.f)].dot(axis) - most;
         if (sep > margin) return {};
         if ((activeEdges >> i & 1) && axis.dot(n) >= 0 && sep > edgeBest) {edgeBest = sep; edgeT = i; edgeS = (int)j; edgeAxis = axis;}
      }
   }

   Scratch& with = scratch();
   std::vector<ContactPoint>& points = with.points;
   points.clear();
   const float faceBest = std::max(faceSeparation, solidBest);
   if (edgeT >= 0 && edgeBest > faceBest + PREFER_FACE) {
      const auto& e = s.edges[(size_t)edgeS];
      points.push_back(edgeContact(corners[(size_t)edgeT], corners[(size_t)(edgeT + 1) % 3], s.vertices[e.a], s.vertices[e.b], edgeBest,
                                   0x80000000u | ((uint32_t)edgeT << 12) | (uint32_t)edgeS));
      return toManifold(edgeAxis, points);
   }
   if (solidFace < 0 || faceSeparation + PREFER_FACE >= solidBest) {
      // the triangle's face, against the solid's face most turned towards it
      size_t incident = 0;
      float least = std::numeric_limits<float>::max();
      for (size_t i = 0; i < s.faces.size(); i++) {
         const float d = s.faces[i].normal.dot(n);
         if (d < least) {least = d; incident = i;}
      }
      with.reference.assign(corners.begin(), corners.end());
      facePolygon(s, s.faces[incident], with.incident);
      faceContacts(with, n, offset, margin, (uint32_t)incident << 8);
      if (points.empty()) return {};
      return toManifold(n, points);
   }
   // a face of the solid against the triangle: pushed off along the solid's face, unless that only meets the triangle
   // away from its real edges, at a seam: there it's pushed off the triangle's face, as by the flat surface it's part of
   const auto& face = s.faces[(size_t)solidFace];
   facePolygon(s, face, with.reference);
   with.incident.assign(corners.begin(), corners.end());
   faceContacts(with, face.normal, face.offset, margin, (1u << 30) | ((uint32_t)solidFace << 20));
   if (points.empty()) return {};
   V3 normal = face.normal * -1.f;
   bool nearActive = false;
   for (const ContactPoint& c : points) {
      const V3 onTriangle = c.point + face.normal * (c.separation / 2);
      for (int i = 0; i < 3 && !nearActive; i++) {
         if (!(activeEdges >> i & 1)) continue;
         const V3 closest = closestPointOnSegment(onTriangle, corners[(size_t)i], corners[(size_t)(i + 1) % 3]);
         nearActive = (closest - onTriangle).dot(closest - onTriangle) < 1e-4f;
      }
   }
   if (!nearActive) {
      normal = n;
      for (ContactPoint& c : points) {
         const V3 onSolid = c.point - face.normal * (c.separation / 2);
         c.separation = n.dot(onSolid) - offset;
         c.point = onSolid - n * (c.separation / 2);
      }
   }
   return toManifold(normal, points);
}
