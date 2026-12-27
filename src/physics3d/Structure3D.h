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

   /// A cell of one solid joined to a cell of another (glued solids, lying together there): each holds the other up;
   /// or, one way, only A's holds B's (a pipe on a wall: the pipe holds up nothing).
   struct CellJoin {
      uint32_t solidA, cellA, solidB, cellB;
      bool oneWay = false;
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

   /// how strong a material is (pascals): pulled apart (and bent), squeezed, sheared
   struct Strength {
      float tensile = 20e6f;
      float compressive = 40e6f;
      float shear = 10e6f;
   };
   /// a force on a solid, at a point (newtons: a kick, say)
   struct PointLoad {
      V3 at, force;
   };
   /// a joint carrying more than it can: cells a (passing the load) and b of the solid, and how much more (its stress over
   /// its strength, the worst way it's loaded)
   struct Overload {
      uint32_t a, b;
      float ratio;
      /// (a cell's own section, between where what hangs on it comes in and where it's held: a == b, and where)
      bool within = false;
      Plane section{};
   };
   /// how loaded a joint (or a cell's own section) was, over its strength (asked for: to be looked at)
   struct JointStress {
      uint32_t a, b;     //(a == b: a cell's own section)
      float ratio;
      V3 at, normal;     //the joint's middle, or the section's
      float area;
   };
   struct StressResult {
      std::vector<Overload> overloaded;
      float worst = 0; //the most any joint was loaded, over its strength
      /// (if asked for: every joint checked, each once, at the most it was loaded)
      std::vector<JointStress> each;
   };

   /// How loaded a joint is (its stress over its strength, the worst way: 1 is as much as it can take) by a force through
   /// it, acting through a point (as stress has it: squeezed, pulled and bent, sheared)
   [[nodiscard]] float jointLoad(const CellJoint& joint, const V3& force, const V3& through, const Strength& strength);

   /// What a solid's joints carry, and which carry more than they can. Its supported cells (anchored, glued to what holds
   /// them, resting on something) are held. The rest is cut by how far each cell is from a support (by the shortest way
   /// along the joints, centre to centre): each part of what's further than a cell (taken in turn, from the furthest
   /// in) is held up only by its joints to what's nearer, which carry its whole load (its weight, density times volume
   /// at each cell's centroid, and the point loads on it) together, as one section: squeezed or pulled over their area,
   /// sheared across it, and bent (the load's moment about the section's middle, over its second moment of area) more
   /// the further out each is. Each is checked where it's worst against strength. And a cell carries what hangs on it
   /// through itself (a part held by it alone, all its load; held by several, each its share by joint area, acting
   /// where it's joined): where the joints it's loaded by and where it's held (its joints to what's nearer or held, and,
   /// a supported cell, heldAt: where it's held, if known) lie apart, its own section between them (a strip, say, a
   /// strand of it left between cuts) is checked as a joint is (`within`: crack it there with crackThrough). Cells held
   /// by nothing carry nothing here (they fall).
   [[nodiscard]] StressResult stress(const DestructibleSolid3D& solid, const std::vector<char>& supported, float density,
                                     const Strength& strength, const std::vector<PointLoad>& loads = {},
                                     const V3& gravity = V3(0, -9.81f, 0), const std::vector<Aabb>& heldAt = {},
                                     bool everyJoint = false);
}
