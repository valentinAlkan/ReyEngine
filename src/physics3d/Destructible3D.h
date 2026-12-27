#pragma once
// Solids that can be broken: convex cells, carved exactly (flat faces, sharp edges) by cutting polygons with planes. Their
// surface's triangles are what's collided with and what's drawn.
#include "Convex3D.h"
#include <utility>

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
      size_t trimmed = 0;                     //...or, with Limits::crumbleSmallest, so many of its smallest cells did
   };

   /// Two cells of a solid glued together, as one of them has it: the other, and where their faces lie against each other
   struct CellJoint;
   /// a patch (a convex polygon) as a joint: its area, middle and second moments, facing normal, to cell
   [[nodiscard]] CellJoint jointOf(const Polygon& patch, const V3& normal, uint32_t cell = 0);

   /// A body's shape for so many cells (a piece come loose, say): as few convex parts as cover them closely, each at most
   /// slack times the volume of the cells it covers, and at most so many of them (past that, a part covers what it must,
   /// however loosely). Each cell lies within one of them. A slab cut into a hundred cells is one part; tested against the
   /// level's triangles cell by cell, a big piece's contacts were most of a step.
   [[nodiscard]] std::vector<ConvexPolyhedron> coarseParts(const std::vector<ConvexPolyhedron>& cells, size_t most = 8, float slack = 1.15f);
   struct CellJoint {
      uint32_t cell;  //the other
      float area;     //square metres
      V3 at;          //the middle of where they touch
      V3 normal;      //out of this cell, into the other
      Aabb patch;     //where they touch
      /// the patch's second moment of area about its middle (the integral of r r^T over it, r from at): its diagonal
      /// (xx, yy, zz) and the rest (xy, xz, yz). How stiff it is bent about an axis u in it: v^T J v, v = normal x u.
      V3 secondDiagonal, secondOff;
      /// its second moment of area about an axis through its middle (a unit vector in its plane)
      [[nodiscard]] float secondMoment(const V3& axis) const {
         const V3 v = normal.cross(axis);
         return v.x * v.x * secondDiagonal.x + v.y * v.y * secondDiagonal.y + v.z * v.z * secondDiagonal.z
              + 2 * (v.x * v.y * secondOff.x + v.x * v.z * secondOff.y + v.y * v.z * secondOff.z);
      }
   };

   /// A crack: where cells were glued, and aren't any more (overloaded). Faces lying against each other on its plane, in
   /// its patch, don't glue cells together, whatever's carved after, and cells either side aren't merged.
   struct Crack {
      Plane plane;
      Aabb patch;
   };

   /// A solid that can be broken (a wall, a pillar, a fallen lump of either): convex cells, glued where they meet. A carve
   /// cuts what it takes out of each cell it meets, exactly, and the cells it leaves are merged back wherever they're
   /// convex together. Its surface is its cells' faces, but where one lies against another. Pieces it's broken into
   /// are found by which cells touch (components), and can be taken away (to fall).
   ///
   /// A budget keeps it from going to dust: cells too small or thin to stand crumble away with what's carved, and if it's
   /// broken into more cells than maxCells, all of it crumbles (or, with Limits::crumbleSmallest, its smallest cells, the nearer
   /// the carve the sooner, till it's back within it).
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
         /// which way is up, if it matters (zero: it doesn't): what's left of a cell undercut (carved at its foot) is
         /// split along the carve's levellest faces first, so it stands in slabs on what holds it up, and what it stands on narrowed is a joint
         /// of its own (its load through it), not the foot of a tall strip; unless that leaves anything to crumble
         /// (too small or thin): then as the carve's faces come
         V3 up{};
         /// broken into more than maxCells: its smallest cells crumble till it's within it again, the nearer the carve
         /// the sooner (its size weighed more the further off), and the rest stands (rather than all of it crumbling)
         bool crumbleSmallest = false;
      };
      explicit DestructibleSolid3D(ConvexPolyhedron solid, size_t maxCells = DEFAULT_MAX_CELLS);
      DestructibleSolid3D(ConvexPolyhedron solid, const Limits& limits);
      /// From cells (as taken from another), and the planes of its faces as it was made (what isn't on one is broken).
      DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, size_t maxCells = DEFAULT_MAX_CELLS);
      DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, const Limits& limits, std::vector<Crack> cracks = {});
      [[nodiscard]] const Limits& getLimits() const {return _limits;}

      /// Carve a convex piece out: what it did, or none if it took nothing (it missed, or only met holes).
      std::optional<CarveResult> carve(const ConvexPolyhedron& piece);
      /// Carve several out at once (their union: a hole of more than one convex piece), the cheaper for it: what's left
      /// is worked out once, not after each.
      std::optional<CarveResult> carve(const std::vector<ConvexPolyhedron>& pieces);
      /// Take cells away (to make something else of): they're gone from it, and given back, in the order asked for.
      std::vector<ConvexPolyhedron> take(const std::vector<size_t>& cells);
      /// A solid of some of its cells (in the order asked for), as they are, with these cracks: as if made of them afresh,
      /// but what it has worked out of them kept, only those that lay against the rest worked out again (a big piece
      /// broken off made afresh was most of a step).
      [[nodiscard]] DestructibleSolid3D part(const std::vector<size_t>& cells, std::vector<Crack> cracks) const;

      [[nodiscard]] const std::vector<ConvexPolyhedron>& getCells() const {return _cells;}
      /// the cells each cell's glued to (where their faces lie against each other), by index
      [[nodiscard]] const std::vector<std::vector<uint32_t>>& getNeighbours() const {return _neighbours;}
      /// the same, with where each pair touches (in the same order)
      [[nodiscard]] const std::vector<std::vector<CellJoint>>& getJoints() const {return _joints;}
      /// Two cells glued together cracked apart: they don't hold together any more, there (nor do cells made from them,
      /// later, lying together there). False if they weren't glued.
      bool crack(uint32_t a, uint32_t b);
      /// A cell cracked through itself, along a plane: it's two, not holding together there (the first keeps its
      /// index, the other's put last). False if the plane doesn't cross it.
      bool crackThrough(uint32_t cell, const Plane& plane);
      [[nodiscard]] const std::vector<Crack>& getCracks() const {return _cracks;}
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
      /// one cell's part of its surface
      [[nodiscard]] const std::vector<SurfaceTriangle>& getCellSurface(size_t cell) const {return _cellSurface[cell];}
      /// Where its surface may have changed since this was last asked: the boxes of cells worked out again (as they are
      /// now) and of those gone (as they were). A collider made in parts redoes those parts only. Cleared as it's taken.
      [[nodiscard]] std::vector<Aabb> takeChanged() {return std::exchange(_changed, {});}
      /// its surface's triangles, as a collider takes them
      [[nodiscard]] std::vector<Triangle> getTriangles() const;
      /// how many times it's changed (so what's drawn of it can tell when to redo it)
      [[nodiscard]] uint32_t getRevision() const {return _revision;}
      /// how many times its cells have changed (not counting cracks, which leave them as they are: what's worked out
      /// from their shapes alone, as what they lie against, still holds)
      [[nodiscard]] uint32_t getShapeRevision() const {return _shapeRevision;}
      /// made another (put back as it was made, say): its revisions still go up, so what's drawn of it is redone
      void become(DestructibleSolid3D other){
         const uint32_t revision = _revision, shape = _shapeRevision;
         *this = std::move(other);
         _revision = std::max(revision, _revision) + 1;
         _shapeRevision = std::max(shape, _shapeRevision) + 1;
      }
      /// whether p is in what's left of it
      [[nodiscard]] bool contains(const V3& p) const;
   private:
      static constexpr uint32_t NEW = UINT32_MAX;
      /// merge cells back together where they're convex together (new ones with any), keeping track of which they were
      /// what's left of a cell with a piece carved out (as Limits::up says)
      [[nodiscard]] std::vector<ConvexPolyhedron> leftOf(const ConvexPolyhedron& cell, const ConvexPolyhedron& piece) const;
      void merge(std::vector<uint32_t>& was);
      /// Works out its surface and what touches what, after its cells changed: was says which cell each was before (NEW
      /// for new ones); only the new, and those that touched a cell gone, are worked out again.
      void update(const std::vector<uint32_t>& was);
      /// one cell's part of the surface (its faces not against another's), the cells it's glued to, and those it touches
      /// (any of their faces against its own, glued or not: what it's worked out from)
      void work(size_t cell, std::vector<CellJoint>& joints, std::vector<SurfaceTriangle>& surface, std::vector<uint32_t>& touching) const;
      /// whether faces lying against each other there (on plane, about at) are cracked apart
      [[nodiscard]] bool cracked(const Plane& plane, const V3& at) const;
      /// whether two cells lie against each other only across a crack (so mustn't be merged)
      [[nodiscard]] bool acrossCrack(const ConvexPolyhedron& a, const ConvexPolyhedron& b) const;
      std::vector<ConvexPolyhedron> _cells;
      std::vector<Plane> _madeFaces;
      Limits _limits;
      std::vector<std::vector<uint32_t>> _neighbours;
      std::vector<std::vector<CellJoint>> _joints;
      std::vector<std::vector<uint32_t>> _touching; //(see work)
      std::vector<Crack> _cracks;
      std::vector<std::vector<SurfaceTriangle>> _cellSurface;
      std::vector<Aabb> _cellBounds; //(each cell's box when last worked out: where the cells gone since were)
      std::vector<Aabb> _changed;    //(see takeChanged)
      std::vector<SurfaceTriangle> _surface;
      uint32_t _revision = 0, _shapeRevision = 0;
   };
}
