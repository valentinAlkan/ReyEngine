#include "Destructible3D.h"
#include <algorithm>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron Physics3D::jaggedLump(const V3& center, float radius, uint64_t seed, int cuts) {
   SplitMix64 rng(seed);
   // a box turned any way: x at random, y at right angles to it, z the third
   const V3 x = rng.direction();
   const V3 y = x.cross(rng.direction()).normalize().value_or(x.cross(V3(0, 1, 0)).normalize().value_or(V3(0, 0, 1)));
   const V3 z = x.cross(y);
   ConvexPolyhedron lump = ConvexPolyhedron::box(center, V3(radius, radius, radius), {x, y, z});
   for (int i = 0; i < cuts; i++) {
      const V3 n = rng.direction();
      const ConvexPolyhedron cut = lump.clipped(Plane::through(center + n * (radius * rng.range(0.55f, 0.95f)), n));
      if (!cut.empty()) lump = cut;
   }
   return lump;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> Physics3D::fracture(std::vector<ConvexPolyhedron> pieces, uint64_t seed, size_t count, float minVolume) {
   SplitMix64 rng(seed);
   std::erase_if(pieces, [](const ConvexPolyhedron& p){return p.empty();});
   std::vector<float> volumes;
   for (const auto& p : pieces) volumes.push_back(p.volume());
   while (pieces.size() < count) {
      const auto biggest = (size_t)(std::max_element(volumes.begin(), volumes.end()) - volumes.begin());
      if (pieces.empty() || volumes[biggest] <= minVolume) break;
      // through its middle, give or take, at random
      const ConvexPolyhedron& p = pieces[biggest];
      const V3 size = p.bounds().size();
      const V3 jitter(rng.range(-0.15f, 0.15f) * size.x, rng.range(-0.15f, 0.15f) * size.y, rng.range(-0.15f, 0.15f) * size.z);
      auto [a, b] = p.split(Plane::through(p.centroid() + jitter, rng.direction()));
      if (a.empty() || b.empty()) {
         volumes[biggest] = 0; //won't split (too thin that way): leave it be
         continue;
      }
      volumes[biggest] = a.volume();
      pieces[biggest] = std::move(a);
      volumes.push_back(b.volume());
      pieces.push_back(std::move(b));
   }
   return pieces;
}

