#pragma once
// What holds up what, among destructible solids: so what's been cut loose falls.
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

   /// Which cells of destructible solids are held up (for each solid, a flag for each of its cells): those glued, cell to
   /// cell, to something fixed (an anchor: the ground, an unbreakable wall, touching it any way), and those resting on
   /// something held up of another solid (a face of it, facing up, under one of theirs), and so on. Solids aren't glued
   /// to each other: one beside another, or hanging under it, isn't held by it. What isn't held up falls.
   [[nodiscard]] std::vector<std::vector<char>> heldUp(const std::vector<const DestructibleSolid3D*>& solids,
                                                       const std::vector<ConvexPolyhedron>& anchors, const SupportSettings& settings = {});
}
