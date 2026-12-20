#pragma once
// Convex polyhedra, cut exactly by planes: what destructible solids are built from (Destructible3D). Everything here is
// adds, multiplies, divides and square roots, so with -ffp-contract=off it comes out the same everywhere.
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>
#include "Geometry3D.h"
#include "RigidMath3D.h"

namespace ReyEngine::Physics3D {
   /// how near a plane a point is counted as on it (metres): cuts closer than this to a corner go through the corner
   constexpr float PLANE_EPSILON = 1e-4f;

   /// A plane, as the points p where normal . p == offset; normal is a unit vector, and points with normal . p < offset
   /// are inside (behind it), the rest outside.
   struct Plane {
      V3 normal{0, 1, 0};
      float offset = 0;
      /// how far in front of it p is (negative: behind it, inside)
      [[nodiscard]] float distance(const V3& p) const {return normal.dot(p) - offset;}
      [[nodiscard]] Plane flipped() const {return {-normal, -offset};}
      [[nodiscard]] static Plane through(const V3& point, const V3& normal){return {normal, normal.dot(point)};}
   };

   /// a flat convex polygon, its corners in order (anticlockwise seen from the side its plane faces)
   using Polygon = std::vector<V3>;

   /// A polygon cut by a plane: the part behind it (inside) and the part in front (outside). Either may be empty. One that
   /// lies on the plane (within PLANE_EPSILON) is all outside. Where an edge is cut doesn't depend on which way round the
   /// polygon goes, so two polygons sharing that edge are cut at the same point.
   struct PolygonSplit {Polygon inside, outside;};
   [[nodiscard]] PolygonSplit splitPolygon(const Polygon& polygon, const Plane& plane);
   /// its area (zero, for fewer than three corners)
   [[nodiscard]] float polygonArea(const Polygon& polygon);
   [[nodiscard]] Aabb polygonBounds(const Polygon& polygon);
   /// the triangles of a convex polygon, fanned from its first corner (anticlockwise, as it is)
   void triangulate(const Polygon& polygon, std::vector<Triangle>& out);

