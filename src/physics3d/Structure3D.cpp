#include "Structure3D.h"
#include <algorithm>

using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<CellJoin> ReyEngine::Physics3D::joinsBetween(const DestructibleSolid3D& a, uint32_t solidA, const DestructibleSolid3D& b, uint32_t solidB,
                                                         const SupportSettings& s) {
   std::vector<CellJoin> joins;
   if (a.empty() || b.empty() || !a.bounds().grown(s.gap).overlaps(b.bounds())) return joins;
   const Aabb near = b.bounds().grown(s.gap);
   for (size_t i = 0; i < a.getCells().size(); i++) {
      const ConvexPolyhedron& ca = a.getCells()[i];
      if (!ca.bounds().overlaps(near)) continue;
      for (size_t j = 0; j < b.getCells().size(); j++) {
         const ConvexPolyhedron& cb = b.getCells()[j];
         if (ca.bounds().grown(s.gap).overlaps(cb.bounds()) && joinedArea(ca, cb, s.gap) >= s.minArea) joins.push_back({solidA, (uint32_t)i, solidB, (uint32_t)j});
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
   std::vector<std::vector<char>> held(solids.size());
   struct Ref {uint32_t solid, cell; float lo, hi;};
   std::vector<Ref> all;
   for (size_t i = 0; i < solids.size(); i++) {
      held[i].assign(solids[i]->getCells().size(), 0);
      for (size_t c = 0; c < solids[i]->getCells().size(); c++) {
         const Aabb b = solids[i]->getCells()[c].bounds();
         all.push_back({(uint32_t)i, (uint32_t)c, b.lo.x, b.hi.x});
      }
   }
   auto cellOf = [&](const Ref& r) -> const ConvexPolyhedron& {return solids[r.solid]->getCells()[r.cell];};
   // what rests on what, between solids: each cell's list of those resting on it
   std::sort(all.begin(), all.end(), [](const Ref& a, const Ref& b){
      return a.lo != b.lo ? a.lo < b.lo : a.solid != b.solid ? a.solid < b.solid : a.cell < b.cell;
   });
   std::vector<std::vector<std::vector<Ref>>> above(solids.size()), joined(solids.size()); //(joined: glued, both ways)
   for (size_t i = 0; i < solids.size(); i++) {above[i].resize(solids[i]->getCells().size()); joined[i].resize(solids[i]->getCells().size());}
   for (const CellJoin& j : joins) {
      if (j.solidA >= solids.size() || j.solidB >= solids.size() || j.cellA >= held[j.solidA].size() || j.cellB >= held[j.solidB].size()) continue; //(out of date)
      joined[j.solidA][j.cellA].push_back({j.solidB, j.cellB, 0, 0});
      joined[j.solidB][j.cellB].push_back({j.solidA, j.cellA, 0, 0});
   }
   for (size_t x = 0; x < all.size(); x++) {
      for (size_t y = x + 1; y < all.size() && all[y].lo <= all[x].hi + s.gap; y++) {
         if (all[x].solid == all[y].solid) continue;
         const ConvexPolyhedron& a = cellOf(all[x]);
         const ConvexPolyhedron& b = cellOf(all[y]);
         if (!a.bounds().grown(s.gap).overlaps(b.bounds())) continue;
         if (touchingArea(a, b, s.gap, s.minCos, s.minUp) >= s.minArea) above[all[x].solid][all[x].cell].push_back(all[y]);
         if (touchingArea(b, a, s.gap, s.minCos, s.minUp) >= s.minArea) above[all[y].solid][all[y].cell].push_back(all[x]);
      }
   }
   // from what's anchored, through glue and what rests on what
   std::vector<std::pair<uint32_t, uint32_t>> stack;
   for (size_t i = 0; i < solids.size() && i < anchored.size(); i++) {
      for (uint32_t c : anchored[i]) {
         if (c >= held[i].size() || held[i][c]) continue; //(out of date)
         held[i][c] = 1;
         stack.push_back({(uint32_t)i, c});
      }
   }
   // what's known to rest where it is: on the level, held now; on another solid, held when that is, where it rests
   auto holdWhere = [&](const RestingOn& r){
      if (r.upper >= solids.size()) return;
      for (size_t c = 0; c < solids[r.upper]->getCells().size(); c++) {
         if (held[r.upper][c] || !solids[r.upper]->getCells()[c].bounds().overlaps(r.where)) continue;
         held[r.upper][c] = 1;
         stack.push_back({(uint32_t)r.upper, (uint32_t)c});
      }
   };
   for (const RestingOn& r : resting) if (r.lower == RestingOn::LEVEL) holdWhere(r);
   while (!stack.empty()) {
      const auto [i, c] = stack.back();
      stack.pop_back();
      for (uint32_t n : solids[i]->getNeighbours()[c]) if (!held[i][n]) {held[i][n] = 1; stack.push_back({i, n});}
      for (const Ref& r : above[i][c]) if (!held[r.solid][r.cell]) {held[r.solid][r.cell] = 1; stack.push_back({r.solid, r.cell});}
      for (const Ref& r : joined[i][c]) if (!held[r.solid][r.cell]) {held[r.solid][r.cell] = 1; stack.push_back({r.solid, r.cell});}
      const Aabb cell = solids[i]->getCells()[c].bounds();
      for (const RestingOn& r : resting) if (r.lower == i && cell.overlaps(r.where)) holdWhere(r);
   }
   return held;
}
