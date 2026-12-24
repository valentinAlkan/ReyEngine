// A wheeled vehicle on a rigid body: it settles on its springs, drives, shifts, brakes, turns without rolling over,
// climbs, rolls over kerbs, holds still on a slope, is rocked back over, and plays out the same every time.
#include <cmath>
#include <numbers>
#include "Vehicle3D.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "the physics must not include raylib"
#endif

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float STEP = 1.f / 120;

   /// a pickup's size and weight: a box body, its centre of mass low, four wheels (the front steering, the back driven)
   struct Truck {
      PhysicsWorld3D world;
      RigidBodies3D bodies;
      std::optional<Vehicle3D> vehicle;
      Truck(): bodies(&world) {}
      void build(const V3& at, const Mat3& turn = {}){
         BodyDef def;
         def.parts.push_back(ConvexHull3D::box({0.9f, 0.45f, 2.6f}).transformed(turn, at + turn * V3(0, 0.95f, 0)));
         def.mass = 2100;
         def.centreOfMass = at + turn * V3(0, 0.75f, 0);
         def.inertiaScale = {1, 1, 1.6f}; //(harder to roll: about its length)
         def.friction = 0.4f;
         const BodyId body = bodies.add(def);
         const RigidBody3D* b = bodies.find(body);
         std::vector<WheelDef> wheels;
         for (int i = 0; i < 4; i++) {
            WheelDef w;
            const V3 mountAt = at + turn * V3(i % 2 ? 0.78f : -0.78f, 0.39f + 0.24f, i < 2 ? -1.6f : 1.6f);
            w.mount = b->rotation.transposed() * (mountAt - b->position);
            w.steers = i < 2;
            w.driven = i >= 2;
            w.handbrake = i >= 2;
            wheels.push_back(w);
         }
         vehicle.emplace(body, VehicleTuning{}, wheels, std::vector<AntiRollBar>{{0, 1, 30000}, {2, 3, 15000}});
      }
      void run(const VehicleControls& controls, float seconds){
         const int steps = (int)std::lround(seconds / STEP);
         for (int i = 0; i < steps; i++) {
            vehicle->step(bodies, world, controls, STEP);
            bodies.step(STEP);
         }
      }
      [[nodiscard]] const RigidBody3D& body() const {return *bodies.find(vehicle->body());}
      [[nodiscard]] V3 forward() const {return body().rotation * V3(0, 0, -1);}
      [[nodiscard]] V3 up() const {return body().rotation * V3(0, 1, 0);}
   };
   void flat(PhysicsWorld3D& world){world.addStaticBox(Aabb({-1500, -1, -1500}, {1500, 0, 1500}));}
}

