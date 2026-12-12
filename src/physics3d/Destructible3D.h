#pragma once
// Solids that can be broken: convex cells, carved exactly (flat faces, sharp edges) by cutting polygons with planes. Their
// surface's triangles are what's collided with and what's drawn.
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

   /// what a carve did to a destructible solid
   struct CarveResult {
      std::vector<ConvexPolyhedron> removed;  //what it took out (the solid inside it)
      std::vector<ConvexPolyhedron> crumbled; //what it left too small or thin to stand, and so crumbled away too
      bool collapsed = false;                 //it was broken into more pieces than it can be: all of it crumbled
   };

   /// A solid that can be broken (a wall, a pillar, a fallen lump of either): convex cells, glued where they meet. A carve
   /// cuts what it takes out of each cell it meets, exactly, and the cells it leaves are merged back wherever they're
   /// convex together. Its surface is its cells' faces, but where one lies against another. Pieces it's broken into
   /// are found by which cells touch (components), and can be taken away (to fall).
   ///
   /// A budget keeps it from going to dust: cells too small or thin to stand crumble away with what's carved, and if it's
   /// broken into more cells than maxCells, all of it crumbles.
   class DestructibleSolid3D {
   public:
      static constexpr size_t DEFAULT_MAX_CELLS = 768;
      static constexpr float DEFAULT_MIN_VOLUME = 1.5e-4f;  //cubic metres (a cube about 5 cm on a side)
      static constexpr float DEFAULT_MIN_THICKNESS = 0.012f; //metres
      /// how much two faces must lie against each other for cells to hold together (square metres)
      static constexpr float MIN_CONTACT_AREA = 1e-4f;

      /// Too small to stand: a cell made by a carve smaller than this (cubic metres), or thinner (metres), crumbles. A
      /// wall's are the defaults; something smaller (a body) wants smaller.
      struct Limits {
         size_t maxCells = DEFAULT_MAX_CELLS;
         float minVolume = DEFAULT_MIN_VOLUME;
         float minThickness = DEFAULT_MIN_THICKNESS;
      };
      explicit DestructibleSolid3D(ConvexPolyhedron solid, size_t maxCells = DEFAULT_MAX_CELLS);
      DestructibleSolid3D(ConvexPolyhedron solid, const Limits& limits);
      /// From cells (as taken from another), and the planes of its faces as it was made (what isn't on one is broken).
      DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, size_t maxCells = DEFAULT_MAX_CELLS);
      DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, const Limits& limits);
      [[nodiscard]] const Limits& getLimits() const {return _limits;}

      /// Carve a convex piece out: what it did, or none if it took nothing (it missed, or only met holes).
      std::optional<CarveResult> carve(const ConvexPolyhedron& piece);
      /// Carve several out at once (their union: a hole of more than one convex piece), the cheaper for it: what's left
      /// is worked out once, not after each.
      std::optional<CarveResult> carve(const std::vector<ConvexPolyhedron>& pieces);
      /// Take cells away (to make something else of): they're gone from it, and given back, in the order asked for.
      std::vector<ConvexPolyhedron> take(const std::vector<size_t>& cells);

      [[nodiscard]] const std::vector<ConvexPolyhedron>& getCells() const {return _cells;}
      /// the cells each cell's glued to (where their faces lie against each other), by index
      [[nodiscard]] const std::vector<std::vector<uint32_t>>& getNeighbours() const {return _neighbours;}
      /// the cells, in groups that hold together, each in order, the groups by their first
      [[nodiscard]] std::vector<std::vector<size_t>> components() const;
      [[nodiscard]] const std::vector<Plane>& getMadeFaces() const {return _madeFaces;}
      [[nodiscard]] bool empty() const {return _cells.empty();}
      [[nodiscard]] float volume() const;
      [[nodiscard]] Aabb bounds() const;
      /// moved (turned, then moved)
      [[nodiscard]] DestructibleSolid3D transformed(const Mat3& rotation, const V3& translation) const;

      /// its surface now
      [[nodiscard]] const std::vector<SurfaceTriangle>& getSurface() const {return _surface;}
      /// its surface's triangles, as a collider takes them
      [[nodiscard]] std::vector<Triangle> getTriangles() const;
      /// how many times it's changed (so what's drawn of it can tell when to redo it)
      [[nodiscard]] uint32_t getRevision() const {return _revision;}
      /// made another (put back as it was made, say): its revision still goes up, so what's drawn of it is redone
      void become(DestructibleSolid3D other){const uint32_t revision = _revision; *this = std::move(other); _revision = revision + 1;}
      /// whether p is in what's left of it
      [[nodiscard]] bool contains(const V3& p) const;
   private:
      static constexpr uint32_t NEW = UINT32_MAX;
      /// merge cells back together where they're convex together (new ones with any), keeping track of which they were
      void merge(std::vector<uint32_t>& was, Aabb& changed);
      /// Works out its surface and what touches what, after its cells changed: was says which cell each was before (NEW
      /// for new ones), and only those in or touching the changed box are worked out again.
      void update(const std::vector<uint32_t>& was, const Aabb& changed);
      /// one cell's part of the surface (its faces not against another's) and the cells it's glued to
      void work(size_t cell, std::vector<uint32_t>& neighbours, std::vector<SurfaceTriangle>& surface) const;
      std::vector<ConvexPolyhedron> _cells;
      std::vector<Plane> _madeFaces;
      Limits _limits;
      std::vector<std::vector<uint32_t>> _neighbours;
      std::vector<std::vector<SurfaceTriangle>> _cellSurface;
      std::vector<SurfaceTriangle> _surface;
      uint32_t _revision = 0;
   };
}
