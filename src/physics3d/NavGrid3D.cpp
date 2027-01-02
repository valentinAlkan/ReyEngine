#include "NavGrid3D.h"
#include "Parallel.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <tuple>
#include <utility>
#include <vector>
#include <functional>
#include "DMath.h"

using namespace ReyEngine::Physics3D;

namespace {
   /// a column's line is put a hair off the cell's middle, so it doesn't run exactly down the seams of what's square
   /// to the grid (a box's faces are split corner to corner: a line down the diagonal would meet both halves, or neither)
   constexpr float NUDGE_X = 0.00137f, NUDGE_Z = 0.00071f;
   constexpr float SAME = 1e-3f;            //hits this close are at one height
   constexpr float SQRT2 = 1.41421356f;
   constexpr std::array<std::array<int, 2>, 8> AROUND{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

   /// What's left of the way's reckoned this much longer than it could be: fewer cells looked through (a third or so), for a way
   /// that could be that much longer than the shortest, though it hardly ever is.
   constexpr float LEAN = 1.15f;
   /// a cell to look on from: the cheapest way's cost through it, and how much of that's still estimated (ties: the nearest the
   /// goal first, so open ground's crossed straight rather than all of it looked over; then the lower cell, the same every time)
   struct Open {
      float total, left;
      NavCell cell;
      bool operator>(const Open& o) const {return std::tie(total, left, cell) > std::tie(o.total, o.left, o.cell);}
   };

   /// The cells a search has reached, by cell: a table with open addressing, never more than half full, emptied by
   /// counting on (a map's allocation for each cell was most of a long search).
   class SearchedCells {
   public:
      struct Node {float cost = std::numeric_limits<float>::max(); NavCell from = NO_CELL; bool done = false;};
      void clear() {
         _used = 0;
         if (++_search == 0) {
            std::fill(_slots.begin(), _slots.end(), Slot{});
            _search = 1;
         }
      }
      /// a cell's (not reached yet: as far as can be). Good till the next is asked for.
      Node& at(NavCell cell) {
         if ((_used + 1) * 2 > _slots.size()) grow();
         Slot& s = find(cell);
         if (s.search != _search) {
            s = {cell, _search, {}};
            _used++;
         }
         return s.node;
      }
   private:
      struct Slot {NavCell cell = NO_CELL; uint32_t search = 0; Node node;};
      Slot& find(NavCell cell) {
         size_t i = (size_t)(cell * 2654435769u) >> (32 - _bits);
         while (_slots[i].search == _search && _slots[i].cell != cell) i = (i + 1) & (_slots.size() - 1);
         return _slots[i];
      }
      void grow() {
         _bits++;
         const std::vector<Slot> old = std::exchange(_slots, std::vector<Slot>((size_t)1 << _bits));
         for (const Slot& s : old) if (s.search == _search) find(s.cell) = s;
      }
      std::vector<Slot> _slots = std::vector<Slot>(4096);
      uint32_t _bits = 12, _search = 0;
      size_t _used = 0;
   };

   /// whether straight from one of a way's cells to a later one goes nearer a point than the way itself does (by over half a metre)
   bool passesNearer(const std::vector<V3>& cells, size_t from, size_t to, const V3& p) {
      const auto off = [&](const V3& a){return std::sqrt((a.x - p.x) * (a.x - p.x) + (a.z - p.z) * (a.z - p.z));};
      float nearest = std::numeric_limits<float>::max();
      for (size_t k = from; k <= to; k++) nearest = std::min(nearest, off(cells[k]));
      const float dx = cells[to].x - cells[from].x, dz = cells[to].z - cells[from].z, length = dx * dx + dz * dz;
      const float t = length > 0 ? std::clamp(((p.x - cells[from].x) * dx + (p.z - cells[from].z) * dz) / length, 0.f, 1.f) : 0.f;
      return off({cells[from].x + dx * t, 0, cells[from].z + dz * t}) < nearest - 0.5f;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
NavGrid3D::NavGrid3D(const PhysicsWorld3D& world, const NavSettings& settings)
: _world(world)
, _settings(settings)
, _walkableY(ReyEngine::DMath::cos(settings.maxSlopeDegrees * 3.14159265f / 180))
{
   rebuild();
}

/////////////////////////////////////////////////////////////////////////////////////////
NavGrid3D::NavGrid3D(const PhysicsWorld3D& world, const Map& map)
: _world(world)
, _settings(map.settings)
, _area(map.area)
, _nx(map.nx)
, _nz(map.nz)
, _walkableY(ReyEngine::DMath::cos(map.settings.maxSlopeDegrees * 3.14159265f / 180))
, _columns(map.columns)
, _joined(map.joined)
{
   const Aabb area = _settings.bounds.empty() ? _world.bounds() : _settings.bounds;
   if (!(area.lo == _area.lo) || !(area.hi == _area.hi)) rebuild();
}

/////////////////////////////////////////////////////////////////////////////////////////
void NavGrid3D::rebuild() {
   _area = _settings.bounds.empty() ? _world.bounds() : _settings.bounds;
   if (_area.empty()) {
      _nx = _nz = 0;
      _columns.clear();
      return;
   }
   const float c = _settings.cell;
   _nx = (size_t)std::max(1.f, std::ceil((_area.hi.x - _area.lo.x) / c));
   _nz = (size_t)std::max(1.f, std::ceil((_area.hi.z - _area.lo.z) / c));
   _columns.assign(_nx * _nz, Column{});
   // each row on its own, shared among the cores: a column only looks at the world (its trees made ready by bounds())
   (void)_world.bounds();
   parallelFor(_nz, [this](size_t z){
      Scratch scratch;
      for (size_t x = 0; x < _nx; x++) buildColumn(x, z, scratch);
   });
   joinAll();
}

void NavGrid3D::rebuild(const Aabb& region) {
   rebuild(std::vector<Aabb>{region});
}

void NavGrid3D::rebuild(const std::vector<Aabb>& regions) {
   if (regions.empty()) return;
   if (_nx == 0) {rebuild(); return;}
   std::vector<size_t> columns;
   for (const Aabb& region : regions) {
      if (region.empty()) continue;
      const Aabb r = region.grown(_settings.radius + _settings.cell);
      const float c = _settings.cell;
      const long x0 = std::max(0l, (long)std::floor((r.lo.x - _area.lo.x) / c)), x1 = std::min((long)_nx - 1, (long)std::floor((r.hi.x - _area.lo.x) / c));
      const long z0 = std::max(0l, (long)std::floor((r.lo.z - _area.lo.z) / c)), z1 = std::min((long)_nz - 1, (long)std::floor((r.hi.z - _area.lo.z) / c));
      for (long z = z0; z <= z1; z++) for (long x = x0; x <= x1; x++) columns.push_back((size_t)z * _nx + (size_t)x);
   }
   std::sort(columns.begin(), columns.end());
   columns.erase(std::unique(columns.begin(), columns.end()), columns.end());
   Scratch scratch;
   for (size_t k : columns) buildColumn(k % _nx, k / _nx, scratch);
   for (size_t k : columns) join(k, AROUND);
}

/////////////////////////////////////////////////////////////////////////////////////////
void NavGrid3D::joinAll() {
   _joined.resize(_columns.size() * MAX_FLOORS);
   std::iota(_joined.begin(), _joined.end(), 0u);
   // (each pair of columns once: the other four ways are their neighbours')
   constexpr std::array<std::array<int, 2>, 4> HALF{{{1, 0}, {0, 1}, {1, 1}, {-1, 1}}};
   for (size_t k = 0; k < _columns.size(); k++) if (_columns[k].count) join(k, HALF);
}

NavCell NavGrid3D::joinedTo(NavCell cell) const {
   while (_joined[cell] != cell) cell = _joined[cell];
   return cell;
}

void NavGrid3D::join(size_t column, std::span<const std::array<int, 2>> ways) {
   const auto root = [this](NavCell c){
      while (_joined[c] != c) c = _joined[c] = _joined[_joined[c]];
      return c;
   };
   const long x = (long)(column % _nx), z = (long)(column / _nx);
   for (size_t f = 0; f < _columns[column].count; f++) {
      const NavCell cell = (NavCell)(column * MAX_FLOORS + f);
      for (const auto& [dx, dz] : ways) {
         const NavCell n = floorNear(x + dx, z + dz, yOf(cell), _settings.stepHeight);
         if (n == NO_CELL) continue;
         const NavCell a = root(cell), b = root(n);
         if (a != b) _joined[std::max(a, b)] = std::min(a, b);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void NavGrid3D::buildColumn(size_t x, size_t z, Scratch& scratch) {
   Column& col = _columns[z * _nx + x];
   col = Column{};
   const float c = _settings.cell;
   const float px = _area.lo.x + ((float)x + 0.5f) * c + NUDGE_X, pz = _area.lo.z + ((float)z + 0.5f) * c + NUDGE_Z;
   const float top = _area.hi.y + 1, bottom = _area.lo.y - 1;
   // every face the column's line crosses: its height, and whether it's going into a solid (going down) or out of one
   auto& [triangles, crossings] = scratch;
   _world.trianglesIn(Aabb({px - 1e-3f, bottom, pz - 1e-3f}, {px + 1e-3f, top, pz + 1e-3f}), triangles, _settings.mask);
   crossings.clear();
   for (uint32_t t : triangles) {
      const Triangle& tri = _world.triangle(t);
      const auto along = rayTriangle({px, top, pz}, {0, -1, 0}, tri, top - bottom);
      if (!along) continue;
      const V3 n = tri.normal();
      if (n.y == 0) continue; //(edge on)
      crossings.push_back({top - *along, n.y > 0 ? 1 : -1, n.y >= _walkableY});
   }
   std::sort(crossings.begin(), crossings.end(), [](const Crossing& a, const Crossing& b){return a.y > b.y;});
   // down the line: a floor is where it goes into something from the open, through a flat face, with room above
   int depth = 0;
   float ceiling = std::numeric_limits<float>::max();
   for (size_t i = 0; i < crossings.size();) {
      const float y = crossings[i].y;
      int change = 0;
      bool flat = false;
      for (; i < crossings.size() && y - crossings[i].y <= SAME; i++) {
         change += crossings[i].into;
         flat |= crossings[i].into > 0 && crossings[i].flat;
      }
      const int before = depth;
      depth = std::max(0, depth + change);
      if (before == 0 && depth > 0 && flat && ceiling - y >= _settings.height && col.count < MAX_FLOORS && roomAt({px, y, pz})) col.y[col.count++] = y;
      if (before > 0 && depth == 0) ceiling = y;
   }
}

bool NavGrid3D::roomAt(const V3& feet, float slack) const {
   const float s = _settings.stepHeight, r = _settings.radius - slack, h = _settings.height;
   const V3 a(feet.x, feet.y + std::min(s + r, h - r), feet.z), b(feet.x, feet.y + h - r, feet.z);
   return !_world.overlaps(Capsule{a, b, r}, _settings.mask);
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t NavGrid3D::walkableCount() const {
   size_t n = 0;
   for (const Column& c : _columns) n += c.count;
   return n;
}

std::vector<V3> NavGrid3D::walkableFloors() const {
   std::vector<V3> out;
   out.reserve(walkableCount());
   for (size_t col = 0; col < _columns.size(); col++) {
      for (size_t f = 0; f < _columns[col].count; f++) out.push_back(floorOf((NavCell)(col * MAX_FLOORS + f)));
   }
   return out;
}

V3 NavGrid3D::floorOf(NavCell cell) const {
   const size_t col = cell / MAX_FLOORS;
   const float c = _settings.cell;
   return {_area.lo.x + ((float)(col % _nx) + 0.5f) * c, yOf(cell), _area.lo.z + ((float)(col / _nx) + 0.5f) * c};
}

bool NavGrid3D::columnOf(const V3& p, long& x, long& z) const {
   if (_nx == 0) return false;
   x = (long)std::floor((p.x - _area.lo.x) / _settings.cell);
   z = (long)std::floor((p.z - _area.lo.z) / _settings.cell);
   return x >= 0 && z >= 0 && x < (long)_nx && z < (long)_nz;
}

NavCell NavGrid3D::floorNear(long x, long z, float y, float within) const {
   if (x < 0 || z < 0 || x >= (long)_nx || z >= (long)_nz) return NO_CELL;
   const Column& col = _columns[(size_t)z * _nx + (size_t)x];
   NavCell best = NO_CELL;
   float bestD = within;
   for (size_t f = 0; f < col.count; f++) {
      const float d = std::fabs(col.y[f] - y);
      if (d <= bestD) {bestD = d; best = cellOf((size_t)x, (size_t)z, f);}
   }
   return best;
}

/////////////////////////////////////////////////////////////////////////////////////////
NavCell NavGrid3D::cellAt(const V3& feet) const {
   long x, z;
   if (!columnOf(feet, x, z)) return NO_CELL;
   return floorNear(x, z, feet.y, _settings.stepHeight);
}

NavCell NavGrid3D::nearest(const V3& p, float maxDistance) const {
   long cx, cz;
   if (_nx == 0) return NO_CELL;
   cx = std::clamp((long)std::floor((p.x - _area.lo.x) / _settings.cell), 0l, (long)_nx - 1);
   cz = std::clamp((long)std::floor((p.z - _area.lo.z) / _settings.cell), 0l, (long)_nz - 1);
   const long rings = (long)std::ceil(maxDistance / _settings.cell) + 1;
   NavCell best = NO_CELL;
   float bestD = maxDistance;
   for (long ring = 0; ring <= rings; ring++) {
      if (best != NO_CELL && (float)(ring - 1) * _settings.cell > bestD) break;
      for (long z = cz - ring; z <= cz + ring; z++) {
         for (long x = cx - ring; x <= cx + ring; x++) {
            if (std::max(std::labs(x - cx), std::labs(z - cz)) != ring || x < 0 || z < 0 || x >= (long)_nx || z >= (long)_nz) continue;
            const Column& col = _columns[(size_t)z * _nx + (size_t)x];
            for (size_t f = 0; f < col.count; f++) {
               const NavCell cell = cellOf((size_t)x, (size_t)z, f);
               const float d = (floorOf(cell) - p).magnitude();
               if (d < bestD || (d == bestD && cell < best)) {bestD = d; best = cell;}
            }
         }
      }
   }
   return best;
}

/////////////////////////////////////////////////////////////////////////////////////////
void NavGrid3D::neighbours(NavCell cell, std::vector<NavCell>& out) const {
   out.clear();
   if (!exists(cell)) return;
   const size_t col = cell / MAX_FLOORS;
   const long x = (long)(col % _nx), z = (long)(col / _nx);
   const float y = yOf(cell), s = _settings.stepHeight;
   for (const auto& [dx, dz] : AROUND) {
      const NavCell n = floorNear(x + dx, z + dz, y, s);
      if (n == NO_CELL) continue;
      // across a corner, only if both sides of it can be walked too (no cutting corners)
      if (dx != 0 && dz != 0 && (floorNear(x + dx, z, y, s) == NO_CELL || floorNear(x, z + dz, y, s) == NO_CELL)) continue;
      out.push_back(n);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NavGrid3D::walkableLine(const V3& from, const V3& to) const {
   return walkableLine(from, to, [&](NavCell, const V3& feet){return roomAt(feet, LINE_SLACK);});
}

template <typename Room>
bool NavGrid3D::walkableLine(const V3& from, const V3& to, const Room& room) const {
   NavCell at = cellAt(from);
   if (at == NO_CELL) return false;
   float y = yOf(at);
   const V3 d(to.x - from.x, 0, to.z - from.z);
   const float length = d.magnitude();
   const int samples = (int)std::ceil(length / std::min(_settings.cell * 0.5f, _settings.radius * 0.5f));
   for (int i = 1; i <= samples; i++) {
      const V3 p = from + d * ((float)i / (float)samples);
      long x, z;
      if (!columnOf(p, x, z)) return false;
      const NavCell n = floorNear(x, z, y, _settings.stepHeight);
      if (n == NO_CELL) return false;
      y = yOf(n);
      if (!room(n, {p.x, y, p.z})) return false;
   }
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<std::vector<V3>> NavGrid3D::path(const V3& from, const V3& to, size_t maxCells, const NavAvoid& avoid) const {
   NavCell start = cellAt(from);
   if (start == NO_CELL) start = nearest(from, _settings.cell * 2);
   NavCell goal = cellAt(to);
   if (goal == NO_CELL) goal = nearest(to, _settings.cell * 2);
   if (start == NO_CELL || goal == NO_CELL) return std::nullopt;
   // A*: steps of a cell (diagonals √2), a step up or down costing its height besides
   const V3 g = floorOf(goal);
   auto estimate = [&](NavCell c){
      const V3 p = floorOf(c);
      const float dx = std::fabs(p.x - g.x), dz = std::fabs(p.z - g.z);
      return (std::max(dx, dz) + (SQRT2 - 1) * std::min(dx, dz)) * LEAN;
   };
   // (each thread's own, kept from one search to the next)
   thread_local SearchedCells seen;
   thread_local std::vector<Open> open; //a heap (ties: the lower cell first, so it's the same every time)
   if (joinedTo(start) != joinedTo(goal)) return std::nullopt; //(shut off from each other: not looked for all over)
   seen.clear();
   open.clear();
   const auto push = [&](float cost, NavCell c){
      const float left = estimate(c);
      open.push_back({cost + left, left, c});
      std::push_heap(open.begin(), open.end(), std::greater<>());
   };
   seen.at(start) = {0, NO_CELL};
   push(0, start);
   size_t expanded = 0;
   bool found = false;
   while (!open.empty()) {
      const auto [f, left, cell] = open.front();
      std::pop_heap(open.begin(), open.end(), std::greater<>());
      open.pop_back();
      SearchedCells::Node& reached = seen.at(cell);
      if (reached.done) continue; //(a stale entry: looked on from already, reached more cheaply)
      reached.done = true; //(once each: leaning, one may turn out to be nearer after all, but by no more than the lean)
      const float cost = reached.cost;
      if (cell == goal) {found = true; break;}
      if (++expanded > maxCells) break;
      // (as neighbours() has them, each side's floor looked up once: the four sides come before the corners)
      const size_t col = cell / MAX_FLOORS;
      const long x = (long)(col % _nx), z = (long)(col / _nx);
      const float y = yOf(cell);
      std::array<bool, 4> side{};
      for (size_t k = 0; k < AROUND.size(); k++) {
         const auto [dx, dz] = AROUND[k];
         const bool corner = k >= 4;
         if (corner && !(side[dx > 0 ? 0 : 1] && side[dz > 0 ? 2 : 3])) continue;
         const NavCell n = floorNear(x + dx, z + dz, y, _settings.stepHeight);
         if (n == NO_CELL) continue;
         if (!corner) side[k] = true;
         const float across = (corner ? SQRT2 : 1.f) * _settings.cell;
         float c = cost + (across + std::fabs(yOf(n) - y));
         if (avoid.radius > 0) {
            const V3 p = floorOf(n);
            const float ax = p.x - avoid.at.x, az = p.z - avoid.at.z, off = std::sqrt(ax * ax + az * az);
            if (off < avoid.radius) c += across * avoid.cost * (1 - off / avoid.radius);
         }
         SearchedCells::Node& node = seen.at(n);
         if (node.done || node.cost <= c) continue;
         node = {c, cell};
         push(c, n);
      }
   }
   if (!found) return std::nullopt;
   std::vector<V3> cells;
   for (NavCell c = goal; c != NO_CELL; c = seen.at(c).from) cells.push_back(floorOf(c));
   std::reverse(cells.begin(), cells.end());
   cells.front() = cellAt(from) != NO_CELL ? V3(from.x, cells.front().y, from.z) : cells.front();
   cells.back() = cellAt(to) != NO_CELL ? V3(to.x, cells.back().y, to.z) : cells.back();
   // Its lines cross the same cells again and again, each at other points: a cell with nothing near it, wherever in it a
   // body stands, has room at them all, so that's looked at once a cell.
   thread_local SearchedCells rooms; //(from: 1 with nothing near, 0 with something)
   rooms.clear();
   const auto room = [&](NavCell cell, const V3& feet){
      SearchedCells::Node& known = rooms.at(cell);
      if (known.from == NO_CELL) {
         const V3 floor = floorOf(cell);
         const float r = _settings.radius, out = _settings.cell * 0.5f + r + 0.01f;
         const float low = std::min(_settings.stepHeight, _settings.height - 2 * r) - 0.01f;
         known.from = _world.anyNear(Aabb{floor + V3(-out, low, -out), floor + V3(out, _settings.height + 0.01f, out)}, _settings.mask) ? 0 : 1;
      }
      return known.from == 1 || roomAt(feet, LINE_SLACK);
   };
   // pulled straight: from each corner, on to the furthest point it can walk straight to
   std::vector<V3> pulled{cells.front()};
   size_t i = 0;
   while (i + 1 < cells.size()) {
      // (further and further on, twice as far each time, till it can't; then back between the last two: each line looked at
      // goes all the way from the corner, so looking at every cell's would be the square of the way's length)
      const auto straight = [&](size_t to){
         return walkableLine(cells[i], cells[to], room) && !(avoid.radius > 0 && passesNearer(cells, i, to, avoid.at));
      };
      size_t j = i + 1, cannot = cells.size();
      for (size_t on = 1; j + 1 < cells.size(); on *= 2) {
         const size_t to = std::min(j + on, cells.size() - 1);
         if (!straight(to)) {cannot = to; break;}
         j = to;
      }
      while (j + 1 < cannot && cannot < cells.size()) {
         const size_t middle = (j + cannot) / 2;
         if (straight(middle)) j = middle;
         else cannot = middle;
      }
      pulled.push_back(cells[j]);
      i = j;
   }
   return pulled;
}
