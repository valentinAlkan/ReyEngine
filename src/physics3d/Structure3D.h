#pragma once
// What holds up what, among destructible solids: so what's been cut loose falls.
#include <cstdint>
#include <utility>
#include <vector>
#include "Destructible3D.h"

namespace ReyEngine::Physics3D {
   /// how what holds up what is judged
   struct SupportSettings {
      float gap = 0.01f;     //faces this close count as lying against each other (things come to rest a little apart)
      float minCos = 0.97f;  //and as facing each other, within about 14 degrees
      float minUp = 0.5f;    //a face holds up what rests on it if it faces up at least this much (60 degrees from level)
      float minArea = DestructibleSolid3D::MIN_CONTACT_AREA;
   };

   /// One solid known to rest on another, or on the level (as a fallen piece found resting there, on rough ground
   /// where no faces lie flat against each other): its cells near (within reach of) what holds it up are held.
   struct RestingOn {
      static constexpr size_t LEVEL = SIZE_MAX;
      size_t upper;      //the solid resting
      size_t lower;      //the solid it rests on, or LEVEL (an anchor)
      Aabb where;        //where it rests (a box about the contacts)
   };

   /// A cell of one solid joined to a cell of another (glued solids, lying together there): each holds the other up.
   struct CellJoin {
      uint32_t solidA, cellA, solidB, cellB;
      bool operator==(const CellJoin&) const = default;
   };
   /// Where two glued solids (solidA and solidB, as heldUp numbers them) are joined: each pair of their cells lying
   /// together, any way (joinedArea at least settings.minArea). The same while neither changes: keep it till one does.
   [[nodiscard]] std::vector<CellJoin> joinsBetween(const DestructibleSolid3D& a, uint32_t solidA, const DestructibleSolid3D& b, uint32_t solidB,
                                                    const SupportSettings& settings = {});

   /// which of a solid's cells are fixed, lying against an anchor (or sunk into it) any way (joinedArea at least
   /// settings.minArea). The same while the solid doesn't change: keep it till it does.
   [[nodiscard]] std::vector<uint32_t> anchoredCells(const DestructibleSolid3D& solid, const std::vector<ConvexPolyhedron>& anchors, const SupportSettings& settings = {});

   /// Which cells of destructible solids are held up (for each solid, a flag for each of its cells): those joined, cell to
   /// cell, to something fixed (an anchor: the ground, an unbreakable wall, lying against it or sunk into it any way, as
   /// joinedArea has it), and those resting on something held up of another solid (a face of it, facing up, under one of
   /// theirs), and so on. Solids aren't joined to each other, unless glued: one beside another, or hanging under it,
   /// isn't held by it. Glued solids (such as blocks a level was built with, touching) are joined where joins say
   /// (joinsBetween each glued pair), as cells of one solid are. What isn't held up falls.
   /// Resting adds what's known to rest on what: an upper solid's cells in where are held if lower is (its cells there).
   [[nodiscard]] std::vector<std::vector<char>> heldUp(const std::vector<const DestructibleSolid3D*>& solids,
                                                       const std::vector<ConvexPolyhedron>& anchors, const SupportSettings& settings = {},
                                                       const std::vector<RestingOn>& resting = {},
                                                       const std::vector<CellJoin>& joins = {});
   /// the same, given each solid's anchored cells (anchoredCells, kept while it doesn't change)
   [[nodiscard]] std::vector<std::vector<char>> heldUpAnchored(const std::vector<const DestructibleSolid3D*>& solids,
                                                       const std::vector<std::vector<uint32_t>>& anchored, const SupportSettings& settings = {},
                                                       const std::vector<RestingOn>& resting = {},
                                                       const std::vector<CellJoin>& joins = {});
}
