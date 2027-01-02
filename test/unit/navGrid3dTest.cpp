// The nav grid: floors mapped (on the ground, a crate's top, a step), not where there's no room (by a wall, under a low
// table), paths round a wall through its gap and pulled straight, up a step but not onto a crate, remapped where the
// world changes, and the same every time.
#include "NavGrid3D.h"
#include "UnitTest.h"

using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   struct Level {
      PhysicsWorld3D world;
      ColliderId wallLeft, wallRight;
      Level(){
         world.addStaticBox(Aabb({-10, -0.5f, -10}, {10, 0, 10}));        //the floor
         wallLeft = world.addStaticBox(Aabb({-10, 0, -0.2f}, {-1, 3, 0.2f})); //a wall across z = 0, with a gap
         wallRight = world.addStaticBox(Aabb({1, 0, -0.2f}, {10, 3, 0.2f}));  //from x -1 to 1
         world.addStaticBox(Aabb({5, 0, 5}, {7, 1, 7}));                  //a crate: too high to step onto
         world.addStaticBox(Aabb({-7, 0, 5}, {-5, 0.3f, 7}));             //a step
         world.addStaticBox(Aabb({-3, 1, -7}, {3, 1.1f, -5}));            //a table top, floating 1 m up: no room under it
      }
   };
   float length(const std::vector<V3>& path){
      float l = 0;
      for (size_t i = 1; i < path.size(); i++) l += (path[i] - path[i - 1]).magnitude();
      return l;
   }
}

