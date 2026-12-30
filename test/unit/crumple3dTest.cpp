// A lattice that crumples: struck, it takes the crash's energy giving way, deeper the faster, only where it's weak; a
// pole crushes it only in line with it; the rigid motion it picks up is taken out; a gentle knock leaves nothing; the
// grid moves points as its nodes are moved; and it plays out the same every time.
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include "Crumple3D.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "the physics must not include raylib"
#endif

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float MASS = 1000;

   /// a bar 1 m square and 4 m long along z (its front at z -2), a lattice a quarter metre apart; beams stronger
   /// behind z = from by strong times
   struct Bar {
      CrumpleGrid grid;
      std::optional<Crumple3D> lattice;
      explicit Bar(float yield = 4000, float from = 99, float strong = 1){
         grid = CrumpleGrid::over({Aabb({-0.5f, 0, -2}, {0.5f, 1, 2})}, 0.25f);
         CrumpleDef def;
         def.nodes = grid.places;
         def.masses.assign(def.nodes.size(), MASS / (float)def.nodes.size());
         for (const auto& [a, b] : grid.joins) {
            const bool behind = def.nodes[a].z > from && def.nodes[b].z > from;
            def.beams.push_back({a, b, 1e7f, yield * (behind ? strong : 1)});
         }
         lattice.emplace(def);
      }
      /// stops for a wall across its front, or (pole) only for nodes within half of that of x = 0
      [[nodiscard]] std::vector<float> wall(float pole = 0) const {
         const V3 toward(0, 0, -1);
         float front = -FLT_MAX;
         for (const V3& p : lattice->nodes()) front = std::max(front, p.dot(toward));
         std::vector<float> stops;
         for (const V3& p : lattice->nodes()) stops.push_back(pole > 0 && std::fabs(p.x) > pole / 2 ? FLT_MAX : front);
         return stops;
      }
      /// how far its front's come back (its frontmost node, as bent, from where it was made)
      [[nodiscard]] float crushed() const {
         float was = FLT_MAX, now = FLT_MAX;
         for (size_t i = 0; i < lattice->nodes().size(); i++) {
            was = std::min(was, lattice->made()[i].z);
            now = std::min(now, lattice->nodes()[i].z);
         }
         return now - was;
      }
      /// how far back nodes at about x (within a grid step) and the front have come
      [[nodiscard]] float crushedAt(float x) const {
         float most = 0;
         float front = FLT_MAX;
         for (const V3& p : lattice->made()) front = std::min(front, p.z);
         for (size_t i = 0; i < lattice->nodes().size(); i++) {
            const V3& m = lattice->made()[i];
            if (std::fabs(m.x - x) < 0.13f && m.z < front + 0.01f) most = std::max(most, lattice->nodes()[i].z - m.z);
         }
         return most;
      }
   };
}

