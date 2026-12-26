#include "Destructible3D.h"
#include <algorithm>
#include <limits>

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
      // (one draw a statement; z first, as SplitMix64::direction)
      const float jitterZ = rng.range(-0.15f, 0.15f) * size.z;
      const float jitterY = rng.range(-0.15f, 0.15f) * size.y;
      const float jitterX = rng.range(-0.15f, 0.15f) * size.x;
      const V3 jitter(jitterX, jitterY, jitterZ);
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
   /// a polygon's middle (its area's centroid), and its area
   std::pair<V3, float> middleOf(const Polygon& polygon){
      V3 sum;
      float area = 0;
      for (size_t k = 1; k + 1 < polygon.size(); k++) {
         const float a = (polygon[k] - polygon[0]).cross(polygon[k + 1] - polygon[0]).magnitude() * 0.5f;
         sum += (polygon[0] + polygon[k] + polygon[k + 1]) * (a / 3.f);
         area += a;
      }
      if (area <= 0) {
         for (const V3& p : polygon) sum += p;
         return {sum / (float)std::max<size_t>(1, polygon.size()), 0.f};
      }
      return {sum / area, area};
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
   update(std::vector<uint32_t>(_cells.size(), NEW));
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D::DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, size_t maxCells)
: DestructibleSolid3D(std::move(cells), std::move(madeFaces), Limits{maxCells})
{}

