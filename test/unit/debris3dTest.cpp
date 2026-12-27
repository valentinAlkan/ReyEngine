// Debris: falling, bouncing lower each time, settling a radius above the floor, sliding to a stop, off walls even when
// fast, tumbling with its axes kept square, a long piece lying down, and staying put asleep.
#include "Debris3D.h"
#include "UnitTest.h"

using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float FRAME = 1.f / 60;
   PhysicsWorld3D floorWorld(){
      PhysicsWorld3D w;
      w.addStaticBox({0, -0.5f, 0}, {50, 0.5f, 50}, {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)});
      return w;
   }
   bool square(const std::array<V3, 3>& a){
      return near(a[0].magnitude(), 1, 1e-3) && near(a[1].magnitude(), 1, 1e-3) && near(a[2].magnitude(), 1, 1e-3)
          && std::fabs(a[0].dot(a[1])) < 1e-3f && std::fabs(a[1].dot(a[2])) < 1e-3f && std::fabs(a[0].dot(a[2])) < 1e-3f;
   }
}

int main(){
   {  // it tells how hard it struck: dropped 2 m, it lands at about 6 m/s; in the air, and lying there, nothing
      const PhysicsWorld3D w = floorWorld();
      Debris3D d({0, 2, 0}, {}, {}, {.radius = 0.1f});
      float first = 0;
      bool airborneQuiet = true;
      for (int i = 0; i < 600 && first == 0; i++) {
         d.step(w, FRAME);
         if (d.getLastHit() > 0) first = d.getLastHit();
         else airborneQuiet &= d.getCenter().y > 0.09f;
      }
      CHECK(airborneQuiet);
      CHECK(first > 5 && first < 6.6f); //(sqrt(2 g 1.9): 6.1)
      for (int i = 0; i < 600 && !d.isAsleep(); i++) d.step(w, FRAME);
      d.step(w, FRAME);
      CHECK(d.getLastHit() == 0);
   }
   {  // dropped: falls, bounces lower each time, and settles on the floor
      const PhysicsWorld3D w = floorWorld();
      Debris3D d({0, 2, 0}, {}, {}, {.radius = 0.1f});
      float lowest = 10, peak = 0;
      std::vector<float> peaks;
      float last = 2;
      bool rising = false;
      for (int i = 0; i < 600 && !d.isAsleep(); i++) {
         d.step(w, FRAME);
         const float y = d.getCenter().y;
         lowest = std::min(lowest, y);
         if (y > last) {rising = true; peak = y;}
         else if (rising) {peaks.push_back(peak); rising = false;}
         last = y;
      }
      CHECK(d.isAsleep());
      CHECK(lowest > 0.09f);                                        //never into the floor
      CHECK(near(d.getCenter().y, 0.1f, 0.01));                     //resting a radius up
      CHECK(!peaks.empty() && peaks[0] < 2 * 0.3f * 0.3f + 0.2f);   //bounced to about restitution² of the drop
      for (size_t i = 1; i < peaks.size(); i++) CHECK(peaks[i] < peaks[i - 1]);
   }
   {  // thrown along the floor: slides, slows, and stops
      const PhysicsWorld3D w = floorWorld();
      Debris3D d({0, 0.1f, 0}, {5, 0, 0}, {0, 0, -10});
      for (int i = 0; i < 600 && !d.isAsleep(); i++) d.step(w, FRAME);
      CHECK(d.isAsleep() && d.getCenter().x > 1 && d.getCenter().x < 10 && near(d.getCenter().y, 0.1f, 0.01));
   }
   {  // fast into a wall: off it, not through it
      PhysicsWorld3D w = floorWorld();
      w.addStaticBox({3, 1, 0}, {0.1f, 1, 2}, {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)});
      Debris3D d({0, 1, 0}, {60, 0, 0}, {}, {.radius = 0.05f});
      for (int i = 0; i < 300 && !d.isAsleep(); i++) {
         d.step(w, FRAME);
         CHECK(d.getCenter().x < 2.9f);
      }
      CHECK(d.isAsleep() && d.getCenter().x < 2.9f);
   }
   {  // tumbling: its axes turn and stay unit and square; a point on it goes round with them
      const PhysicsWorld3D w;                                       //(nothing to meet)
      Debris3D d({0, 0, 0}, {}, {0, 3.14159265f, 0}, {.gravity = 0});
      for (int i = 0; i < 30; i++) d.step(w, FRAME);                //half a second: a quarter turn
      CHECK(square(d.getAxes()));
      CHECK((d.point({1, 0, 0}) - V3(0, 0, -1)).magnitude() < 0.02f);
   }
   {  // a long piece dropped standing: tips over, lies along the floor, and never puts an end through it
      const PhysicsWorld3D w = floorWorld();
      Debris3D d({0, 1, 0}, {}, {}, {.radius = 0.05f, .longAxis = {0, 1, 0.05f}, .halfLength = 0.3f});
      float lowestEnd = 10;
      for (int i = 0; i < 900 && !d.isAsleep(); i++) {
         d.step(w, FRAME);
         const V3 axis = d.getLongAxis();
         lowestEnd = std::min(lowestEnd, std::min((d.getCenter() + axis * 0.3f).y, (d.getCenter() - axis * 0.3f).y));
      }
      CHECK(d.isAsleep());
      CHECK(std::fabs(d.getLongAxis().y) < 0.1f && near(d.getLongAxis().magnitude(), 1, 1e-3));
      CHECK(near(d.getCenter().y, 0.05f, 0.03));
      CHECK(lowestEnd > -0.02f);
   }
   {  // asleep, it stays put
      const PhysicsWorld3D w = floorWorld();
      Debris3D d({0, 0.1f, 0}, {}, {});
      d.step(w, FRAME);
      CHECK(d.isAsleep());
      const V3 at = d.getCenter();
      for (int i = 0; i < 60; i++) d.step(w, FRAME);
      CHECK(d.getCenter() == at);
      // pushed: it wakes and goes, the way it's pushed
      d.push({2, 1, 0});
      CHECK(!d.isAsleep());
      d.step(w, FRAME);
      CHECK(d.getCenter().x > at.x);
   }
   return UnitTest::result();
}
