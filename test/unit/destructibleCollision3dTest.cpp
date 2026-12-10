// Destructible solids in a physics world, as they're carved: rays through the holes and off the faces inside them, a
// doorway blasted through a wall and walked through, a ledge cut into a block and stepped onto, a jagged hole walked
// into and out of, and debris landing in a pit. The collider keeps its id, layers and tag through it all.
#include <cmath>
#include "CharacterController3D.h"
#include "Debris3D.h"
#include "Destructible3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float STEP = 1.f / 120;
   constexpr float GRAVITY = 20;

   /// walks a body along at a level velocity, falling when off the ground
   void walk(CharacterController3D& body, const V3& level, float seconds){
      V3 velocity;
      for (int i = 0; i < (int)std::lround(seconds / STEP); i++) {
         velocity.x = level.x;
         velocity.z = level.z;
         velocity.y = body.isOnGround() ? 0 : velocity.y - GRAVITY * STEP;
         velocity = body.move(velocity, STEP).velocity;
      }
   }

   /// a floor, and a destructible solid as a collider
   struct Scene {
      PhysicsWorld3D world;
      DestructibleSolid3D solid;
      ColliderId id;
      explicit Scene(const ConvexPolyhedron& shape): solid(shape){
         world.addStaticBox(Aabb({-50, -1, -50}, {50, 0, 50}));
         id = world.addStaticMesh(solid.getTriangles(), 4, 77);
      }
      bool carve(const ConvexPolyhedron& piece){
         if (!solid.carve(piece)) return false;
         return world.replaceStaticMesh(id, solid.getTriangles());
      }
   };
}

int main(){
   {  // rays: stopped by the wall, then through the hole carved in it, and off its sides
      Scene s(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.25f}));
      auto before = s.world.raycast({0, 1, 5}, {0, 0, -1}, 20);
      CHECK(before && before->collider == s.id && before->tag == 77 && near(before->distance, 4.75f));
      CHECK(s.carve(ConvexPolyhedron::box({0, 1, 0}, {0.3f, 0.3f, 1})));
      CHECK(s.world.contains(s.id));
      CHECK(s.world.colliderCount() == 2);
      const auto through = s.world.raycast({0, 1, 5}, {0, 0, -1}, 20, 4);
      CHECK(!through); //clean through (the wall's layer only)
      const auto beside = s.world.raycast({1, 1, 5}, {0, 0, -1}, 20);
      CHECK(beside && beside->collider == s.id && near(beside->distance, 4.75f));
      const auto up = s.world.raycast({0, 1, 0}, {0, 1, 0}, 5); //from inside the hole: its roof, facing down
      CHECK(up && near(up->distance, 0.3f) && near(up->normal.y, -1));
      const auto side = s.world.raycast({0, 1, 0}, {1, 0, 0}, 5);
      CHECK(side && near(side->distance, 0.3f) && near(side->normal.x, -1));
      CHECK(!s.world.replaceStaticMesh(12345, {}));
   }
   {  // a doorway: blocked by the wall, then blasted through and walked through
      Scene s(ConvexPolyhedron::box({0, 1.5f, -2}, {3, 1.5f, 0.25f}));
      CharacterController3D body(&s.world);
      body.setFeet({0, 0, 0});
      walk(body, {0, 0, -4}, 1.5f);
      CHECK(body.getFeet().z > -1.75f + 0.39f - 0.01f); //against the wall
      CHECK(s.carve(ConvexPolyhedron::box({0, 1.1f, -2}, {0.7f, 1.2f, 1}))); //from below the floor to 2.3 up
      walk(body, {0, 0, -4}, 1.5f);
      CHECK(body.getFeet().z < -4);
      CHECK(body.isOnGround() && near(body.getFeet().y, 0, 0.01));
   }
   {  // a block too high to step onto, cut down at its front to a ledge that isn't: stepped onto, then against the rest
      Scene s(ConvexPolyhedron::box({0, 0.5f, -3}, {2, 0.5f, 2}));
      CharacterController3D body(&s.world);
      body.setFeet({0, 0, 0});
      walk(body, {0, 0, -3}, 1);
      CHECK(near(body.getFeet().y, 0, 0.01) && body.getFeet().z > -1.01f + 0.39f); //a wall, 1 high
      CHECK(s.carve(ConvexPolyhedron::box({0, 1, -1}, {3, 0.7f, 0.5f}))); //the top of its front half metre, down to 0.3
      walk(body, {0, 0, -3}, 1);
      CHECK(near(body.getFeet().y, 0.3f, 0.01));                         //up on the ledge
      CHECK(body.getFeet().z < -1.05f && body.getFeet().z > -1.51f + 0.39f); //and against what's left behind it
   }
   {  // a jagged hole knocked in a wall at the floor: walked into as far as it goes, and out again
      Scene s(ConvexPolyhedron::box({0, 1.5f, -2}, {3, 1.5f, 1}));
      for (int i = 0; i < 3; i++) CHECK(s.carve(jaggedLump({0, 1, -1 - 0.4f * i}, 1.5f, 31 + i)));
      CharacterController3D body(&s.world);
      body.setFeet({0, 0, 0});
      walk(body, {0, 0, -3}, 2);
      const V3 in = body.getFeet();
      CHECK(in.z < -1.5f);                         //in, under the overhang
      CHECK(!s.world.overlaps(body.capsuleAt(in))); //and not stuck in anything
      walk(body, {0, 0, 3}, 2);
      CHECK(body.getFeet().z > 2 && near(body.getFeet().y, 0, 0.01));
   }
   {  // debris dropped over a pit carved in a block lands in it, not on its top
      Scene s(ConvexPolyhedron::box({0, 0.5f, 0}, {2, 0.5f, 2}));
      CHECK(s.carve(ConvexPolyhedron::box({0, 1, 0}, {0.5f, 0.6f, 0.5f}))); //down to 0.4
      Debris3D bit({0, 2, 0}, {}, {}, {.radius = 0.1f});
      for (int i = 0; i < 600 && !bit.isAsleep(); i++) bit.step(s.world, 1.f / 60);
      CHECK(bit.isAsleep());
      CHECK(near(bit.getCenter().y, 0.5f, 0.02));
   }
   return UnitTest::result();
}
