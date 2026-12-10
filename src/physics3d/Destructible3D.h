#pragma once
// Solids that can be broken: a convex solid with convex pieces carved out of it, its surface worked out exactly (flat
// faces, sharp edges) by cutting polygons with planes. Its triangles are what's collided with and what's drawn.
#include "Convex3D.h"

namespace ReyEngine::Physics3D {
   /// A triangle of a destructible's surface, and whether it's where it was broken (the inside of a hole, a fracture)
   /// rather than its own face as it was made.
   struct SurfaceTriangle {
      Triangle triangle;
      bool fracture = false;
   };

   /// A jagged lump, for carving with: a turned box about center, radius to its faces, its corners cut off by a few
   /// planes at random (each between 0.55 and 0.95 of radius out). Its flat facets and sharp edges look like stone or
   /// concrete broken off. The same seed always gives the same lump.
   [[nodiscard]] ConvexPolyhedron jaggedLump(const V3& center, float radius, uint64_t seed, int cuts = 10);

   /// Split pieces into smaller ones, by planes at random through the middle of the biggest, until there are count of
   /// them or none is worth splitting (no bigger than minVolume): the bits a broken piece falls into.
   [[nodiscard]] std::vector<ConvexPolyhedron> fracture(std::vector<ConvexPolyhedron> pieces, uint64_t seed, size_t count, float minVolume);

   /// A convex solid (a wall, a pillar) and what's been carved out of it, in the order it was. Its surface is the solid's
   /// faces outside every carve, and the carves' faces inside the solid and outside every other carve (facing into the
   /// hole). A piece that's been cut right off stays where it is: nothing works out what's still holding on.
   class DestructibleSolid3D {
   public:
      static constexpr size_t DEFAULT_MAX_CARVES = 64;
      explicit DestructibleSolid3D(ConvexPolyhedron solid, size_t maxCarves = DEFAULT_MAX_CARVES);
      /// Carve a convex piece out. False, and nothing changes, if it takes nothing away (it misses, or it's all in
      /// holes already) or the solid's had as many carves as it can.
      bool carve(const ConvexPolyhedron& piece);
      [[nodiscard]] const ConvexPolyhedron& getSolid() const {return _solid;}
      [[nodiscard]] const std::vector<ConvexPolyhedron>& getCarves() const {return _carves;}
      [[nodiscard]] size_t getMaxCarves() const {return _maxCarves;}
      [[nodiscard]] bool isFull() const {return _carves.size() >= _maxCarves;}
      /// its surface now
      [[nodiscard]] const std::vector<SurfaceTriangle>& getSurface() const {return _surface;}
      /// its surface's triangles, as a collider takes them
      [[nodiscard]] std::vector<Triangle> getTriangles() const;
      /// how many times it's changed (so what's drawn of it can tell when to redo it)
      [[nodiscard]] uint32_t getRevision() const {return (uint32_t)_carves.size();}
      /// whether p is in what's left of the solid
      [[nodiscard]] bool contains(const V3& p) const;
      /// what a carve took away: the solid inside it and outside every carve before it, as convex pieces
      [[nodiscard]] std::vector<ConvexPolyhedron> removedBy(size_t carve) const;
   private:
      /// a convex piece of the surface: on the solid's face (owner NONE) or a carve's (its index)
      struct Piece {
         Polygon polygon;
         size_t owner;
      };
      static constexpr size_t NONE = SIZE_MAX;
      /// the surface's triangles, from its pieces
      void triangulatePieces();
      ConvexPolyhedron _solid;
      std::vector<ConvexPolyhedron> _carves;
      size_t _maxCarves;
      std::vector<Piece> _pieces;
      std::vector<SurfaceTriangle> _surface;
   };
}
