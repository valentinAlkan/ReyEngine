// The character controller, in the situations a player meets: standing, walls, corners, steps, slopes, ledges,
// ceilings, crouching, going fast, and doing it all the same way twice.
#include <cmath>
#include <numbers>
#include "CharacterController3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float STEP = 1.f / 120;
   constexpr float GRAVITY = 20;

   /// a body walking: velocity is the wanted level velocity, plus gravity when off the ground and a jump
   struct Walker {
      CharacterController3D body;
      V3 velocity;
      MoveResult last;
      Walker(const PhysicsWorld3D& world, const V3& feet, const CharacterSettings& settings = {}): body(&world, settings){body.setFeet(feet);}
      void run(const V3& walk, float seconds, bool jump = false){
         const int steps = (int)std::lround(seconds / STEP);
         for (int i = 0; i < steps; i++) {
            velocity.x = walk.x;
            velocity.z = walk.z;
            if (body.isOnGround()) {
               velocity.y = jump ? 6.5f : 0;
            } else {
               velocity.y -= GRAVITY * STEP;
            }
            last = body.move(velocity, STEP);
            velocity = last.velocity;
         }
      }
      [[nodiscard]] const V3& feet() const {return body.getFeet();}
   };

   PhysicsWorld3D flatWorld(){
      PhysicsWorld3D world;
      world.addStaticBox(Aabb({-50, -1, -50}, {50, 0, 50}));
      return world;
   }

   /// a ramp rising along -z at an angle, from z = 0, as a turned box whose top face is the slope
   void addRamp(PhysicsWorld3D& world, float degrees, float x){
      const float a = degrees * std::numbers::pi_v<float> / 180;
      const V3 up(0, std::cos(a), std::sin(a)), along(0, std::sin(a), -std::cos(a)); //the slope's normal, and up it
      const float length = 10, thick = 1;
      const V3 center = along * (length / 2) - up * (thick / 2) + V3(x, 0, 0);
      world.addStaticBox(center, {1.5f, thick / 2, length / 2}, {V3(1, 0, 0), up, along});
   }
}