namespace {
   /// two faces on the same plane, back to back
   bool backToBack(const Plane& a, const Plane& b){
      return a.normal.dot(b.normal) < -0.99999f && std::fabs(a.offset + b.offset) <= PLANE_EPSILON * 2;
   }
   bool samePlane(const Plane& a, const Plane& b){
      return a.normal.dot(b.normal) > 0.99999f && std::fabs(a.offset - b.offset) <= PLANE_EPSILON * 2;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D::DestructibleSolid3D(ConvexPolyhedron solid, size_t maxCells)
: DestructibleSolid3D(std::move(solid), Limits{maxCells})
{}

DestructibleSolid3D::DestructibleSolid3D(ConvexPolyhedron solid, const Limits& limits)
: _madeFaces(solid.planes())
, _limits(limits)
{
   if (!solid.empty()) _cells.push_back(std::move(solid));
   update(std::vector<uint32_t>(_cells.size(), NEW), bounds());
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D::DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, size_t maxCells)
: DestructibleSolid3D(std::move(cells), std::move(madeFaces), Limits{maxCells})
{}

DestructibleSolid3D::DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, const Limits& limits)
: _cells(std::move(cells))
, _madeFaces(std::move(madeFaces))
, _limits(limits)
{
   std::erase_if(_cells, [](const ConvexPolyhedron& c){return c.empty();});
   update(std::vector<uint32_t>(_cells.size(), NEW), bounds());
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<CarveResult> DestructibleSolid3D::carve(const ConvexPolyhedron& piece) {
   return carve(std::vector<ConvexPolyhedron>{piece});
}

std::optional<CarveResult> DestructibleSolid3D::carve(const std::vector<ConvexPolyhedron>& pieces) {
   CarveResult result;
   std::vector<uint32_t> was(_cells.size());
   for (size_t i = 0; i < _cells.size(); i++) was[i] = (uint32_t)i;
   Aabb changed;
   for (const ConvexPolyhedron& piece : pieces) {
      if (piece.empty()) continue;
      std::vector<ConvexPolyhedron> cells, cut;
      std::vector<uint32_t> kept;
      for (size_t i = 0; i < _cells.size(); i++) {
         ConvexPolyhedron in = _cells[i].intersection(piece);
         if (in.empty()) {
            cells.push_back(std::move(_cells[i]));
            kept.push_back(was[i]);
            continue;
         }
         changed.add(_cells[i].bounds());
         for (auto& left : _cells[i].minus(piece)) cut.push_back(std::move(left));
         result.removed.push_back(std::move(in));
      }
      for (auto& c : cut) {
         cells.push_back(std::move(c));
         kept.push_back(NEW);
      }
      _cells = std::move(cells);
      was = std::move(kept);
   }
   if (result.removed.empty()) return {};
   merge(was, changed);
   // what's too small or thin to stand crumbles
   std::vector<ConvexPolyhedron> standing;
   std::vector<uint32_t> standingWas;
   for (size_t i = 0; i < _cells.size(); i++) {
      ConvexPolyhedron& c = _cells[i];
      if (was[i] == NEW && (c.volume() < _limits.minVolume || c.thickness() < _limits.minThickness)) {
         result.crumbled.push_back(std::move(c));
         continue;
      }
      standing.push_back(std::move(c));
      standingWas.push_back(was[i]);
   }
   _cells = std::move(standing);
   // broken into more than it can be: all of it
   if (_cells.size() > _limits.maxCells) {
      result.collapsed = true;
      for (auto& c : _cells) result.crumbled.push_back(std::move(c));
      _cells.clear();
      standingWas.clear();
   }
   update(standingWas, changed);
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::merge(std::vector<uint32_t>& was, Aabb& changed) {
   // each new cell tried against every other near it; a pair convex together made one, which is new and tried in turn
   std::vector<char> gone(_cells.size(), 0);
   std::vector<size_t> work;
   for (size_t i = 0; i < _cells.size(); i++) if (was[i] == NEW) work.push_back(i);
   std::reverse(work.begin(), work.end()); //(taken from the back: the first new one first)
   while (!work.empty()) {
      const size_t i = work.back();
      work.pop_back();
      if (gone[i]) continue;
      const Aabb near = _cells[i].bounds().grown(PLANE_EPSILON * 4);
      for (size_t j = 0; j < _cells.size(); j++) {
         if (j == i || gone[j] || !near.overlaps(_cells[j].bounds())) continue;
         auto both = _cells[i].mergedWith(_cells[j]);
         if (!both) continue;
         gone[i] = gone[j] = 1;
         changed.add(_cells[j].bounds());
         _cells.push_back(std::move(*both));
         was.push_back(NEW);
         gone.push_back(0);
         work.push_back(_cells.size() - 1);
         break;
      }
   }
   std::vector<ConvexPolyhedron> cells;
   std::vector<uint32_t> keptWas;
   for (size_t i = 0; i < _cells.size(); i++) {
      if (gone[i]) continue;
      cells.push_back(std::move(_cells[i]));
      keptWas.push_back(was[i]);
   }
   _cells = std::move(cells);
   was = std::move(keptWas);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> DestructibleSolid3D::take(const std::vector<size_t>& cells) {
   std::vector<ConvexPolyhedron> out;
   std::vector<char> taken(_cells.size(), 0);
   Aabb changed;
   for (size_t i : cells) {
      if (i >= _cells.size() || taken[i]) continue;
      taken[i] = 1;
      out.push_back(_cells[i]);
      changed.add(_cells[i].bounds());
   }
   if (out.empty()) return out;
   std::vector<ConvexPolyhedron> left;
   std::vector<uint32_t> was;
   for (size_t i = 0; i < _cells.size(); i++) {
      if (taken[i]) continue;
      left.push_back(std::move(_cells[i]));
      was.push_back((uint32_t)i);
   }
   _cells = std::move(left);
   update(was, changed);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::work(size_t i, std::vector<uint32_t>& neighbours, std::vector<SurfaceTriangle>& surface) const {
   neighbours.clear();
   surface.clear();
   std::vector<Polygon> exposed, next;
   std::vector<Triangle> triangles;
   const ConvexPolyhedron& cell = _cells[i];
   const Aabb near = cell.bounds().grown(PLANE_EPSILON * 4);
   std::vector<size_t> close; //(the cells near it, once)
   for (size_t j = 0; j < _cells.size(); j++) if (j != i && near.overlaps(_cells[j].bounds())) close.push_back(j);
   for (size_t f = 0; f < cell.faces().size(); f++) {
      const Plane& plane = cell.planes()[f];
      exposed.assign(1, cell.faces()[f]);
      for (size_t j : close) {
         const ConvexPolyhedron& other = _cells[j];
         for (size_t g = 0; g < other.faces().size() && !exposed.empty(); g++) {
            if (!backToBack(plane, other.planes()[g])) continue;
            if (contactArea(other.faces()[g], other.planes()[g], cell.faces()[f], plane, PLANE_EPSILON * 2, 0.99999f) >= MIN_CONTACT_AREA) {
               neighbours.push_back((uint32_t)j);
            }
            next.clear();
            for (const Polygon& e : exposed) subtractCoplanar(e, other.faces()[g], other.planes()[g].normal, next);
            std::swap(exposed, next);
         }
      }
      const bool made = std::any_of(_madeFaces.begin(), _madeFaces.end(), [&](const Plane& m){return samePlane(m, plane);});
      for (const Polygon& e : exposed) {
         triangles.clear();
         triangulate(e, triangles);
         for (const Triangle& t : triangles) surface.push_back({t, !made});
      }
   }
   std::sort(neighbours.begin(), neighbours.end());
   neighbours.erase(std::unique(neighbours.begin(), neighbours.end()), neighbours.end());
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::update(const std::vector<uint32_t>& was, const Aabb& changed) {
   _revision++;
   const size_t n = _cells.size();
   // which each was: what's kept of the old, moved to where they are now
   size_t before = 0;
   for (uint32_t w : was) if (w != NEW) before = std::max(before, (size_t)w + 1);
   before = std::max(before, _neighbours.size());
   std::vector<uint32_t> now(before, NEW);
   for (size_t i = 0; i < n; i++) if (was[i] != NEW) now[was[i]] = (uint32_t)i;
   const Aabb region = changed.grown(PLANE_EPSILON * 8);
   std::vector<char> dirty(n);
   for (size_t i = 0; i < n; i++) dirty[i] = was[i] == NEW || was[i] >= _neighbours.size() || _cells[i].bounds().overlaps(region);
   std::vector<std::vector<uint32_t>> neighbours(n);
   std::vector<std::vector<SurfaceTriangle>> surfaces(n);
   for (size_t i = 0; i < n; i++) {
      if (dirty[i]) continue;
      for (uint32_t o : _neighbours[was[i]]) {
         const uint32_t j = o < now.size() ? now[o] : NEW;
         if (j != NEW && !dirty[j]) neighbours[i].push_back(j);
      }
      surfaces[i] = std::move(_cellSurface[was[i]]);
   }
   for (size_t i = 0; i < n; i++) {
      if (!dirty[i]) continue;
      work(i, neighbours[i], surfaces[i]);
      for (uint32_t j : neighbours[i]) if (!dirty[j]) neighbours[j].push_back((uint32_t)i);
   }
   for (auto& list : neighbours) {
      std::sort(list.begin(), list.end());
      list.erase(std::unique(list.begin(), list.end()), list.end());
   }
   _neighbours = std::move(neighbours);
   _cellSurface = std::move(surfaces);
   _surface.clear();
   for (const auto& s : _cellSurface) _surface.insert(_surface.end(), s.begin(), s.end());
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<std::vector<size_t>> DestructibleSolid3D::components() const {
   std::vector<std::vector<size_t>> out;
   std::vector<char> seen(_cells.size(), 0);
   std::vector<size_t> stack;
   for (size_t start = 0; start < _cells.size(); start++) {
      if (seen[start]) continue;
      out.emplace_back();
      seen[start] = 1;
      stack.assign(1, start);
      while (!stack.empty()) {
         const size_t c = stack.back();
         stack.pop_back();
         out.back().push_back(c);
         for (uint32_t n : _neighbours[c]) if (!seen[n]) {seen[n] = 1; stack.push_back(n);}
      }
      std::sort(out.back().begin(), out.back().end());
   }
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
float DestructibleSolid3D::volume() const {
   float v = 0;
   for (const auto& c : _cells) v += c.volume();
   return v;
}

/////////////////////////////////////////////////////////////////////////////////////////
Aabb DestructibleSolid3D::bounds() const {
   Aabb box;
   for (const auto& c : _cells) box.add(c.bounds());
   return box;
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D DestructibleSolid3D::transformed(const Mat3& rotation, const V3& translation) const {
   std::vector<ConvexPolyhedron> cells;
   for (const auto& c : _cells) cells.push_back(c.transformed(rotation, translation));
   std::vector<Plane> made;
   for (const Plane& p : _madeFaces) {
      const V3 n = rotation * p.normal;
      made.push_back({n, p.offset + n.dot(translation)});
   }
   return DestructibleSolid3D(std::move(cells), std::move(made), _limits);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<Triangle> DestructibleSolid3D::getTriangles() const {
   std::vector<Triangle> out;
   out.reserve(_surface.size());
   for (const auto& s : _surface) out.push_back(s.triangle);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::contains(const V3& p) const {
   return std::any_of(_cells.begin(), _cells.end(), [&p](const ConvexPolyhedron& c){return c.contains(p);});
}