int main(){
   {  // struck head on: it takes nearly all the crash's energy giving way, and stops crushing
      Bar bar;
      const auto started = std::chrono::steady_clock::now();
      bar.lattice->strike({0, 0, 1}, 10, bar.wall());
      bar.lattice->finish();
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
      const float energy = 0.5f * MASS * 10 * 10;
      std::printf("10 m/s: crushed %.3f m, absorbed %.0f J of %.0f, %zu nodes, %zu beams, %.1f ms\n", bar.crushed(), bar.lattice->absorbed(), energy, bar.lattice->nodes().size(), bar.lattice->def().beams.size(), ms);
      CHECK(!bar.lattice->crushing());
      CHECK(bar.lattice->absorbed() > energy * 0.8f && bar.lattice->absorbed() <= energy * 1.0001f);
      CHECK(bar.crushed() > 0.1f && bar.crushed() < 2);
   }
   {  // deeper the faster: about as the energy (the speed squared), as what it carries giving way hardly changes
      Bar slow, fast;
      slow.lattice->strike({0, 0, 1}, 6, slow.wall());
      slow.lattice->finish();
      fast.lattice->strike({0, 0, 1}, 12, fast.wall());
      fast.lattice->finish();
      const float ratio = fast.crushed() / slow.crushed();
      std::printf("6 m/s %.3f m, 12 m/s %.3f m: %.2f times\n", slow.crushed(), fast.crushed(), ratio);
      CHECK(ratio > 2.5f && ratio < 5.5f);
   }
   {  // a gentle knock leaves next to nothing (it carries it without giving way)
      Bar bar;
      bar.lattice->strike({0, 0, 1}, 0.3f, bar.wall());
      bar.lattice->finish();
      std::printf("0.3 m/s: deepest %.4f m, absorbed %.1f J\n", bar.lattice->deepest(), bar.lattice->absorbed());
      CHECK(bar.lattice->deepest() < 0.01f);
   }
   {  // only where it's weak: strong behind z = -1, the crush stays in front of that
      Bar bar(4000, -1, 20);
      bar.lattice->strike({0, 0, 1}, 10, bar.wall());
      bar.lattice->finish();
      float behind = 0;
      for (size_t i = 0; i < bar.lattice->nodes().size(); i++) {
         const V3& m = bar.lattice->made()[i];
         if (m.z > -0.5f) behind = std::max(behind, (bar.lattice->nodes()[i] - m).magnitude());
      }
      std::printf("strong behind: crushed %.3f m, behind moved %.4f m\n", bar.crushed(), behind);
      CHECK(bar.crushed() > 0.2f);
      CHECK(behind < 0.02f);
   }
   {  // a pole crushes it in line with it, much less beside it
      Bar bar;
      bar.lattice->strike({0, 0, 1}, 10, bar.wall(0.3f));
      bar.lattice->finish();
      const float middle = bar.crushedAt(0), side = bar.crushedAt(0.5f);
      std::printf("pole: middle %.3f m, side %.3f m\n", middle, side);
      CHECK(middle > 0.2f);
      CHECK(side < middle * 0.6f);
   }
   {  // off its middle (struck at a corner) it turns, and that's taken out: its back's where it was made
      Bar bar;
      const V3 toward(0, 0, -1);
      float front = -FLT_MAX;
      for (const V3& p : bar.lattice->nodes()) front = std::max(front, p.dot(toward));
      std::vector<float> stops;
      for (const V3& p : bar.lattice->nodes()) stops.push_back(p.x > 0.2f ? front : FLT_MAX);
      bar.lattice->strike({0, 0, 1}, 8, stops);
      bar.lattice->finish();
      float back = 0;
      for (size_t i = 0; i < bar.lattice->nodes().size(); i++) {
         const V3& m = bar.lattice->made()[i];
         if (m.z > 1.5f) back = std::max(back, (bar.lattice->nodes()[i] - m).magnitude());
      }
      std::printf("corner: struck side %.3f m, other side %.3f m, back moved %.4f m\n", bar.crushedAt(0.5f), bar.crushedAt(-0.5f), back);
      CHECK(bar.crushedAt(0.5f) > 0.1f);
      CHECK(std::fabs(bar.crushedAt(-0.5f)) < 0.03f);
      CHECK(back < 0.02f);
   }
   {  // struck again and again, hard, by a pole: what's torn off is left where it was (it flew on for good, and each
      // crash with it, to its longest: a truck pinned by a tank, replay-20261229-230818), and each crash still ends
      Bar bar(1500);
      int longest = 0;
      for (int k = 0; k < 12; k++) {
         bar.lattice->strike({0, 0, 1}, 40, bar.wall(0.3f));
         int steps = 0;
         while (bar.lattice->step(1.f / 120)) steps++;
         longest = std::max(longest, steps);
      }
      float farthest = 0;
      for (size_t i = 0; i < bar.lattice->nodes().size(); i++) farthest = std::max(farthest, (bar.lattice->nodes()[i] - bar.lattice->made()[i]).magnitude());
      std::printf("12 hard pole strikes: %zu beams torn, %zu nodes loose, farthest %.2f m, longest crash %d steps\n", bar.lattice->tornBeams(), bar.lattice->looseNodes(), farthest, longest);
      CHECK(bar.lattice->looseNodes() > 0);
      CHECK(farthest < 4);
      CHECK(longest < (int)(bar.lattice->def().longest * 120) - 1);
   }
   {  // stepped a little at a time, it ends as stepped in one go; and it plays out the same every time
      Bar a, b;
      a.lattice->strike({0, 0, 1}, 9, a.wall());
      int steps = 0;
      while (a.lattice->step(1.f / 120)) steps++;
      b.lattice->strike({0, 0, 1}, 9, b.wall());
      b.lattice->finish();
      std::printf("stepped over %d steps\n", steps);
      CHECK(steps > 2);
      bool same = a.lattice->revision() > 0;
      for (size_t i = 0; i < a.lattice->nodes().size(); i++) {
         const V3 p = a.lattice->nodes()[i], q = b.lattice->nodes()[i];
         same = same && p.x == q.x && p.y == q.y && p.z == q.z;
      }
      CHECK(same);
      CHECK(a.lattice->absorbed() == b.lattice->absorbed());
   }
   {  // the grid: a node's place moves as it does, a point between as those about it, a point off it as the nearest
      Bar bar;
      const auto& g = bar.grid;
      std::vector<V3> bent = g.places;
      CHECK(g.places.size() > 0);
      for (size_t i = 0; i < bent.size(); i++) bent[i] = bent[i] + V3(0, 0, 0.1f);
      const V3 p(0.1f, 0.4f, -1.3f);
      CHECK(near(g.moved(bent, p).z, p.z + 0.1f, 1e-4f));
      CHECK(near(g.moved(bent, V3(3, 0.4f, 0)).z, 0.1f, 1e-4f));
      bent = g.places;
      bent[7] = bent[7] + V3(0, 0.2f, 0);
      CHECK(near(g.moved(bent, g.places[7]).y, g.places[7].y + 0.2f, 1e-4f));
      CHECK(near(g.moved(g.places, p).x, p.x, 1e-5f));
   }
   return UnitTest::result();
}
