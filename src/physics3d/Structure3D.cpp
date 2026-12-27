#include "Structure3D.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<CellJoin> ReyEngine::Physics3D::joinsBetween(const DestructibleSolid3D& a, uint32_t solidA, const DestructibleSolid3D& b, uint32_t solidB,
                                                         const SupportSettings& s) {
   std::vector<CellJoin> joins;
   if (a.empty() || b.empty()) return joins;
   const Aabb boundsA = a.bounds(), boundsB = b.bounds();
   if (!boundsA.grown(s.gap).overlaps(boundsB)) return joins;
   const Aabb near = boundsB.grown(s.gap);
   // (only b's cells near a: a little more than a gap, for rounding)
   std::vector<size_t> nearA;
   const Aabb about = boundsA.grown(s.gap * 2);
   for (size_t j = 0; j < b.getCells().size(); j++) if (b.getCells()[j].bounds().overlaps(about)) nearA.push_back(j);
   for (size_t i = 0; i < a.getCells().size(); i++) {
      const ConvexPolyhedron& ca = a.getCells()[i];
      if (!ca.bounds().overlaps(near)) continue;
      const Aabb reach = ca.bounds().grown(s.gap);
      for (size_t j : nearA) {
         const ConvexPolyhedron& cb = b.getCells()[j];
         if (reach.overlaps(cb.bounds()) && joinedArea(ca, cb, s.gap) >= s.minArea) joins.push_back({solidA, (uint32_t)i, solidB, (uint32_t)j});
      }
   }
   return joins;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<uint32_t> ReyEngine::Physics3D::anchoredCells(const DestructibleSolid3D& solid, const std::vector<ConvexPolyhedron>& anchors, const SupportSettings& s) {
   std::vector<uint32_t> out;
   if (solid.empty()) return out;
   std::vector<const ConvexPolyhedron*> near;
   const Aabb all = solid.bounds().grown(s.gap);
   for (const ConvexPolyhedron& a : anchors) if (a.bounds().overlaps(all)) near.push_back(&a);
   if (near.empty()) return out;
   for (size_t c = 0; c < solid.getCells().size(); c++) {
      const ConvexPolyhedron& cell = solid.getCells()[c];
      const bool anchored = std::any_of(near.begin(), near.end(), [&](const ConvexPolyhedron* a){
         return a->bounds().grown(s.gap).overlaps(cell.bounds()) && joinedArea(cell, *a, s.gap) >= s.minArea;
      });
      if (anchored) out.push_back((uint32_t)c);
   }
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<std::vector<char>> ReyEngine::Physics3D::heldUp(const std::vector<const DestructibleSolid3D*>& solids,
                                                            const std::vector<ConvexPolyhedron>& anchors, const SupportSettings& s,
                                                            const std::vector<RestingOn>& resting,
                                                            const std::vector<CellJoin>& joins) {
   std::vector<std::vector<uint32_t>> anchored;
   for (const DestructibleSolid3D* solid : solids) anchored.push_back(anchoredCells(*solid, anchors, s));
   return heldUpAnchored(solids, anchored, s, resting, joins);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<std::vector<char>> ReyEngine::Physics3D::heldUpAnchored(const std::vector<const DestructibleSolid3D*>& solids,
                                                            const std::vector<std::vector<uint32_t>>& anchored, const SupportSettings& s,
                                                            const std::vector<RestingOn>& resting,
                                                            const std::vector<CellJoin>& joins) {
   // every cell numbered in one run, a solid's after the one's before it
   std::vector<uint32_t> first(solids.size() + 1, 0);
   for (size_t i = 0; i < solids.size(); i++) first[i + 1] = first[i] + (uint32_t)solids[i]->getCells().size();
   const uint32_t count = first.back();
   std::vector<uint32_t> solidOf(count);
   for (size_t i = 0; i < solids.size(); i++) std::fill(solidOf.begin() + first[i], solidOf.begin() + first[i + 1], (uint32_t)i);
   const auto boundsOf = [&](uint32_t k){return solids[solidOf[k]]->getCells()[k - first[solidOf[k]]].bounds();};
   // which holds which, sorted by the one holding: glue (both ways, unless a join's one way), and, once they're wanted, what rests on what
   using Holds = std::vector<std::pair<uint32_t, uint32_t>>;
   Holds glued, rests;
   for (const CellJoin& j : joins) {
      if (j.solidA >= solids.size() || j.solidB >= solids.size()) continue;
      const uint32_t a = first[j.solidA] + j.cellA, b = first[j.solidB] + j.cellB;
      if (a >= first[j.solidA + 1] || b >= first[j.solidB + 1]) continue; //(out of date)
      glued.push_back({a, b});
      if (!j.oneWay) glued.push_back({b, a});
   }
   std::sort(glued.begin(), glued.end());
   std::vector<char> up(count, 0), under(solids.size(), 0); //(under: something's known to rest on it)
   for (const RestingOn& r : resting) if (r.lower < solids.size()) under[r.lower] = 1;
   std::vector<uint32_t> stack;
   const auto hold = [&](uint32_t k){
      if (up[k]) return;
      up[k] = 1;
      stack.push_back(k);
   };
   // what's known to rest where it is: on the level, held now; on another solid, held when that is, where it rests
   const auto holdWhere = [&](const RestingOn& r){
      if (r.upper >= solids.size()) return;
      for (uint32_t k = first[r.upper]; k < first[r.upper + 1]; k++) if (!up[k] && boundsOf(k).overlaps(r.where)) hold(k);
   };
   const auto holdAll = [&](const Holds& holds, uint32_t k){
      for (auto it = std::lower_bound(holds.begin(), holds.end(), std::pair{k, 0u}); it != holds.end() && it->first == k; ++it) hold(it->second);
   };
   const auto spread = [&]{
      while (!stack.empty()) {
         const uint32_t k = stack.back(), i = solidOf[k];
         stack.pop_back();
         for (uint32_t n : solids[i]->getNeighbours()[k - first[i]]) hold(first[i] + n);
         holdAll(glued, k);
         holdAll(rests, k);
         if (!under[i]) continue;
         const Aabb cell = boundsOf(k);
         for (const RestingOn& r : resting) if (r.lower == i && cell.overlaps(r.where)) holdWhere(r);
      }
   };
   for (size_t i = 0; i < solids.size() && i < anchored.size(); i++) {
      for (uint32_t c : anchored[i]) if (first[i] + c < first[i + 1]) hold(first[i] + c); //(not if out of date)
   }
   for (const RestingOn& r : resting) if (r.lower == RestingOn::LEVEL) holdWhere(r);
   spread();
   // What rests on what is looked for only about the cells nothing else holds: nearly always few, or none, and it's by
   // far the most work (every cell against those near it). Between two held already, it would change nothing.
   Aabb loose;
   for (uint32_t k = 0; k < count; k++) if (!up[k]) loose.add(boundsOf(k));
   if (!loose.empty()) {
      struct Ref {uint32_t cell; Aabb box;};
      std::vector<Ref> near;
      const Aabb about = loose.grown(s.gap * 2);
      for (uint32_t k = 0; k < count; k++) if (const Aabb box = boundsOf(k); box.overlaps(about)) near.push_back({k, box});
      std::sort(near.begin(), near.end(), [](const Ref& a, const Ref& b){return a.box.lo.x != b.box.lo.x ? a.box.lo.x < b.box.lo.x : a.cell < b.cell;});
      for (size_t x = 0; x < near.size(); x++) {
         const Aabb reach = near[x].box.grown(s.gap);
         for (size_t y = x + 1; y < near.size() && near[y].box.lo.x <= near[x].box.hi.x + s.gap; y++) {
            const uint32_t p = near[x].cell, q = near[y].cell;
            if ((up[p] && up[q]) || solidOf[p] == solidOf[q] || !reach.overlaps(near[y].box)) continue;
            const ConvexPolyhedron& a = solids[solidOf[p]]->getCells()[p - first[solidOf[p]]];
            const ConvexPolyhedron& b = solids[solidOf[q]]->getCells()[q - first[solidOf[q]]];
            if (!up[q] && touchingArea(a, b, s.gap, s.minCos, s.minUp) >= s.minArea) rests.push_back({p, q});
            if (!up[p] && touchingArea(b, a, s.gap, s.minCos, s.minUp) >= s.minArea) rests.push_back({q, p});
         }
      }
      std::sort(rests.begin(), rests.end());
      for (const auto& [below, above] : rests) if (up[below]) hold(above);
      spread();
   }
   std::vector<std::vector<char>> held(solids.size());
   for (size_t i = 0; i < solids.size(); i++) held[i].assign(up.begin() + first[i], up.begin() + first[i + 1]);
   return held;
}

/////////////////////////////////////////////////////////////////////////////////////////
float ReyEngine::Physics3D::jointLoad(const CellJoint& k, const V3& force, const V3& through, const Strength& strength) {
   const float along = force.dot(k.normal);   //into the other: squeezing; out of it: pulling
   const float squeeze = std::max(0.f, along), pull = std::max(0.f, -along);
   const float across = (force - k.normal * along).magnitude();
   const V3 moment = (through - k.at).cross(force);
   const V3 bent = moment - k.normal * moment.dot(k.normal); //(not twisting it)
   const float bending = bent.magnitude(), a = k.area;
   // its section modulus about the axis it's bent about: I / c, c (the furthest fibre) taken as a rectangle's,
   // sqrt(3 I / A), so sqrt(I A / 3)
   float stressed = 0;
   if (bending > 0) {
      const float second = std::max(k.secondMoment(bent / bending), a * a * 1e-4f);
      stressed = bending / std::sqrt(second * a / 3);
   }
   const float tension = (pull - squeeze) / a + stressed;
   return std::max({tension / strength.tensile, squeeze / a / strength.compressive, across / a / strength.shear});
}

/////////////////////////////////////////////////////////////////////////////////////////
StressResult ReyEngine::Physics3D::stress(const DestructibleSolid3D& solid, const std::vector<char>& supported, float density,
                                          const Strength& strength, const std::vector<PointLoad>& loads, const V3& gravity,
                                          const std::vector<Aabb>& heldAt, bool everyJoint) {
   StressResult out;
   const auto& cells = solid.getCells();
   const auto& joints = solid.getJoints();
   const size_t n = cells.size();
   if (n < 2 || joints.size() != n) return out;
   std::vector<V3> middle(n);
   for (size_t i = 0; i < n; i++) middle[i] = cells[i].centroid();
   // how far each is from a support, along the joints
   constexpr float FAR = std::numeric_limits<float>::infinity();
   std::vector<float> distance(n, FAR);
   using Open = std::pair<float, uint32_t>;
   std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
   for (size_t i = 0; i < n; i++) {
      if (i < supported.size() && supported[i]) {
         distance[i] = 0;
         open.push({0.f, (uint32_t)i});
      }
   }
   while (!open.empty()) {
      const auto [d, i] = open.top();
      open.pop();
      if (d > distance[i]) continue;
      for (const CellJoint& k : joints[i]) {
         const float further = d + (middle[k.cell] - middle[i]).magnitude();
         if (further < distance[k.cell]) {
            distance[k.cell] = further;
            open.push({further, k.cell});
         }
      }
   }
   // each cell's load: its force, and its moment about the origin
   std::vector<V3> force(n), moment(n);
   for (size_t i = 0; i < n; i++) {
      const V3 w = gravity * (density * cells[i].volume());
      force[i] = w;
      moment[i] = middle[i].cross(w);
   }
   for (const PointLoad& l : loads) {
      size_t on = n;
      for (size_t i = 0; i < n && on == n; i++) if (cells[i].contains(l.at, -0.005f)) on = i;
      if (on == n) {
         float nearest = FAR;
         for (size_t i = 0; i < n; i++) {
            const float d = (middle[i] - l.at).magnitude();
            if (d < nearest) {nearest = d; on = i;}
         }
      }
      force[on] += l.force;
      moment[on] += l.at.cross(l.force);
   }
   // Cut by how far from a support: the cells further than each cell's distance, taken in turn from the furthest in,
   // in parts joined together (a union-find). Each part is held up only by its joints to the cells nearer (the cut),
   // which carry its whole load, as one section (exact for a rigid part: a panel by the strand it hangs from, a wall by
   // the column under it, an overhang across its whole depth).
   std::vector<uint32_t> order;
   for (size_t i = 0; i < n; i++) if (distance[i] < FAR) order.push_back((uint32_t)i);
   std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b){return distance[a] != distance[b] ? distance[a] > distance[b] : a < b;});
   struct Part {
      V3 force, moment;
      bool held = false;          //it has a support in it (what's held directly takes its load: nothing to check)
      std::vector<std::pair<uint32_t, uint32_t>> cut; //its joints out (cell, joint), some gone inside it since
   };
   std::vector<uint32_t> parent(n);
   std::vector<Part> parts(n);
   std::vector<char> added(n, 0);
   const auto root = [&](uint32_t i){
      while (parent[i] != i) i = parent[i] = parent[parent[i]];
      return i;
   };
   // A section (joints, each of a cell, facing out of what they hold up) carrying a load (force, and moment about the
   // origin): squeezed (along its normal) and sheared across it, evenly; bent about its middle. within: a cell's own
   // section (its plane), not joints.
   const auto checkSection = [&](const std::vector<const CellJoint*>& section, const std::vector<uint32_t>& owner, const V3& f, const V3& moment, int within, const Plane& plane = {}){
      // its area, middle, normal (out of what it holds, by area), second moments about its middle (each joint's own,
      // and its area at its distance)
      float area = 0;
      V3 centre, normal, diagonal, off;
      for (const CellJoint* k : section) {
         area += k->area;
         centre += k->at * k->area;
         normal += k->normal * k->area;
      }
      if (!(area > 0)) return;
      centre = centre / area;
      normal = normal.normalize().value_or(section.front()->normal);
      for (const CellJoint* k : section) {
         const V3 d = k->at - centre;
         diagonal += k->secondDiagonal + V3(d.x * d.x, d.y * d.y, d.z * d.z) * k->area;
         off += k->secondOff + V3(d.x * d.y, d.x * d.z, d.y * d.z) * k->area;
      }
      const CellJoint whole{0, area, centre, normal, {}, diagonal, off};
      const float along = f.dot(normal);
      const float across = (f - normal * along).magnitude() / area;
      const V3 about = moment - centre.cross(f);
      const V3 bent = about - normal * about.dot(normal); //(not twisting it)
      const float bending = bent.magnitude();
      V3 side; //(across the bending axis: squeezed that way, pulled the other)
      float second = 1;
      if (bending > 0) {
         side = normal.cross(bent / bending);
         second = std::max(whole.secondMoment(bent / bending), area * area * 1e-6f);
      }
      for (size_t s = 0; s < section.size(); s++) {
         const CellJoint* k = section[s];
         // each joint's stress along the normal (squeezing: +) at its middle, and as far either way as it reaches
         float reach = 0;
         if (bending > 0) reach = std::sqrt(3 * std::max(0.f, k->secondMoment(bent / bending)) / k->area);
         const float mid = along / area + (bending > 0 ? bending / second * (k->at - centre).dot(side) : 0);
         const float spread = bending / second * reach;
         const float squeeze = std::max(0.f, mid + spread), pull = std::max(0.f, -(mid - spread));
         const float ratio = std::max({pull / strength.tensile, squeeze / strength.compressive, across / strength.shear});
         out.worst = std::max(out.worst, ratio);
         if (everyJoint) {
            if (within >= 0) out.each.push_back({(uint32_t)within, (uint32_t)within, ratio, centre, plane.normal, area});
            else out.each.push_back({owner[s], k->cell, ratio, k->at, k->normal, k->area});
         }
         if (ratio <= 1) continue;
         if (within >= 0) out.overloaded.push_back({(uint32_t)within, (uint32_t)within, ratio, true, plane});
         else out.overloaded.push_back({owner[s], k->cell, ratio});
      }
   };
   // A cell carrying what hangs on it (force, moment): where the joints it's loaded by (to cells taken) and those it's
   // held by (to cells not yet taken: nearer) lie apart, from one to the other, its own section half way between them
   // What hangs on each cell, to carry through itself: a part, when a cell nearer first takes it, is shared out among the
   // cells it's held by (its cut): held by one alone, all of it (its moment too: a panel on the strand it hangs from);
   // by several, each its share by joint area, acting where it's joined to that one (its moment taken as forces at
   // each). With where it comes in: the joints' middles and patches.
   struct Hung {V3 force, moment, at; float area = 0; Aabb patch;};
   std::vector<Hung> hung(n);
   std::vector<char> shared(n, 0); //(a part's been shared out: by its root, when it was)
   const auto shareOut = [&](uint32_t b){
      const Part& part = parts[b];
      float all = 0;
      for (const auto& [cell, j] : part.cut) all += joints[cell][j].area;
      if (!(all > 0)) return;
      // the cells it's held by, and its joints to each
      std::vector<uint32_t> by;
      for (const auto& [cell, j] : part.cut) {
         const uint32_t to = joints[cell][j].cell;
         if (std::find(by.begin(), by.end(), to) == by.end()) by.push_back(to);
      }
      for (uint32_t h : by) {
         float area = 0;
         V3 at;
         Aabb patch;
         for (const auto& [cell, j] : part.cut) {
            const CellJoint& k = joints[cell][j];
            if (k.cell != h) continue;
            area += k.area;
            at += k.at * k.area;
            patch.add(k.patch);
         }
         if (!(area > 0)) continue;
         at = at / area;
         Hung& to = hung[h];
         if (by.size() == 1) {
            to.force += part.force;
            to.moment += part.moment;
         } else {
            const V3 f = part.force * (area / all);
            to.force += f;
            to.moment += at.cross(f);
         }
         to.at += at * area;
         to.area += area;
         to.patch.add(patch);
      }
   };
   // A cell carrying what hangs on it: from where that comes in to where it's held (its joints to cells not yet taken:
   // nearer; to parts already held; and, held itself, where it's held), where those lie apart, its own section half way
   const auto checkWithin = [&](uint32_t i){
      const Hung& h = hung[i];
      if (!(h.area > 0) || !(h.force.magnitude() > 0)) return;
      V3 holding;
      float holdingArea = 0;
      std::vector<Aabb> holds;
      for (const CellJoint& k : joints[i]) {
         if (added[k.cell] && !parts[root(k.cell)].held) continue; //(what hangs on it)
         holding += k.at * k.area;
         holdingArea += k.area;
         holds.push_back(k.patch);
      }
      if (i < supported.size() && supported[i] && i < heldAt.size() && !heldAt[i].empty()) {
         const V3 size = heldAt[i].size();
         const float area = std::max({size.x * size.y, size.x * size.z, size.y * size.z, 1e-6f});
         holding += heldAt[i].center() * area;
         holdingArea += area;
         holds.push_back(heldAt[i]);
      }
      if (!(holdingArea > 0)) return;
      const auto way = (holding / holdingArea - h.at / h.area).normalize();
      if (!way) return;
      const V3 d = *way;
      // how far along it each reaches (its patch's corners)
      const auto reach = [&](const Aabb& box, bool far){
         float r = far ? -FAR : FAR;
         for (int c = 0; c < 8; c++) {
            const V3 p((c & 1) ? box.hi.x : box.lo.x, (c & 2) ? box.hi.y : box.lo.y, (c & 4) ? box.hi.z : box.lo.z);
            r = far ? std::max(r, p.dot(d)) : std::min(r, p.dot(d));
         }
         return r;
      };
      const float inFar = reach(h.patch, true);
      float holdingNear = FAR;
      for (const Aabb& box : holds) holdingNear = std::min(holdingNear, reach(box, false));
      if (!(holdingNear - inFar > 0.002f)) return; //(overlapping: it's carried across, not through)
      const Plane plane{d, (inFar + holdingNear) * 0.5f};
      const auto [under, over] = cells[i].split(plane);
      if (under.empty() || over.empty()) return;
      for (const Polygon& face : under.faces()) {
         bool on = true;
         for (const V3& v : face) on = on && std::abs(plane.distance(v)) < 1e-4f;
         if (!on) continue;
         const CellJoint through = jointOf(face, d, i);
         if (!(through.area > 0)) return;
         checkSection({&through}, {i}, h.force, h.moment, (int)i, plane);
         return;
      }
   };
   std::vector<const CellJoint*> section;
   std::vector<uint32_t> owner;
   for (uint32_t i : order) {
      added[i] = 1;
      parent[i] = i;
      Part& own = parts[i];
      own.force = force[i];
      own.moment = moment[i];
      own.held = i < supported.size() && supported[i];
      for (uint32_t j = 0; j < joints[i].size(); j++) {
         const uint32_t other = joints[i][j].cell;
         if (!added[other]) own.cut.push_back({i, j});
      }
      // the parts already taken it joins (none held) shared out among what holds them, if not yet; then what hangs on it
      // checked through it
      for (const CellJoint& k : joints[i]) {
         if (!added[k.cell] || k.cell == i) continue;
         const uint32_t b = root(k.cell);
         if (shared[b] || parts[b].held) continue;
         std::erase_if(parts[b].cut, [&](const std::pair<uint32_t, uint32_t>& e){return added[joints[e.first][e.second].cell] && joints[e.first][e.second].cell != i;});
         shareOut(b);
         shared[b] = 1;
      }
      checkWithin(i);
      uint32_t r = i;
      for (const CellJoint& k : joints[i]) {
         if (!added[k.cell]) continue;
         uint32_t a = r, b = root(k.cell);
         if (a == b) continue;
         if (parts[a].cut.size() < parts[b].cut.size()) std::swap(a, b);
         Part& into = parts[a];
         Part& from = parts[b];
         into.force += from.force;
         into.moment += from.moment;
         into.held |= from.held;
         into.cut.insert(into.cut.end(), from.cut.begin(), from.cut.end());
         from.cut = {};
         parent[b] = a;
         r = a;
      }
      Part& part = parts[r];
      // what's still cut (to cells not yet taken: nearer)
      std::erase_if(part.cut, [&](const std::pair<uint32_t, uint32_t>& e){return added[joints[e.first][e.second].cell];});
      if (part.held || part.cut.empty()) continue;
      section.clear();
      owner.clear();
      for (const auto& [cell, j] : part.cut) {
         section.push_back(&joints[cell][j]);
         owner.push_back(cell);
      }
      checkSection(section, owner, part.force, part.moment, -1);
   }
   // (a joint can be over in more than one cut: once each)
   std::sort(out.overloaded.begin(), out.overloaded.end(), [](const Overload& a, const Overload& b){
      return a.a != b.a ? a.a < b.a : a.b != b.b ? a.b < b.b : a.within != b.within ? a.within : a.ratio > b.ratio;
   });
   out.overloaded.erase(std::unique(out.overloaded.begin(), out.overloaded.end(), [](const Overload& a, const Overload& b){
      return a.a == b.a && a.b == b.b && a.within == b.within;
   }), out.overloaded.end());
   if (everyJoint) {
      // each once (a joint can be in more than one cut, and seen from either side), at its most
      for (JointStress& j : out.each) if (j.b < j.a) std::swap(j.a, j.b);
      std::sort(out.each.begin(), out.each.end(), [](const JointStress& a, const JointStress& b){
         return a.a != b.a ? a.a < b.a : a.b != b.b ? a.b < b.b : a.ratio > b.ratio;
      });
      out.each.erase(std::unique(out.each.begin(), out.each.end(), [](const JointStress& a, const JointStress& b){
         return a.a == b.a && a.b == b.b;
      }), out.each.end());
   }
   return out;
}
