#pragma once
// Convex solids as rigid bodies are made of them: their vertices, faces and edges, their mass, and where two of them
// (or one and a triangle of the level) touch.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include "RigidMath3D.h"

namespace ReyEngine::Physics3D {
   /// A convex solid, by its vertices and the faces and edges between them.
   struct ConvexHull3D {
      struct Face {
         std::vector<uint32_t> vertices; //counterclockwise, seen from outside
         V3 normal;                      //out of the solid, a unit vector
         float offset = 0;               //normal.dot(p) for a point p on it
      };
      struct Edge {
         uint32_t a, b;                  //its vertices
         uint32_t left, right;           //the two faces it's between
      };
      std::vector<V3> vertices;
      std::vector<Face> faces;
      std::vector<Edge> edges;

      /// From its faces, each a convex polygon counterclockwise seen from outside (as ConvexPolyhedron::faces gives
      /// them). Vertices closer than weld are taken as one. None if it doesn't make a closed solid with some volume.
      [[nodiscard]] static std::optional<ConvexHull3D> fromPolygons(const std::vector<std::vector<V3>>& polygons, float weld = 1e-5f);
      /// a box about a center, half its size along each axis
      [[nodiscard]] static ConvexHull3D box(const V3& halfExtents, const V3& center = {});
      /// About as a capsule (a to b, radius round): a prism of so many sides round the line, its ends tapered in to
      /// points of the line radius beyond them. None if a and b are the same point and the radius is nothing.
      [[nodiscard]] static std::optional<ConvexHull3D> capsule(const V3& a, const V3& b, float radius, int sides = 8);

      /// moved: turned by rotation, then moved by translation
      [[nodiscard]] ConvexHull3D transformed(const Mat3& rotation, const V3& translation) const;
      /// The same, put into a copy of it made before (the same vertices, faces and edges, wherever they were): only what
      /// moves is written, so nothing's allocated.
      void transformInto(ConvexHull3D& copy, const Mat3& rotation, const V3& translation) const;
      [[nodiscard]] Aabb bounds() const;
      /// the vertex furthest along a direction
      [[nodiscard]] uint32_t support(const V3& direction) const;
      [[nodiscard]] bool contains(const V3& p, float margin = 0) const;
      /// The first point of it a ray (origin + direction * t) meets, no further than maxT, and the outward normal there.
      /// A ray starting inside meets it at 0.
      [[nodiscard]] std::optional<RaySurfaceHit> raycast(const V3& origin, const V3& direction, float maxT) const;

      /// how much room it takes, and where its middle is
      [[nodiscard]] float volume() const;
      [[nodiscard]] V3 centroid() const;
      /// Its second moment of volume about its centroid, ∫ q qᵀ dV for q from the centroid: what its inertia's made of
      /// (the inertia tensor is density × (trace(S) I − S)).
      [[nodiscard]] Mat3 secondMoment() const;
   };

   /// where two solids touch: a point, its normal (from the first to the second), how far apart they are there
   /// (negative: overlapping), and an id for the features that made it, kept from step to step while they touch
   struct ContactPoint {
      V3 point;          //midway between the surfaces
      float separation = 0;
      uint32_t feature = 0;
   };
   /// up to four points sharing a normal
   struct ContactManifold {
      V3 normal;         //from the first solid towards the second
      std::array<ContactPoint, 4> points{};
      uint32_t count = 0;
   };

   /// Where two convex solids touch, or come within margin of each other: none if they're further apart than that. Found
   /// by separating axes (faces of each, and pairs of edges); where faces meet, the one face clipped by the other.
   [[nodiscard]] std::optional<ContactManifold> collide(const ConvexHull3D& a, const ConvexHull3D& b, float margin);

   /// Where a convex solid touches a triangle of the level, from the triangle's front only (normal out of it, towards the
   /// solid). activeEdges (bits 0: ab, 1: bc, 2: ca) say which of its edges are real corners of the surface: the rest
   /// are seams across a flat (or hollow) surface, which a solid sliding over it mustn't catch on, so they're never
   /// pushed off, only the face.
   [[nodiscard]] std::optional<ContactManifold> collide(const Triangle& triangle, uint8_t activeEdges, const ConvexHull3D& solid, float margin);
}