   /// A convex polyhedron: the planes bounding it, each with the face of it on that plane. Faces are wound anticlockwise
   /// seen from outside, so their triangles face out.
   class ConvexPolyhedron {
   public:
      ConvexPolyhedron() = default;
      ConvexPolyhedron(const ConvexPolyhedron&) = default;
      ConvexPolyhedron(ConvexPolyhedron&&) noexcept = default; //(so vectors of them move them, growing, not copy)
      ConvexPolyhedron& operator=(const ConvexPolyhedron&) = default;
      ConvexPolyhedron& operator=(ConvexPolyhedron&&) noexcept = default;
      /// a box: its centre, half its size along each of its axes, and those axes (unit vectors at right angles, its local
      /// x, y and z in world space)
      [[nodiscard]] static ConvexPolyhedron box(const V3& center, const V3& halfExtents, const std::array<V3, 3>& axes = {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)});
      /// what's behind every one of the planes, within a box (which must hold it all); empty if nothing is
      [[nodiscard]] static ConvexPolyhedron fromPlanes(const std::vector<Plane>& planes, const Aabb& within);
      /// turned by rotation, then moved by translation
      [[nodiscard]] ConvexPolyhedron transformed(const Mat3& rotation, const V3& translation) const;
      /// Both of it and another as one, if together they're convex: they meet on a plane (one's face against the
      /// other's) and neither sticks out past the other's faces. None if not.
      [[nodiscard]] std::optional<ConvexPolyhedron> mergedWith(const ConvexPolyhedron& other) const;
      /// how thin it is: the least of its widths across each of its faces
      [[nodiscard]] float thickness() const;
      [[nodiscard]] bool empty() const {return _faces.empty();}
      [[nodiscard]] const std::vector<Plane>& planes() const {return _planes;}
      [[nodiscard]] const std::vector<Polygon>& faces() const {return _faces;}
      [[nodiscard]] Aabb bounds() const {return _bounds;}
      /// whether p is inside, deeper than margin (a negative margin takes in points just outside)
      [[nodiscard]] bool contains(const V3& p, float margin = 0) const;
      [[nodiscard]] float volume() const;
      /// its centre of mass (as a solid)
      [[nodiscard]] V3 centroid() const;
      /// the triangles of its faces, facing out
      [[nodiscard]] std::vector<Triangle> triangles() const;
      /// Cut in two by a plane: the part behind it and the part in front, each closed by a face on the plane. Either is
      /// empty if there's nothing (or only a sliver thinner than PLANE_EPSILON) on that side.
      [[nodiscard]] std::pair<ConvexPolyhedron, ConvexPolyhedron> split(const Plane& plane) const;
      /// the part behind a plane
      [[nodiscard]] ConvexPolyhedron clipped(const Plane& plane) const;
      /// the same, cut where it is (only what's cut is written): whether anything's left
      bool clip(const Plane& plane);
      /// whether any of its corners are clearly behind a plane, and any clearly in front
      [[nodiscard]] std::pair<bool, bool> sidesOf(const Plane& plane) const;
      /// the part inside another convex polyhedron too (their intersection)
      [[nodiscard]] ConvexPolyhedron intersection(const ConvexPolyhedron& other) const;
      /// the parts of it outside another: convex pieces, one for each of the other's planes it's partly in front of
      /// (Split off along the other's faces in turn; given up, the levellest faces first (those facing most nearly up or
      /// down), so what's left stands in slabs on what's under them, not in strips side by side.)
      [[nodiscard]] std::vector<ConvexPolyhedron> minus(const ConvexPolyhedron& other, const V3& up = {}) const;
   private:
      void addFace(const Plane& plane, Polygon face);
      void updateBounds();
      std::vector<Plane> _planes;
      std::vector<Polygon> _faces; //_faces[i] is on _planes[i]
      Aabb _bounds;
   };

   /// The parts of a polygon (a face of a solid, wound to face out of it) outside a convex polyhedron, as convex pieces
   /// (added to out). Used to take away what carving has hollowed out. Where it lies on one of the polyhedron's faces,
   /// it goes if that face looks the same way (what's behind it is in the polyhedron, hollowed out too), and stays if it
   /// looks the other way, unless the polyhedron wins ties (two carves' faces in the same place: one of them is enough).
   void subtractPolygon(const Polygon& polygon, const ConvexPolyhedron& solid, std::vector<Polygon>& out, bool solidWinsTies = false);

   /// The parts of a polygon outside another convex polygon in (nearly) the same plane, as convex pieces (added to out):
   /// where it's not covered. The other's sides are cut square to it.
   void subtractCoplanar(const Polygon& polygon, const Polygon& other, const V3& otherNormal, std::vector<Polygon>& out);

   /// How much of face b (on its plane) lies against face a: within gap of a's plane, over a, the two facing each other
   /// (normals opposite, no further from it than minCos allows). Its area, in square metres.
   [[nodiscard]] float contactArea(const Polygon& a, const Plane& planeA, const Polygon& b, const Plane& planeB, float gap, float minCos);
   /// the same, the part of face b that lies against a (empty if none)
   [[nodiscard]] Polygon contactPolygon(const Polygon& a, const Plane& planeA, const Polygon& b, const Plane& planeB, float gap, float minCos);
   /// How much of two solids' surfaces lie against each other (contactArea, over all their faces), only counting faces of
   /// a whose normal points up at least minUp (-1: any).
   [[nodiscard]] float touchingArea(const ConvexPolyhedron& a, const ConvexPolyhedron& b, float gap, float minCos, float minUp = -1);

   /// How much two solids lie together, any way (faces against each other, at an angle, or one sunk into the other):
   /// the volume of a inside b grown by gap (each of its faces moved out that far), over gap. Two faces lying flat
   /// against each other give their area, as touchingArea does; overlapping, more; an edge, a little (gap times its
   /// length); a corner, next to none.
   [[nodiscard]] float joinedArea(const ConvexPolyhedron& a, const ConvexPolyhedron& b, float gap);

   /// The same random numbers on every platform (splitmix64), for shapes cut from a seed.
   class SplitMix64 {
   public:
      explicit SplitMix64(uint64_t seed): _state(seed){}
      uint64_t next(){
         uint64_t z = (_state += 0x9E3779B97F4A7C15ull);
         z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
         z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
         return z ^ (z >> 31);
      }
      /// in [0, 1)
      float unit(){return (float)(next() >> 40) * (1.f / 16777216.f);}
      float range(float lo, float hi){return lo + (hi - lo) * unit();}
      /// a random direction (a unit vector), any way equally likely
      V3 direction();
   private:
      uint64_t _state;
   };
}