int main(){
   {  // dropped a little above the floor: falls, lands, and stays put, not creeping
      auto world = flatWorld();
      Walker w(world, {0, 1, 0});
      CHECK(!w.body.isOnGround());
      w.run({}, 1);
      CHECK(w.body.isOnGround());
      CHECK(w.feet().y >= 0 && w.feet().y < 0.02f);
      const V3 rested = w.feet();
      w.run({}, 2);
      CHECK((w.feet() - rested).magnitude() < 1e-4f);
   }
   {  // walks on the flat at its speed, staying on the ground
      auto world = flatWorld();
      Walker w(world, {0, 0, 0});
      w.run({0, 0, -7}, 1);
      CHECK(near(w.feet().z, -7, 0.05));
      CHECK(w.body.isOnGround() && w.feet().y < 0.02f);
   }
   {  // straight into a wall: stops at it; at an angle: slides along it
      auto world = flatWorld();
      world.addStaticBox(Aabb({-20, 0, -5.2f}, {20, 3, -5}));
      Walker w(world, {0, 0, 0});
      w.run({0, 0, -7}, 2);
      CHECK(near(w.feet().z, -5 + 0.4f, 0.02) && w.last.hitWall);
      Walker slider(world, {0, 0, 0});
      slider.run({4, 0, -7}, 2);
      CHECK(near(slider.feet().z, -5 + 0.4f, 0.02));
      CHECK(slider.feet().x > 6); //kept going sideways along the wall
   }
   {  // into a corner: stops in it, neither through either wall nor jittering
      auto world = flatWorld();
      world.addStaticBox(Aabb({-20, 0, -5.2f}, {20, 3, -5}));
      world.addStaticBox(Aabb({3, 0, -20}, {3.2f, 3, 20}));
      Walker w(world, {0, 0, 0});
      w.run({5, 0, -5}, 2);
      CHECK(near(w.feet().z, -4.6f, 0.02) && near(w.feet().x, 2.6f, 0.02));
      const V3 there = w.feet();
      w.run({5, 0, -5}, 1);
      CHECK((w.feet() - there).magnitude() < 0.01f);
   }
   {  // a low step is walked up; a high one stops it
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.3f, -3}));  //0.3 high
      world.addStaticBox(Aabb({8.5f, 0, -10}, {11.5f, 0.6f, -3}));  //0.6 high: a step and a bit (once rode up its edge)
      Walker low(world, {0, 0, 0});
      low.run({0, 0, -5}, 1.5f);
      CHECK(low.feet().z < -4 && near(low.feet().y, 0.3f, 0.02) && low.body.isOnGround());
      Walker high(world, {10, 0, 0});
      high.run({0, 0, -5}, 1.5f);
      CHECK(near(high.feet().z, -3 + 0.4f, 0.03) && high.feet().y < 0.02f);
   }
   {  // stairs: up a flight of 0.25 m steps, 0.3 m deep, and back down without leaving them
      auto world = flatWorld();
      for (int i = 0; i < 8; i++) world.addStaticBox(Aabb({-1.5f, 0, -3 - 0.3f * (i + 1)}, {1.5f, 0.25f * (i + 1), -3 - 0.3f * i}));
      world.addStaticBox(Aabb({-1.5f, 0, -20}, {1.5f, 2, -5.4f})); //the landing at the top
      Walker w(world, {0, 0, 0});
      w.run({0, 0, -4}, 3);
      CHECK(w.feet().z < -6 && near(w.feet().y, 2, 0.02));
      bool stayedDown = true;
      for (int i = 0; i < 360; i++) {
         w.run({0, 0, 4}, STEP);
         if (w.feet().z > -5.4f && w.feet().z < -3.3f && !w.body.isOnGround()) stayedDown = false;
      }
      CHECK(stayedDown);
      CHECK(w.feet().z > -1 && w.feet().y < 0.02f);
   }
   {  // a 30 degree slope is walked up, and stood on without sliding; a 60 degree one can't be climbed
      auto world = flatWorld();
      addRamp(world, 30, 0);
      addRamp(world, 60, 10);
      Walker w(world, {0, 0, 1});
      w.run({0, 0, -4}, 1.5f);
      CHECK(w.feet().y > 1.5f && w.body.isOnGround());
      const V3 there = w.feet();
      w.run({}, 2);
      CHECK((w.feet() - there).magnitude() < 0.01f && w.body.isOnGround());
      Walker steep(world, {10, 0, 1});
      steep.run({0, 0, -4}, 2);
      CHECK(steep.feet().y < 0.8f);
   }
   {  // off a ledge a step high: stays on the ground; off a high one: falls, and lands
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.3f, 0}));
      world.addStaticBox(Aabb({8.5f, 0, -10}, {11.5f, 3, 0}));
      Walker low(world, {0, 0.3f, -2});
      low.run({}, 0.2f);
      bool grounded = true;
      for (int i = 0; i < 120; i++) {low.run({0, 0, 5}, STEP); grounded &= low.body.isOnGround();}
      CHECK(grounded && low.feet().y < 0.02f);
      Walker high(world, {10, 3, -2});
      high.run({}, 0.2f);
      bool fell = false;
      for (int i = 0; i < 240; i++) {high.run({0, 0, 5}, STEP); fell |= !high.body.isOnGround();}
      CHECK(fell && high.body.isOnGround() && high.feet().y < 0.02f && high.feet().z > 1);
   }
   {  // jumps into a low ceiling: stops going up, and comes back down
      auto world = flatWorld();
      world.addStaticBox(Aabb({-5, 2.2f, -5}, {5, 2.5f, 5}));
      Walker w(world, {0, 0, 0});
      w.run({}, STEP, true);
      float highest = 0;
      bool hit = false;
      for (int i = 0; i < 120; i++) {w.run({}, STEP); highest = std::max(highest, w.feet().y); hit |= w.last.hitCeiling;}
      CHECK(hit && highest + 1.8f <= 2.2f + 0.01f && w.body.isOnGround());
   }
   {  // crouched under something low: can't stand up until it's clear
      auto world = flatWorld();
      world.addStaticBox(Aabb({-5, 1.3f, -5}, {5, 1.6f, 0}));
      Walker w(world, {0, 0, 2});
      w.run({}, 0.1f);
      CHECK(w.body.setHeight(1.1f));
      w.run({0, 0, -4}, 1);
      CHECK(w.feet().z < -1); //under it
      CHECK(!w.body.setHeight(1.8f) && near(w.body.getHeight(), 1.1f));
      w.run({0, 0, 4}, 1.5f);
      CHECK(w.body.setHeight(1.8f));
   }
   {  // thinner and lower (lying down: radius 0.25, 0.5 tall), through a hole 0.6 wide and 0.6 high a standing body
      // can't get through; out the other side, back to full size; next to a wall, grown, it's pushed off it
      auto world = flatWorld();
      world.addStaticBox(Aabb({-5, 0, -2.1f}, {-0.3f, 3, -2}));   //a wall, but for a hole x -0.3 to 0.3, under 0.6
      world.addStaticBox(Aabb({0.3f, 0, -2.1f}, {5, 3, -2}));
      world.addStaticBox(Aabb({-0.3f, 0.6f, -2.1f}, {0.3f, 3, -2}));
      Walker w(world, {0, 0, 0});
      w.run({}, 0.1f);
      w.run({0, 0, -3}, 2);
      CHECK(w.feet().z > -2); //standing: stopped by it
      CHECK(w.body.setShape(0.25f, 0.5f) && near(w.body.getSettings().radius, 0.25f) && near(w.body.getHeight(), 0.5f));
      w.run({0, 0, -3}, 2);
      CHECK(w.feet().z < -2.5f); //through
      CHECK(w.body.setShape(0.4f, 1.8f) && near(w.body.getSettings().radius, 0.4f));
      // halfway through the hole, it can't get up
      w.body.setShape(0.25f, 0.5f);
      w.body.setFeet({0, 0, -2.05f});
      w.run({}, 0.1f);
      CHECK(!w.body.setShape(0.4f, 1.8f) && near(w.body.getSettings().radius, 0.25f) && near(w.body.getHeight(), 0.5f));
      // forced, it's that size there all the same (where it is unchanged), and never thinner than it's tall
      const auto at = w.feet();
      w.body.forceShape(0.4f, 1.8f);
      CHECK(near(w.body.getSettings().radius, 0.4f) && near(w.body.getHeight(), 1.8f) && near(w.feet().z, at.z));
      w.body.forceShape(0.3f, 0.2f);
      CHECK(near(w.body.getHeight(), 0.6f));
      w.body.setShape(0.25f, 0.5f);
      // lying against a wall, it gets up: pushed off it by what it grew
      w.body.setFeet({2, 0, -1.74f});
      w.run({}, 0.1f);
      CHECK(w.body.setShape(0.4f, 1.8f));
      CHECK(w.feet().z > -1.6f + 0.004f - 0.01f && w.feet().z < -1.55f);
   }
   {  // very fast at a thin wall: doesn't go through
      auto world = flatWorld();
      world.addStaticBox(Aabb({-20, 0, -5.05f}, {20, 3, -5}));
      Walker w(world, {0, 0, 0});
      w.run({0, 0, -150}, 0.2f);
      CHECK(w.feet().z > -5);
      // nor falling fast at a thin floor
      PhysicsWorld3D thin;
      thin.addStaticBox(Aabb({-5, -0.05f, -5}, {5, 0, 5}));
      CharacterController3D falling(&thin);
      falling.setFeet({0, 50, 0});
      auto result = falling.move({0, -200, 0}, 0.5f);
      CHECK(result.onGround && falling.getFeet().y > -0.01f);
   }
   {  // Quake-style steps: up a step at once, in one move, and down one at once too, and stepRise says how far
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.3f, -3}));
      Walker w(world, {0, 0, 0});
      float rise = 0;
      int moves = 0;
      for (int i = 0; i < 120 && w.feet().y < 0.2f; i++) {w.run({0, 0, -5}, STEP); rise = w.last.stepRise; moves++;}
      CHECK(w.last.stepped && near(rise, 0.3f, 0.01) && near(w.feet().y, 0.3f, 0.01) && w.body.isOnGround());
      w.run({0, 0, -5}, 0.5f);
      Walker down(world, {0, 0.3f, -5});
      down.run({}, 0.1f);
      float fell = 0;
      for (int i = 0; i < 240 && down.feet().y > 0.1f; i++) {down.run({0, 0, 5}, STEP); fell = down.last.stepRise;}
      CHECK(down.last.stepped && near(fell, -0.3f, 0.01) && down.feet().y < 0.02f && down.body.isOnGround());
   }
   {  // stepRise is only what the feet really jumped: running back and forth over a low lip (the round bottom brushing
      // its edge, and pushed up a little, then settling back), all the rises add up to how far it's gone up, no more
      auto world = flatWorld();
      world.addStaticBox(Aabb({-20, 0, -40}, {20, 0.05f, -3}));
      Walker w(world, {-15, 0, -3.1f});
      w.run({}, 0.1f);
      const float start = w.feet().y;
      float rises = 0, most = 0;
      for (int i = 0; i < 1200; i++) {
         const float t = (float)i * STEP;
         w.run({4, 0, 3 * std::sin(t * 9)}, STEP);
         rises += w.last.stepRise;
         most = std::max(most, std::fabs(rises - (w.feet().y - start)));
      }
      std::printf("over a lip: rises %.3f, risen %.3f, most apart %.3f\n", rises, w.feet().y - start, most);
      CHECK(most < 0.02f);
   }
   {  // the step height is what it says: 0.44 is stepped up, 0.46 isn't
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.44f, -3}));
      world.addStaticBox(Aabb({8.5f, 0, -10}, {11.5f, 0.46f, -3}));
      Walker low(world, {0, 0, 0}), high(world, {10, 0, 0});
      low.run({0, 0, -5}, 1.5f);
      high.run({0, 0, -5}, 1.5f);
      CHECK(near(low.feet().y, 0.44f, 0.02) && low.feet().z < -4);
      CHECK(high.feet().y < 0.02f && near(high.feet().z, -3 + 0.4f, 0.03));
   }
   {  // perching: on a crate's edge near the middle it stands; with its middle well past the edge, it slides off
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1, 0, -1}, {1, 1, 1}));
      Walker near_(world, {0, 1, 1.1f});      //middle 0.1 past the edge
      near_.run({}, 1);
      CHECK(near(near_.feet().y, 1, 0.01) && near_.body.isOnGround());
      Walker far(world, {0, 1, 1.3f});        //0.3 past it: nothing a step under its middle
      far.run({}, 1);
      CHECK(far.feet().y < 0.02f && far.feet().z > 1.39f && far.body.isOnGround());
   }
   {  // stood on stairs with its middle out over the step below: that holds it up (it's a step down), so it stays
      auto world = flatWorld();
      world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.25f, -3}));
      Walker w(world, {0, 0.25f, -2.7f});     //middle 0.3 past the edge, over the floor a step below
      w.run({}, 1);
      CHECK(near(w.feet().y, 0.25f, 0.01) && w.body.isOnGround());
   }
   {  // running down a walkable slope keeps to it, smoothly: never in the air, never stepping
      auto world = flatWorld();
      addRamp(world, 40, 0);
      Walker w(world, {0, 7, -7});      //dropped onto it, 5.9 up
      w.run({}, 1);
      const float top = w.feet().y;
      bool grounded = true, stepped = false;
      for (int i = 0; i < 120; i++) {w.run({0, 0, 9}, STEP); grounded &= w.body.isOnGround(); stepped |= w.last.stepped;}
      const float a = 40 * std::numbers::pi_v<float> / 180;
      CHECK(near(top, 7 * std::tan(a) + 0.4f / std::cos(a) - 0.4f, 0.01)); //resting on it (the round bottom), not hovering
      CHECK(grounded && !stepped && w.feet().y < 0.02f);
   }
   {  // the same walk twice, the same to the last bit
      auto run = [](){
         auto world = flatWorld();
         world.addStaticBox(Aabb({-1.5f, 0, -10}, {1.5f, 0.3f, -3}));
         addRamp(world, 25, 6);
         Walker w(world, {0, 0, 0});
         w.run({1.3f, 0, -5}, 1, true);
         w.run({-2, 0, -3}, 2);
         w.run({4, 0, 1}, 1.5f, true);
         return w.feet();
      };
      const V3 a = run(), b = run();
      CHECK(a.x == b.x && a.y == b.y && a.z == b.z);
   }
   {  // a moving mesh (a vehicle's shape) is solid: walked into, stood on, and it shoves a body it moves into
      auto world = flatWorld();
      const auto box = boxTriangles({-1, 0, -2}, {1, 1.5f, 2});
      MeshPose pose;
      pose.origin = {0, 0, -5};
      const ColliderId truck = world.addMovingMesh({box.begin(), box.end()}, pose);
      Walker w(world, {0, 0, 0});
      w.run({0, 0, -5}, 2);
      CHECK(near(w.feet().z, -2.6f, 0.02) && w.last.hitWall); //stopped by its side (0.4 off it)
      Walker on(world, {0, 3, -5});
      on.run({}, 1);
      CHECK(on.body.isOnGround() && near(on.feet().y, 1.5f, 0.02)); //standing on it
      // it moves into the first: pushed out as it walks
      for (int i = 0; i < 60; i++) {
         pose.origin.z += 0.01f;
         world.poseMovingMesh(truck, pose);
         w.run({}, STEP);
      }
      CHECK(w.feet().z > -2.0f && !world.overlaps(w.body.capsuleAt(w.feet())));
   }
   return UnitTest::result();
}
