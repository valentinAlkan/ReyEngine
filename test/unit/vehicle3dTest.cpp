// A wheeled vehicle on a rigid body: it settles on its springs, drives, shifts, brakes, turns without rolling over,
// climbs, rolls over kerbs, holds still on a slope, is rocked back over, and plays out the same every time. Tracked, it
// drives straight, turns on the spot and moving, climbs, holds still, and with a track off slews round it.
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
   /// a tank's: 46 tonnes on seven wheels a side, and one more at each end, up off the ground
   struct Tracked : Truck {
      void build(const V3& at, const Mat3& turn = {}){
         BodyDef def;
         def.parts.push_back(ConvexHull3D::box({1.1f, 0.3f, 2.6f}, V3(0, 0.8f, 0)).transformed(turn, at));
         def.parts.push_back(ConvexHull3D::box({1.75f, 0.3f, 3.4f}, V3(0, 1.4f, 0)).transformed(turn, at));
         def.mass = 46000;
         def.centreOfMass = at + turn * V3(0, 1.0f, 0);
         const BodyId body = bodies.add(def);
         std::vector<WheelDef> wheels;
         for (int side = -1; side <= 1; side += 2) {
            for (int i = 0; i < 9; i++) {
               WheelDef w;
               const bool end = i == 0 || i == 8;
               w.radius = 0.34f;
               w.width = 0.5f;
               w.travel = end ? 0.05f : 0.35f;
               const V3 mount = V3(1.42f * (float)side, end ? 0.78f : 0.34f + 0.35f - 0.12f, end ? (i ? 3.05f : -3.05f) : -2.25f + 0.75f * (float)(i - 1)) - V3(0, 1.0f, 0);
               w.mount = bodies.find(body)->rotation.transposed() * (turn * mount);
               w.driven = w.handbrake = true;
               w.spring = end ? 600000.f : 270000.f;
               w.bump = 22000;
               w.rebound = 30000;
               w.brakeTorque = 6000;
               w.inertia = 50;
               wheels.push_back(w);
            }
         }
         VehicleTuning t;
         t.tracked = true;
         t.torqueCurve = {{800, 3200}, {1300, 4700}, {1800, 4600}, {2600, 3700}};
         t.idleRpm = 800;
         t.redlineRpm = 2600;
         t.stallRpm = 1500;
         t.converterGain = 1.6f;
         t.gears = {4.2f, 2.5f, 1.6f, 1.0f};
         t.reverseGear = 3.4f;
         t.finalDrive = 4.9f;
         t.efficiency = 0.75f;
         t.shiftUpRpm = 2400;
         t.shiftDownRpm = 1300;
         t.shiftTime = 0.3f;
         t.engineBraking = 300;
         t.rollingResistance = 0.035f;
         t.dragArea = 5;
         t.steerRate = 3;
         t.yawDamping = 4;
         t.bumpStop = 1500000;
         vehicle.emplace(body, t, wheels);
      }
      [[nodiscard]] float heading() const {return std::atan2(forward().x, -forward().z);}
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
   }
   {  // tracked: it settles level and sleeps; off at full throttle, straight, to 32 km/h in a few seconds and on past 55;
      // it stops in a tank's length or three
      Tracked t;
      flat(t.world);
      t.build({0, 0.1f, 0});
      t.run({}, 4);
      std::printf("tank at rest: %.3f m up, %zu wheels touching, asleep %d\n", t.body().position.y, t.vehicle->wheelsTouching(), t.body().asleep);
      CHECK(t.vehicle->wheelsTouching() == 14 && t.up().y > 0.9999f && t.body().asleep);
      CHECK(near(t.body().position.y, 1.0f, 0.05f));
      float quick = 0;
      for (int i = 0; i < 25 * 120; i++) {
         t.run({1, 0, false}, STEP);
         if (quick == 0 && t.vehicle->speed() >= 32 / 3.6f) quick = (float)i * STEP;
      }
      const float fast = t.vehicle->speed(), from = t.body().position.z;
      CHECK(std::fabs(t.body().position.x) < 0.5f && std::fabs(t.heading()) < 0.01f);
      t.run({-1, 0, false}, 3.5f);
      std::printf("tank: 32 km/h in %.1f s, %.1f km/h at 25 s; stopped from it in %.1f m, going %.2f m/s\n", quick, fast * 3.6f, from - t.body().position.z, t.vehicle->speed());
      CHECK(quick > 2 && quick < 9);
      CHECK(fast > 55 / 3.6f && fast < 80 / 3.6f);
      CHECK(from - t.body().position.z < 40);
   }
   {  // on the spot: it turns about its middle at about the rate asked for, right and left, and stops turning when let go
      Tracked t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({}, 1);
      t.run({0, 1, false}, 1);
      const float a = t.heading();
      t.run({0, 1, false}, 1);
      const float rate = t.heading() - a;
      std::printf("tank on the spot: %.2f rad/s, moved %.2f m\n", rate, std::hypot(t.body().position.x, t.body().position.z));
      CHECK(rate > 0.55f && rate < 0.95f);
      CHECK(std::hypot(t.body().position.x, t.body().position.z) < 0.5f);
      t.run({}, 1);
      const float b = t.heading();
      t.run({}, 1);
      CHECK(std::fabs(t.heading() - b) < 0.01f);
      t.run({0, -1, false}, 2);
      CHECK(t.heading() < b - 0.8f);
   }
   {  // turning as it goes: right, keeping most of its speed, without tipping
      Tracked t;
      flat(t.world);
      t.build({0, 0, 0});
      t.run({1, 0, false}, 6);
      const float before = t.vehicle->speed(), was = t.heading();
      t.run({1, 1, false}, 2);
      std::printf("tank turning at %.1f m/s: %.2f rad in 2 s, then %.1f m/s, up %.3f\n", before, t.heading() - was, t.vehicle->speed(), t.up().y);
      CHECK(t.heading() - was > 0.4f && t.up().y > 0.97f && t.vehicle->speed() > before * 0.5f);
   }
   {  // up onto a block 70 cm high (its front wheels are higher off the ground than a truck's bumper), and it holds
      // still on a 45% slope
      Tracked t;
      flat(t.world);
      t.world.addStaticBox(Aabb({-6, 0, -30}, {6, 0.7f, -12}));
      t.build({0, 0, 0});
      t.run({0.5f, 0, false}, 8);
      std::printf("tank up a 70 cm step: at z %.1f, y %.2f\n", t.body().position.z, t.body().position.y);
      CHECK(t.body().position.z < -13);
      Tracked s;
      const float a = std::atan(0.45f);
      const V3 n(0, std::cos(a), std::sin(a)), along(0, std::sin(a), -std::cos(a)), x(1, 0, 0);
      const V3 c = along * 40;
      s.world.addStaticMesh({{x * -20 - c, x * 20 - c, x * 20 + c}, {x * -20 - c, x * 20 + c, x * -20 + c}});
      s.build(n * 0.05f, Mat3::columns(x, n, along * -1.f));
      s.run({}, 3);
      const V3 held = s.body().position;
      s.run({}, 2);
      std::printf("tank held on 45%%: slid %.3f m; ", (s.body().position - held).magnitude());
      CHECK((s.body().position - held).magnitude() < 0.05f);
      s.run({1, 0, false}, 4);
      std::printf("climbed to y %.1f from %.1f\n", s.body().position.y, held.y);
      CHECK(s.body().position.y > held.y + 2);
   }
   {  // a track off: driven, the other slews it round to that side, and steering does nothing for it
      Tracked t;
      flat(t.world);
      t.build({0, 0, 0});
      t.vehicle->setTrackBroken(0, true);
      CHECK(t.vehicle->trackBroken(0) && !t.vehicle->trackBroken(1));
      t.run({1, 0, false}, 4);
      std::printf("tank with its left track off: %.2f rad\n", t.heading());
      CHECK(t.heading() < -0.12f);
   }
   return UnitTest::result();
}