int main(){
   Level level;
   NavGrid3D grid(level.world);
   CHECK(grid.walkableCount() > 1000);
   {  // every walkable floor listed, each a cell's
      const auto floors = grid.walkableFloors();
      CHECK(floors.size() == grid.walkableCount());
      bool each = true;
      for (const V3& f : floors) each = each && grid.cellAt(f) != NO_CELL && near(grid.floorOf(grid.cellAt(f)).y, f.y, 1e-3);
      CHECK(each);
   }
   {  // the floors: the ground, the step, the crate's and table's tops; none by the wall, or under the table
      const NavCell ground = grid.cellAt({0, 0, 4});
      CHECK(ground != NO_CELL);
      CHECK(near(grid.floorOf(ground).y, 0, 1e-3));
      const NavCell step = grid.cellAt({-6, 0.3f, 6});
      CHECK(step != NO_CELL && near(grid.floorOf(step).y, 0.3f, 1e-3));
      CHECK(grid.cellAt({6, 1, 6}) != NO_CELL);
      CHECK(grid.cellAt({0, 1.1f, -6}) != NO_CELL);
      CHECK(grid.cellAt({0, 0, -6}) == NO_CELL);       //under the table
      CHECK(grid.cellAt({4, 0, 0.3f}) == NO_CELL);     //a body there would be in the wall (its column, at z 0.2)
      CHECK(grid.cellAt({4, 0, 0.7f}) != NO_CELL);     //and that one, at z 0.6, a radius clear
      CHECK(grid.cellAt({4, 0, 1}) != NO_CELL);
   }
   {  // round the wall, through its gap: corners only where it turns, each leg walkable straight
      const auto path = grid.path({6, 0, 4}, {6, 0, -4});
      CHECK(path.has_value());
      if (path) {
         CHECK(path->size() >= 3 && path->size() <= 6);
         CHECK(near(path->front().x, 6, 1e-3) && near(path->back().z, -4, 1e-3));
         bool gap = false;
         for (size_t i = 1; i < path->size(); i++) {
            CHECK(grid.walkableLine((*path)[i - 1], (*path)[i]));
            const V3 a = (*path)[i - 1], b = (*path)[i];
            if ((a.z > 0) != (b.z > 0)) {
               const float x = a.x + (b.x - a.x) * (0 - a.z) / (b.z - a.z);
               gap = std::fabs(x) < 1;
            }
         }
         CHECK(gap);
         CHECK(length(*path) > 12 && length(*path) < 16);
      }
   }
   {  // straight across the open: just its ends
      const auto path = grid.path({-8, 0, 2}, {8, 0, 3});
      CHECK(path && path->size() == 2);
   }
   {  // up the step, but never onto the crate
      CHECK(grid.path({-6, 0, 2}, {-6, 0.3f, 6}).has_value());
      CHECK(!grid.path({6, 0, 2}, {6, 1, 6}).has_value());
      CHECK(!grid.walkableLine({6, 0, 3}, {6, 0, 6}));
   }
   {  // the same grid, the same path
      NavGrid3D again(level.world);
      const auto a = grid.path({6, 0, 4}, {-6, 0, -4}), b = again.path({6, 0, 4}, {-6, 0, -4});
      CHECK(a && b && a->size() == b->size());
      if (a && b) for (size_t i = 0; i < a->size(); i++) CHECK((*a)[i] == (*b)[i]);
   }
   {  // mapped again column by column (all of it a region), as all at once over the cores
      NavGrid3D again(level.world);
      again.rebuild(level.world.bounds());
      CHECK(again.walkableFloors() == grid.walkableFloors());
   }
   {  // from its map, for another world just the same; for one of another size, mapped afresh
      const NavGrid3D::Map map = grid.map();
      Level same;
      const NavGrid3D copy(same.world, map);
      CHECK(copy.walkableFloors() == grid.walkableFloors());
      const auto a = grid.path({6, 0, 4}, {-6, 0, -4}), b = copy.path({6, 0, 4}, {-6, 0, -4});
      CHECK(a && b && *a == *b);
      PhysicsWorld3D other;
      other.addStaticBox(Aabb({-3, -1, -3}, {3, 0, 3}));
      const NavGrid3D fresh(other), not_(other, map);
      CHECK(not_.walkableFloors() == fresh.walkableFloors() && !fresh.walkableFloors().empty());
   }
   {  // whether a body overlaps anything (no further than the first found): whenever contacts finds one, and only then
      int in = 0, out = 0;
      for (int i = 0; i < 4000; i++) {
         const V3 feet((float)(i % 41) * 0.5f - 10, (float)(i % 7) * 0.25f - 0.5f, (float)(i % 37) * 0.55f - 10);
         const Capsule body{feet + V3(0, 0.4f, 0), feet + V3(0, 1.4f, 0), 0.4f};
         const bool overlaps = level.world.overlaps(body);
         CHECK(overlaps == !level.world.contacts(body).empty());
         (overlaps ? in : out)++;
      }
      CHECK(in > 500 && out > 500);
   }
   {  // somewhere to keep clear of: gone round, if there's room to; the way just as good without it
      PhysicsWorld3D open;
      open.addStaticBox(Aabb({-20, -1, -20}, {20, 0, 20}));
      const NavGrid3D flat(open);
      const auto off = [](const std::vector<V3>& way){
         float nearest = 1e9f;
         for (size_t i = 1; i < way.size(); i++) {
            for (int k = 0; k <= 50; k++) nearest = std::min(nearest, (way[i - 1] + (way[i] - way[i - 1]) * ((float)k / 50)).magnitude());
         }
         return nearest;
      };
      const auto straight = flat.path({-12, 0, 0}, {12, 0, 0}), round = flat.path({-12, 0, 0}, {12, 0, 0}, 40000, {{0, 0, 0}, 6, 8});
      CHECK(straight && straight->size() == 2 && off(*straight) < 0.5f);
      CHECK(round && off(*round) > 3);
      // no way onto what stands by itself; then a slab beside it makes a step up to it, and there is
      open.addStaticBox(Aabb({4, 0, 4}, {7, 0.8f, 7}));
      NavGrid3D crate(open);
      CHECK(!crate.path({0, 0, 0}, {5.5f, 0.8f, 5.5f}));
      open.addStaticBox(Aabb({2, 0, 4}, {4, 0.4f, 7}));
      crate.rebuild(Aabb({2, 0, 4}, {4, 0.4f, 7}));
      CHECK(crate.path({0, 0, 0}, {5.5f, 0.8f, 5.5f}).has_value());
   }
   {  // the wall's right half knocked down and that bit remapped: now there's a straight way through
      level.world.remove(level.wallRight);
      grid.rebuild(Aabb({1, 0, -0.2f}, {10, 3, 0.2f}));
      CHECK(grid.cellAt({4, 0, 0}) != NO_CELL);
      const auto path = grid.path({6, 0, 4}, {6, 0, -4});
      CHECK(path && path->size() == 2);
   }
   return UnitTest::result();
}