DestructibleSolid3D::DestructibleSolid3D(std::vector<ConvexPolyhedron> cells, std::vector<Plane> madeFaces, const Limits& limits, std::vector<Crack> cracks)
: _cells(std::move(cells))
, _madeFaces(std::move(madeFaces))
, _limits(limits)
, _cracks(std::move(cracks))
{
   std::erase_if(_cells, [](const ConvexPolyhedron& c){return c.empty();});
   update(std::vector<uint32_t>(_cells.size(), NEW));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<CarveResult> DestructibleSolid3D::carve(const ConvexPolyhedron& piece) {
   return carve(std::vector<ConvexPolyhedron>{piece});
}

std::optional<CarveResult> DestructibleSolid3D::carve(const std::vector<ConvexPolyhedron>& pieces) {
   CarveResult result;
   std::vector<uint32_t> was(_cells.size());
   for (size_t i = 0; i < _cells.size(); i++) was[i] = (uint32_t)i;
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
         for (auto& left : leftOf(_cells[i], piece)) cut.push_back(std::move(left));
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
   merge(was);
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
   // broken into more than it can be: its smallest cells, the nearer where it was carved the sooner, till it's within it
   // again (by size, weighed more the further off: half a metre off as twice as big, a metre five times, and so on; in
   // order of that, then of place, so it's the same every time). (The smallest anywhere were scattered all over a cut-up
   // wall, and each gone had its neighbours worked out again.)
   if (_cells.size() > _limits.maxCells && _limits.crumbleSmallest) {
      constexpr float NEAR = 0.5f; //metres
      Aabb carved;
      for (const ConvexPolyhedron& piece : pieces) if (!piece.empty()) carved.add(piece.bounds());
      std::vector<size_t> order(_cells.size());
      std::vector<float> weight(_cells.size());
      for (size_t i = 0; i < _cells.size(); i++) {
         order[i] = i;
         const Aabb box = _cells[i].bounds();
         const V3 gap(std::max({0.f, box.lo.x - carved.hi.x, carved.lo.x - box.hi.x}),
                      std::max({0.f, box.lo.y - carved.hi.y, carved.lo.y - box.hi.y}),
                      std::max({0.f, box.lo.z - carved.hi.z, carved.lo.z - box.hi.z}));
         weight[i] = _cells[i].volume() * (1 + gap.dot(gap) / (NEAR * NEAR));
      }
      std::stable_sort(order.begin(), order.end(), [&weight](size_t a, size_t b){return weight[a] < weight[b];});
      std::vector<char> crumble(_cells.size(), 0);
      for (size_t k = 0; k < _cells.size() - _limits.maxCells; k++) crumble[order[k]] = 1;
      std::vector<ConvexPolyhedron> kept;
      std::vector<uint32_t> keptWas;
      for (size_t i = 0; i < _cells.size(); i++) {
         if (crumble[i]) {
            result.crumbled.push_back(std::move(_cells[i]));
            result.trimmed++;
            continue;
         }
         kept.push_back(std::move(_cells[i]));
         keptWas.push_back(standingWas[i]);
      }
      _cells = std::move(kept);
      standingWas = std::move(keptWas);
   }
   // broken into more than it can be: all of it
   if (_cells.size() > _limits.maxCells) {
      result.collapsed = true;
      for (auto& c : _cells) result.crumbled.push_back(std::move(c));
      _cells.clear();
      standingWas.clear();
   }
   update(standingWas);
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> DestructibleSolid3D::leftOf(const ConvexPolyhedron& cell, const ConvexPolyhedron& piece) const {
   std::vector<ConvexPolyhedron> asGiven = cell.minus(piece);
   if (_limits.up.x == 0 && _limits.up.y == 0 && _limits.up.z == 0) return asGiven;
   // Only where it's undercut (the piece reaches its foot): elsewhere, level faces split off across the whole of it
   // leave long wedges a later cut a little turned trims to slivers, which crumble the length of the wall
   const auto lowest = [&](const ConvexPolyhedron& p){
      float low = std::numeric_limits<float>::infinity();
      for (const Polygon& f : p.faces()) for (const V3& v : f) low = std::min(low, v.dot(_limits.up));
      return low;
   };
   if (lowest(piece) > lowest(cell) + 0.001f) return asGiven;
   // in level slabs, unless that leaves anything to crumble (a band as thin as a cut beside its end, say)
   std::vector<ConvexPolyhedron> level = cell.minus(piece, _limits.up);
   for (const ConvexPolyhedron& c : level) {
      if (c.volume() < _limits.minVolume || c.thickness() < _limits.minThickness) return asGiven;
   }
   return level;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::merge(std::vector<uint32_t>& was) {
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
         if (!_cracks.empty() && acrossCrack(_cells[i], _cells[j])) continue; //(cracked apart: they stay apart)
         auto both = _cells[i].mergedWith(_cells[j]);
         if (!both) continue;
         gone[i] = gone[j] = 1;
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
   for (size_t i : cells) {
      if (i >= _cells.size() || taken[i]) continue;
      taken[i] = 1;
      out.push_back(_cells[i]);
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
   // cracks that no cells of it lie by any more: gone with what's taken
   std::erase_if(_cracks, [&](const Crack& c){
      const Aabb patch = c.patch.grown(PLANE_EPSILON * 4);
      int by = 0;
      for (const auto& cell : _cells) if (cell.bounds().overlaps(patch) && ++by == 2) return false;
      return true;
   });
   update(was);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::work(size_t i, std::vector<CellJoint>& joints, std::vector<SurfaceTriangle>& surface, std::vector<uint32_t>& touching) const {
   joints.clear();
   surface.clear();
   touching.clear();
   std::vector<Polygon> exposed, next;
   std::vector<Triangle> triangles;
   // each joint's patch summed up, about a point of it (its first corner: near, for precision): area, first and second
   // moments, and the biggest piece of it (whose normal it takes)
   struct Sum {V3 ref, first, diagonal, off; float area = 0, biggest = 0;};
   std::vector<Sum> sums;
   const ConvexPolyhedron& cell = _cells[i];
   const Aabb near = cell.bounds().grown(PLANE_EPSILON * 4);
   std::vector<size_t> close; //(the cells near it, once)
   for (size_t j = 0; j < _cells.size(); j++) if (j != i && near.overlaps(_cells[j].bounds())) close.push_back(j);
   for (size_t f = 0; f < cell.faces().size(); f++) {
      const Plane& plane = cell.planes()[f];
      exposed.assign(1, cell.faces()[f]);
      const Aabb faceBox = polygonBounds(cell.faces()[f]).grown(PLANE_EPSILON * 4); //(a cell not near the face itself can't touch it)
      for (size_t j : close) {
         const ConvexPolyhedron& other = _cells[j];
         if (!faceBox.overlaps(other.bounds())) continue;
         for (size_t g = 0; g < other.faces().size() && !exposed.empty(); g++) {
            if (!backToBack(plane, other.planes()[g])) continue;
            if (faceBox.overlaps(polygonBounds(other.faces()[g])) && (touching.empty() || touching.back() != j)) touching.push_back((uint32_t)j);
            // glued where they lie against each other (enough of them, and not cracked apart there)
            const Polygon contact = contactPolygon(other.faces()[g], other.planes()[g], cell.faces()[f], plane, PLANE_EPSILON * 2, 0.99999f);
            if (contact.size() >= 3) {
               const auto [middle, area] = middleOf(contact);
               if (area >= MIN_CONTACT_AREA && !cracked(plane, middle)) {
                  size_t k = 0;
                  while (k < joints.size() && joints[k].cell != j) k++;
                  if (k == joints.size()) {
                     joints.push_back({(uint32_t)j, 0, {}, plane.normal, {}});
                     sums.push_back({contact[0]});
                  }
                  Sum& sum = sums[k];
                  // (a triangle's: area A, first moment A (a+b+c)/3, second A/12 (aa^T + bb^T + cc^T + ss^T), s = a+b+c)
                  for (size_t t = 1; t + 1 < contact.size(); t++) {
                     const V3 a = contact[0] - sum.ref, b = contact[t] - sum.ref, d = contact[t + 1] - sum.ref, e = a + b + d;
                     const float at = (b - a).cross(d - a).magnitude() * 0.5f;
                     sum.area += at;
                     sum.first += e * (at / 3);
                     sum.diagonal += V3(a.x * a.x + b.x * b.x + d.x * d.x + e.x * e.x, a.y * a.y + b.y * b.y + d.y * d.y + e.y * e.y, a.z * a.z + b.z * b.z + d.z * d.z + e.z * e.z) * (at / 12);
                     sum.off += V3(a.x * a.y + b.x * b.y + d.x * d.y + e.x * e.y, a.x * a.z + b.x * b.z + d.x * d.z + e.x * e.z, a.y * a.z + b.y * b.z + d.y * d.z + e.y * e.z) * (at / 12);
                  }
                  if (area > sum.biggest) {
                     sum.biggest = area;
                     joints[k].normal = plane.normal;
                  }
                  for (const V3& p : contact) joints[k].patch.add(p);
               }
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
   // each joint about its middle
   for (size_t k = 0; k < joints.size(); k++) {
      const Sum& sum = sums[k];
      CellJoint& joint = joints[k];
      if (!(sum.area > 0)) continue;
      const V3 m = sum.first / sum.area;
      joint.area = sum.area;
      joint.at = sum.ref + m;
      joint.secondDiagonal = sum.diagonal - V3(m.x * m.x, m.y * m.y, m.z * m.z) * sum.area;
      joint.secondOff = sum.off - V3(m.x * m.y, m.x * m.z, m.y * m.z) * sum.area;
   }
   std::sort(joints.begin(), joints.end(), [](const CellJoint& a, const CellJoint& b){return a.cell < b.cell;});
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::cracked(const Plane& plane, const V3& at) const {
   for (const Crack& c : _cracks) {
      if (!c.patch.grown(PLANE_EPSILON * 4).contains(at)) continue;
      if (samePlane(c.plane, plane) || samePlane({c.plane.normal * -1.f, -c.plane.offset}, plane)) return true;
   }
   return false;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::acrossCrack(const ConvexPolyhedron& a, const ConvexPolyhedron& b) const {
   for (const Crack& c : _cracks) {
      const Aabb patch = c.patch.grown(PLANE_EPSILON * 4);
      if (!patch.overlaps(a.bounds()) || !patch.overlaps(b.bounds())) continue;
      auto onIt = [&](const ConvexPolyhedron& p){
         return std::any_of(p.planes().begin(), p.planes().end(), [&](const Plane& q){
            return samePlane(c.plane, q) || samePlane({c.plane.normal * -1.f, -c.plane.offset}, q);
         });
      };
      if (onIt(a) && onIt(b)) return true;
   }
   return false;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::crackThrough(uint32_t cell, const Plane& plane) {
   if (cell >= _cells.size()) return false;
   auto [under, over] = _cells[cell].split(plane);
   if (under.empty() || over.empty() || !(under.volume() > 1e-9f) || !(over.volume() > 1e-9f)) return false;
   // where they lie together: the face of each on the plane
   Aabb patch;
   for (const Polygon& f : under.faces()) {
      bool on = true;
      for (const V3& v : f) on = on && std::abs(plane.distance(v)) < PLANE_EPSILON * 4;
      if (on) for (const V3& v : f) patch.add(v);
   }
   if (patch.empty()) return false;
   _cracks.push_back({plane, patch});
   _cells[cell] = std::move(under);
   _cells.push_back(std::move(over));
   std::vector<uint32_t> was(_cells.size());
   for (size_t i = 0; i < was.size(); i++) was[i] = (uint32_t)i;
   was[cell] = NEW;
   was.back() = NEW;
   update(was);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
CellJoint Physics3D::jointOf(const Polygon& patch, const V3& normal, uint32_t cell) {
   CellJoint joint{cell, 0, {}, normal, {}};
   if (patch.size() < 3) return joint;
   const V3 ref = patch[0];
   V3 first, diagonal, off;
   float area = 0;
   for (size_t t = 1; t + 1 < patch.size(); t++) {
      const V3 a{}, b = patch[t] - ref, d = patch[t + 1] - ref, e = a + b + d;
      const float at = b.cross(d).magnitude() * 0.5f;
      area += at;
      first += e * (at / 3);
      diagonal += V3(b.x * b.x + d.x * d.x + e.x * e.x, b.y * b.y + d.y * d.y + e.y * e.y, b.z * b.z + d.z * d.z + e.z * e.z) * (at / 12);
      off += V3(b.x * b.y + d.x * d.y + e.x * e.y, b.x * b.z + d.x * d.z + e.x * e.z, b.y * b.z + d.y * d.z + e.y * e.z) * (at / 12);
   }
   for (const V3& v : patch) joint.patch.add(v);
   if (!(area > 0)) return joint;
   const V3 m = first / area;
   joint.area = area;
   joint.at = ref + m;
   joint.secondDiagonal = diagonal - V3(m.x * m.x, m.y * m.y, m.z * m.z) * area;
   joint.secondOff = off - V3(m.x * m.y, m.x * m.z, m.y * m.z) * area;
   return joint;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::crack(uint32_t a, uint32_t b) {
   if (a >= _joints.size() || b >= _joints.size()) return false;
   auto& joints = _joints[a];
   const auto joint = std::find_if(joints.begin(), joints.end(), [b](const CellJoint& k){return k.cell == b;});
   if (joint == joints.end()) return false;
   _cracks.push_back({{joint->normal, joint->normal.dot(joint->at)}, joint->patch});
   auto unglue = [&](uint32_t from, uint32_t to){
      std::erase_if(_joints[from], [to](const CellJoint& k){return k.cell == to;});
      std::erase(_neighbours[from], to);
   };
   unglue(a, b);
   unglue(b, a);
   _revision++;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D DestructibleSolid3D::part(const std::vector<size_t>& cells, std::vector<Crack> cracks) const {
   DestructibleSolid3D out(std::vector<ConvexPolyhedron>{}, _madeFaces, _limits, std::move(cracks));
   // (as this was worked out, then the rest gone)
   out._joints.resize(_joints.size());
   out._touching.resize(_touching.size());
   out._cellSurface.resize(_cellSurface.size());
   out._cellBounds = _cellBounds;
   std::vector<uint32_t> was;
   for (size_t c : cells) {
      if (c >= _cells.size()) continue;
      out._joints[c] = _joints[c];
      out._touching[c] = _touching[c];
      out._cellSurface[c] = _cellSurface[c];
      out._cells.push_back(_cells[c]);
      was.push_back((uint32_t)c);
   }
   out.update(was);
   out._changed.clear(); //(nothing's changed: it's new)
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::update(const std::vector<uint32_t>& was) {
   _revision++;
   _shapeRevision++;
   const size_t n = _cells.size();
   // which each was: what's kept of the old, moved to where they are now
   size_t before = 0;
   for (uint32_t w : was) if (w != NEW) before = std::max(before, (size_t)w + 1);
   before = std::max(before, _joints.size());
   std::vector<uint32_t> now(before, NEW);
   for (size_t i = 0; i < n; i++) if (was[i] != NEW) now[was[i]] = (uint32_t)i;
   // Worked out again: the new cells, and those kept that touched any cell gone (cut, merged, crumbled, taken, split).
   // Exact: every new cell lies within cells gone, so a kept cell that touched none of those touches only cells kept,
   // as they were, and what it had worked out stands. (Touched: a face against one of its own, as it was worked out.
   // Boxes overlapping were many times more, a cut-up wall's cells being long slabs, and each redone costs.)
   std::vector<char> kept(before, 0);
   for (uint32_t w : was) if (w != NEW && w < before) kept[w] = 1;
   for (size_t o = 0; o < before && o < _cellBounds.size(); o++) if (!kept[o]) _changed.push_back(_cellBounds[o]);
   std::vector<char> dirty(n);
   for (size_t i = 0; i < n; i++) {
      const uint32_t o = was[i];
      if (o == NEW || o >= _joints.size() || o >= _cellBounds.size() || o >= _touching.size()) {dirty[i] = 1; continue;}
      dirty[i] = std::any_of(_touching[o].begin(), _touching[o].end(), [&](uint32_t t){return t >= before || !kept[t];});
   }
   std::vector<std::vector<CellJoint>> joints(n);
   std::vector<std::vector<SurfaceTriangle>> surfaces(n);
   std::vector<std::vector<uint32_t>> touching(n);
   for (size_t i = 0; i < n; i++) {
      if (dirty[i]) continue;
      // (each list taken as it was, less those gone or worked out again)
      joints[i] = std::move(_joints[was[i]]);
      std::erase_if(joints[i], [&](CellJoint& k){
         k.cell = k.cell < now.size() ? now[k.cell] : NEW;
         return k.cell == NEW || dirty[k.cell];
      });
      touching[i] = std::move(_touching[was[i]]);
      std::erase_if(touching[i], [&](uint32_t& t){
         t = t < now.size() ? now[t] : NEW;
         return t == NEW || dirty[t];
      });
      surfaces[i] = std::move(_cellSurface[was[i]]);
   }
   for (size_t i = 0; i < n; i++) {
      if (!dirty[i]) continue;
      work(i, joints[i], surfaces[i], touching[i]);
      for (const CellJoint& k : joints[i]) {
         if (dirty[k.cell]) continue;
         joints[k.cell].push_back(k); //(as the other has it: from it, into this one)
         joints[k.cell].back().cell = (uint32_t)i;
         joints[k.cell].back().normal = k.normal * -1.f;
      }
   }
   // (both ways: each has it of the other)
   for (size_t i = 0; i < n; i++) {
      if (!dirty[i]) continue;
      for (size_t k = 0, many = touching[i].size(); k < many; k++) touching[touching[i][k]].push_back((uint32_t)i);
   }
   for (auto& list : touching) {
      std::sort(list.begin(), list.end());
      list.erase(std::unique(list.begin(), list.end()), list.end());
   }
   std::vector<std::vector<uint32_t>> neighbours(n);
   for (size_t i = 0; i < n; i++) {
      auto& list = joints[i];
      std::sort(list.begin(), list.end(), [](const CellJoint& a, const CellJoint& b){return a.cell < b.cell;});
      list.erase(std::unique(list.begin(), list.end(), [](const CellJoint& a, const CellJoint& b){return a.cell == b.cell;}), list.end());
      for (const CellJoint& k : list) neighbours[i].push_back(k.cell);
   }
   _joints = std::move(joints);
   _touching = std::move(touching);
   _neighbours = std::move(neighbours);
   _cellSurface = std::move(surfaces);
   _cellBounds.resize(n);
   for (size_t i = 0; i < n; i++) {
      _cellBounds[i] = _cells[i].bounds();
      if (dirty[i]) _changed.push_back(_cellBounds[i]);
   }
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
   if (rotation.r0 == V3(1, 0, 0) && rotation.r1 == V3(0, 1, 0) && rotation.r2 == V3(0, 0, 1)) {
      // only moved: what's worked out of it moves with it (areas, normals and moments as they were), not worked out again
      DestructibleSolid3D out = *this;
      for (auto& cell : out._cells) cell = cell.transformed(rotation, translation);
      for (Plane& p : out._madeFaces) p.offset += p.normal.dot(translation);
      for (Crack& k : out._cracks) {
         k.plane.offset += k.plane.normal.dot(translation);
         k.patch = {k.patch.lo + translation, k.patch.hi + translation};
      }
      for (auto& joints : out._joints) for (CellJoint& j : joints) {
         j.at += translation;
         if (!j.patch.empty()) j.patch = {j.patch.lo + translation, j.patch.hi + translation};
      }
      for (auto& surface : out._cellSurface) for (SurfaceTriangle& t : surface) {t.triangle.a += translation; t.triangle.b += translation; t.triangle.c += translation;}
      for (Aabb& b : out._cellBounds) b = {b.lo + translation, b.hi + translation};
      out._surface.clear();
      for (const auto& surface : out._cellSurface) out._surface.insert(out._surface.end(), surface.begin(), surface.end());
      return out;
   }
   std::vector<ConvexPolyhedron> cells;
   for (const auto& c : _cells) cells.push_back(c.transformed(rotation, translation));
   std::vector<Plane> made;
   for (const Plane& p : _madeFaces) {
      const V3 n = rotation * p.normal;
      made.push_back({n, p.offset + n.dot(translation)});
   }
   std::vector<Crack> cracks;
   for (const Crack& c : _cracks) {
      const V3 n = rotation * c.plane.normal;
      Aabb patch;
      for (int k = 0; k < 8; k++) patch.add(rotation * V3(k & 1 ? c.patch.hi.x : c.patch.lo.x, k & 2 ? c.patch.hi.y : c.patch.lo.y, k & 4 ? c.patch.hi.z : c.patch.lo.z) + translation);
      cracks.push_back({{n, c.plane.offset + n.dot(translation)}, patch});
   }
   return DestructibleSolid3D(std::move(cells), std::move(made), _limits, std::move(cracks));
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
   return std::any_of(_cells.begin(), _cells.end(), [&p](const ConvexPolyhedron& c){return c.bounds().contains(p) && c.contains(p);});
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> Physics3D::coarseParts(const std::vector<ConvexPolyhedron>& cells, size_t most, float slack) {
   std::vector<ConvexPolyhedron> parts;
   if (cells.empty()) return parts;
   most = std::max<size_t>(most, 1);
   // what the cells' own faces bound, kept where every corner of them lies behind it: for a group of cells together
   // making a convex shape (a slab cut up), that shape; for one that isn't, something bigger (which slack turns down)
   const auto around = [&cells](const std::vector<size_t>& group){
      std::vector<V3> corners, middles;
      Aabb box;
      for (size_t i : group) {
         V3 sum;
         size_t n = 0;
         for (const Polygon& f : cells[i].faces()) for (const V3& v : f) {corners.push_back(v); box.add(v); sum += v; n++;}
         if (n > 0) middles.push_back(sum / (float)n); //(within it: the mean of its corners)
      }
      constexpr float GAP = 1e-4f;
      std::vector<Plane> planes;
      size_t lastOut = 0, lastMiddle = 0; //(the corner, the middle, last found in front: likely in front of the next tried too)
      for (size_t i : group) {
         for (const Plane& p : cells[i].planes()) {
            if (p.distance(corners[lastOut]) > GAP || p.distance(middles[lastMiddle]) > GAP) continue;
            // (a face inside it has the middle of the cell against it in front: the middles first, fewer than corners)
            bool clear = true;
            for (size_t k = 0; k < middles.size() && clear; k++) {
               if (p.distance(middles[k]) > GAP) {clear = false; lastMiddle = k;}
            }
            if (!clear) continue;
            // (one already kept: an outer face of many cells, all on it)
            if (std::any_of(planes.begin(), planes.end(), [&p](const Plane& q){return samePlane(p, q);})) continue;
            bool behind = true;
            for (size_t k = 0; k < corners.size(); k++) {
               if (p.distance(corners[k]) > GAP) {behind = false; lastOut = k; break;}
            }
            if (behind) planes.push_back(p);
         }
      }
      return ConvexPolyhedron::fromPlanes(planes, box.grown(GAP * 4));
   };
   std::vector<std::vector<size_t>> open(1);
   for (size_t i = 0; i < cells.size(); i++) open[0].push_back(i);
   for (size_t next = 0; next < open.size(); next++) {
      std::vector<size_t> group = std::move(open[next]);
      if (group.size() == 1) {
         parts.push_back(cells[group[0]]);
         continue;
      }
      float volume = 0;
      Aabb box;
      for (size_t i : group) {volume += cells[i].volume(); box.add(cells[i].bounds());}
      ConvexPolyhedron hull = around(group);
      const size_t yetToCome = open.size() - next - 1;
      const bool full = parts.size() + yetToCome + 2 > most; //(split, there'd be too many)
      if (!hull.empty() && (hull.volume() <= slack * volume || full)) {
         parts.push_back(std::move(hull));
         continue;
      }
      if (full) { //(nothing bounds it: each cell its own, the budget or no)
         for (size_t i : group) parts.push_back(cells[i]);
         continue;
      }
      // in two across its longest side, by where the cells' middles are
      const V3 size = box.hi - box.lo;
      const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
      std::vector<std::pair<float, size_t>> along;
      for (size_t i : group) {
         const V3 m = cells[i].centroid();
         along.emplace_back(axis == 0 ? m.x : axis == 1 ? m.y : m.z, i);
      }
      std::sort(along.begin(), along.end());
      const size_t half = along.size() / 2;
      std::vector<size_t> a, b;
      for (size_t k = 0; k < along.size(); k++) (k < half ? a : b).push_back(along[k].second);
      open.push_back(std::move(a));
      open.push_back(std::move(b));
   }
   return parts;
}