int main(){
   {  // it settles on its springs (each squeezed by its share of the weight), level, and sleeps
      Truck t;
      flat(t.world);
      t.build({0, 0.2f, 0});
      t.run({}, 3);
      CHECK(t.vehicle->wheelsTouching() == 4);
      float load = 0;
      for (const auto& w : t.vehicle->wheels()) load += w.load;
      CHECK(near(load, 2100 * 9.81f, 2100 * 9.81f * 0.03f));
      CHECK(t.up().y > 0.999f);
      CHECK(t.body().asleep);
      const float squeezed = t.vehicle->wheels()[0].compression;
      CHECK(squeezed > 0.05f && squeezed < 0.22f);
   }
   {  // full throttle: it shifts up through the gears, to 100 km/h in about 9 s, and keeps straight
      Truck t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      int highest = 1;
      float hundred = 0;
      for (int i = 0; i < 20 * 120; i++) {
         t.run({1, 0, false}, STEP);
         highest = std::max(highest, t.vehicle->gear());
         if (hundred == 0 && t.vehicle->speed() >= 100 / 3.6f) hundred = (float)i * STEP;
      }
      CHECK(highest >= 4);
      CHECK(hundred > 6 && hundred < 13);
      CHECK(std::fabs(t.body().position.x) < 0.5f && t.up().y > 0.99f);
      CHECK(t.vehicle->rpm() <= VehicleTuning{}.redlineRpm + 200);
   }
   {  // braking hard from 90 km/h: it stops in about the distance real tyres would (with ABS), straight
      Truck t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      while (t.vehicle->speed() < 25) t.run({1, 0, false}, STEP);
      const float from = t.body().position.z;
      for (int i = 0; i < 6 * 120 && t.vehicle->speed() > 0.3f; i++) t.run({-1, 0, false}, STEP); //(held, it'd go on into reverse)
      const float stopped = from - t.body().position.z;
      CHECK(std::fabs(t.vehicle->speed()) < 0.3f);
      CHECK(stopped > 25 && stopped < 45); //(v² / 2 μ g: 29 m at a grip of 1.1)
      CHECK(std::fabs(t.body().position.x) < 1 && t.up().y > 0.99f);
   }
   {  // steering hard at speed turns it, without rolling over; let go, it straightens
      Truck t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      while (t.vehicle->speed() < 20) t.run({1, 0, false}, STEP);
      const V3 before = t.forward();
      float lowest = 1;
      for (int i = 0; i < 240; i++) {t.run({0.4f, 1, false}, STEP); lowest = std::min(lowest, t.up().y);}
      const V3 after = t.forward();
      CHECK(before.cross(after).y < -0.3f); //(turned right: clockwise from above)
      CHECK(lowest > 0.9f);
      t.run({0.4f, 0, false}, 2);
      CHECK(std::fabs(t.body().angularVelocity.y) < 0.1f && t.up().y > 0.98f);
   }
   {  // a slalom at 60 km/h: always on its wheels
      Truck t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      while (t.vehicle->speed() < 60 / 3.6f) t.run({1, 0, false}, STEP);
      float lowest = 1;
      for (int i = 0; i < 8 * 120; i++) {
         const float steer = (i / 90) % 2 ? 1.f : -1.f;
         t.run({0.6f, steer, false}, STEP);
         lowest = std::min(lowest, t.up().y);
      }
      CHECK(lowest > 0.85f);
   }
   {  // up a 30% slope from standing; and let go on it, it holds still
      Truck t;
      flat(t.world);
      const float a = std::atan(0.3f);
      const V3 axes[3] = {{1, 0, 0}, {0, std::cos(a), std::sin(a)}, {0, -std::sin(a), std::cos(a)}};
      t.world.addStaticBox({0, -4 * std::cos(a) + 40 * std::sin(a), -10 - 40 * std::cos(a) - 4 * std::sin(a)}, {5, 4, 40}, {axes[0], axes[1], axes[2]});
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      t.run({1, 0, false}, 5);
      CHECK(t.body().position.y > 3); //(well up it)
      t.run({}, 5); //(rolling on up it, it slows and stops)
      const V3 at = t.body().position;
      t.run({}, 3);
      CHECK(t.body().asleep);
      CHECK((t.body().position - at).magnitude() < 0.6f);
   }
   {  // over a 15 cm kerb at walking pace: up and on, still level
      Truck t;
      flat(t.world);
      t.world.addStaticBox(Aabb({-10, 0, -60}, {10, 0.15f, -8}));
      t.build({0, 0, 0});
      t.run({}, 0.5f);
      t.run({0.25f, 0, false}, 8);
      CHECK(t.body().position.z < -12 && t.vehicle->wheelsTouching() == 4);
      CHECK(t.up().y > 0.99f);
   }
   {  // on its roof, stopped: steering rocks it back over onto its wheels
      Truck t;
      flat(t.world);
      t.build({0, 0, 0});
      {  // turned over about its centre of mass, a little over the ground
         const Mat3 over = Quat::axisAngle({0, 0, 1}, std::numbers::pi_v<float>).matrix();
         const V3 com = t.body().addedAt;
         t.bodies.place(t.vehicle->body(), over, V3(0, 1.8f, 0) - over * com);
      }
      t.run({}, 2);
      CHECK(t.up().y < -0.9f);
      for (int i = 0; i < 6 * 120 && t.up().y < 0.9f; i++) t.run({0, 1, false}, STEP);
      t.run({}, 2);
      CHECK(t.up().y > 0.95f && t.vehicle->wheelsTouching() == 4);
   }
   {  // a wheel made smaller (a flat tyre, on its rim) sits its corner lower; wheels dragged slow the vehicle coasting
      auto coast = [](bool flatTyre, float& level, float& low, float& lean){
         Truck t;
         flat(t.world);
         t.build({0, 0.2f, 0});
         t.run({}, 2);
         level = t.vehicle->wheelFrame(t.body(), 1).centre.y;
         if (flatTyre) {
            t.vehicle->setWheelRadius(1, 0.25f);
            t.vehicle->setWheelMount(1, t.vehicle->wheelDefs()[1].mount - V3(0, 0.05f, 0));
            for (size_t w = 0; w < 4; w++) t.vehicle->setWheelDrag(w, 10);
            t.vehicle->setWheelGrip(1, 0.6f);
            t.bodies.wake(t.vehicle->body());
         }
         t.run({}, 2);
         low = t.vehicle->wheelFrame(t.body(), 1).centre.y;
         lean = (t.body().rotation * V3(1, 0, 0)).y;
         t.run({1, 0, false}, 4);
         const float from = t.vehicle->speed();
         t.run({}, 3);
         return from - t.vehicle->speed();
      };
      float level, low, lean, level2, low2, lean2;
      const float whole = coast(false, level, low, lean), dragged = coast(true, level2, low2, lean2);
      CHECK(low2 < level2 - 0.1f && std::fabs(low - level) < 0.01f);
      CHECK(lean2 < -0.02f); //(leaning onto it: wheel 1's on the right)
      CHECK(dragged > whole + 0.5f);
   }
   {  // the same drive twice, the same to the last bit
      auto drive = [](){
         Truck t;
         flat(t.world);
         t.world.addStaticBox(Aabb({-3, 0, -40}, {3, 0.12f, -30}));
         t.build({0, 0, 0});
         t.run({1, 0.3f, false}, 3);
         t.run({1, -1, true}, 2);
         t.run({-1, 0.5f, false}, 2);
         return t.body().position;
      };
      const V3 a = drive(), b = drive();
      CHECK(a.x == b.x && a.y == b.y && a.z == b.z);
   }
   {  // its front wheels knocked out of line (toed right: a bent rack) pull it right, driving straight with the wheel held
      Truck straight, toed;
      flat(straight.world);
      flat(toed.world);
      straight.build({0, 0, 0});
      toed.build({0, 0, 0});
      toed.vehicle->setWheelToe(0, 0.03f);
      toed.vehicle->setWheelToe(1, 0.03f);
      CHECK(toed.vehicle->wheelToe(0) == 0.03f);
      straight.run({}, 0.5f);
      toed.run({}, 0.5f);
      straight.run({0.6f, 0, false}, 6);
      toed.run({0.6f, 0, false}, 6);
      std::printf("toed 0.03 rad: %.2f m to the side in 6 s (straight %.2f); %.1f m on, %.1f m/s, heading %.3f\n", toed.body().position.x, straight.body().position.x, -toed.body().position.z, toed.vehicle->speed(), std::atan2(toed.forward().x, -toed.forward().z));
      CHECK(toed.body().position.x > straight.body().position.x + 5);
   }   return UnitTest::result();
}
