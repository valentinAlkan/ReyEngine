#pragma once
#include <array>
#include <span>
#include <optional>
#include <vector>
#include "PhysicsWorld3D.h"

namespace ReyEngine::Physics3D {
   /// what walks the grid: how big it is and what it can climb
   struct NavSettings {
      float cell = 0.4f;             //metres across a cell
      float radius = 0.4f;           //the walker's
      float height = 1.8f;
      float stepHeight = 0.45f;      //it steps up and down this much (no more: it doesn't jump, or drop off ledges)
      float maxSlopeDegrees = 46;
      uint32_t mask = ALL_LAYERS;    //what's solid to it
      Aabb bounds;                   //where to map (empty: all the world's static colliders)
   };

   /// Somewhere a way's to keep clear of, if it can: a metre walked at it costs so many more, less the further off (none at radius)
   struct NavAvoid {V3 at; float radius = 0, cost = 0;};

   /// A cell of the grid: a column (x and z) and which floor in it, from the top.
   using NavCell = uint32_t;
   constexpr NavCell NO_CELL = 0xffffffff;

   /// Where a body can walk in a PhysicsWorld3D, mapped as a grid of columns, each with the floors in it a body stands on
   /// with room to (so ground under a crate's top is mapped, the crate's top too, and a bridge's deck and what's under
   /// it), and paths over it (A*, then pulled straight where it can walk straight). A floor is where a column enters a
   /// solid from open air, through a face flat enough, with the body's height clear above, and nothing within its
   /// radius above a step's height. Cells next to each other connect if their floors are within a step.
   ///
   /// Deterministic (the same world gives the same grid and paths). Remapped where it's told the world's changed.
   class NavGrid3D {
   public:
      static constexpr size_t MAX_FLOORS = 4;    //in a column
      NavGrid3D(const PhysicsWorld3D& world, const NavSettings& settings = {});

      struct Column {
         uint8_t count = 0;
         std::array<float, MAX_FLOORS> y{};    //from the top
      };
      /// what a world mapped came out as, to map another just like it without working it all out again
      struct Map {
         NavSettings settings;
         Aabb area;
         size_t nx = 0, nz = 0;
         std::vector<Column> columns;
         std::vector<NavCell> joined;  //(which are walked between: see _joined)
      };
      [[nodiscard]] Map map() const {return {_settings, _area, _nx, _nz, _columns, _joined};}
      /// A world the same as the one the map was of: its static colliders all the same, as it's for the caller to know (of
      /// another size altogether, it's mapped afresh).
      NavGrid3D(const PhysicsWorld3D& world, const Map& map);
      /// map it all again, or the columns within a region (where the world's changed), or within any of several (each
      /// column once, however many it's in)
      void rebuild();
      void rebuild(const Aabb& region);
      void rebuild(const std::vector<Aabb>& regions);

      [[nodiscard]] const NavSettings& getSettings() const {return _settings;}
      [[nodiscard]] size_t columnsX() const {return _nx;}
      [[nodiscard]] size_t columnsZ() const {return _nz;}
      [[nodiscard]] size_t walkableCount() const;
      /// every walkable cell's floor (as floorOf), column by column (to show where it can walk, say)
      [[nodiscard]] std::vector<V3> walkableFloors() const;
      /// a cell's floor: the middle of its column, at the floor's height
      [[nodiscard]] V3 floorOf(NavCell cell) const;
      /// the cell a body standing at feet is on: its column's floor nearest under the feet (within a step either way)
      [[nodiscard]] NavCell cellAt(const V3& feet) const;
      /// the walkable cell nearest a point (no further than maxDistance across), if any
      [[nodiscard]] NavCell nearest(const V3& p, float maxDistance) const;
      /// the cells next to one, that it can be walked to from (up to 8)
      void neighbours(NavCell cell, std::vector<NavCell>& out) const;
      /// whether a body can walk straight from one point to the other: keeping to the grid, with room for it all the way
      /// (the grid's cells have room for it at their middles; a line between them can pass nearer a corner)
      [[nodiscard]] bool walkableLine(const V3& from, const V3& to) const;
      /// A way from one point to another (feet positions, from's first, to's last, corners between), walking: none if
      /// either's off the grid or there's no way (searching no more than maxCells cells). Going round what it's to avoid, if it can.
      [[nodiscard]] std::optional<std::vector<V3>> path(const V3& from, const V3& to, size_t maxCells = 40000, const NavAvoid& avoid = {}) const;
   private:
      /// the same, whether there's room at a point of a cell asked of room(cell, feet)
      template <typename Room>
      [[nodiscard]] bool walkableLine(const V3& from, const V3& to, const Room& room) const;
      /// what's used working a column out, kept from one to the next
      struct Crossing {float y; int into; bool flat;};
      struct Scratch {
         std::vector<uint32_t> triangles;
         std::vector<Crossing> crossings;
      };
      void buildColumn(size_t x, size_t z, Scratch& scratch);
      /// Which cells may be walked between: each cell's linked on to one of its lot, down to the lot's first (those of two lots
      /// never can be). Kept as the world changes by joining only: ones cut off since may still share a lot (a search finds out).
      std::vector<NavCell> _joined;
      void joinAll();
      void join(size_t column, std::span<const std::array<int, 2>> ways);
      [[nodiscard]] NavCell joinedTo(NavCell cell) const;
      [[nodiscard]] NavCell cellOf(size_t x, size_t z, size_t floor) const {return (NavCell)((z * _nx + x) * MAX_FLOORS + floor);}
      [[nodiscard]] float yOf(NavCell cell) const {return _columns[cell / MAX_FLOORS].y[cell % MAX_FLOORS];}
      [[nodiscard]] bool exists(NavCell cell) const {return cell != NO_CELL && cell / MAX_FLOORS < _columns.size() && cell % MAX_FLOORS < _columns[cell / MAX_FLOORS].count;}
      /// the floor in a column within a step of a height (the nearest), if any
      [[nodiscard]] NavCell floorNear(long x, long z, float y, float within) const;
      [[nodiscard]] bool columnOf(const V3& p, long& x, long& z) const;
      /// whether a body standing on a floor at feet has room: nothing within its radius (less slack) above a step's height, up to its height
      [[nodiscard]] bool roomAt(const V3& feet, float slack = 0) const;
      /// a line's room is checked with this much less radius: what a row of cells a radius off a wall has (the cells'
      /// middles pass, just; the points between them would touch, just)
      static constexpr float LINE_SLACK = 0.02f;

      const PhysicsWorld3D& _world;
      NavSettings _settings;
      Aabb _area;
      size_t _nx = 0, _nz = 0;
      float _walkableY;
      std::vector<Column> _columns;
   };
}
