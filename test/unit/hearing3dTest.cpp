// How a sound is heard: louder near, silent far off, and from the side it's on. Maths only: no raylib.
#include "Hearing3D.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "Hearing3D.h must not include raylib"
#endif

using namespace ReyEngine;
using UnitTest::near;

int main(){
   const Listener3D facing{}; //at the origin, facing -z: +x is their right
   const Falloff3D f{2, 50, 0.8f};
   {  // close: full volume; further: quieter; past far: nothing
      CHECK(near(hear(facing, {0, 0, -1}, f).volume, 1));
      CHECK(near(hear(facing, {0, 0, -2}, f).volume, 1));
      const float at10 = hear(facing, {0, 0, -10}, f).volume, at30 = hear(facing, {0, 0, -30}, f).volume;
      CHECK(at10 < 0.2f && at10 > 0.15f); //(2 / 10, a little faded)
      CHECK(at30 < at10 && at30 > 0);
      CHECK(hear(facing, {0, 0, -50}, f).volume == 0 && hear(facing, {0, 0, -80}, f).volume == 0);
   }
   {  // which side: ahead is in both ears, right is right, left is left, behind in both
      CHECK(near(hear(facing, {0, 0, -5}, f).pan, 0));
      CHECK(near(hear(facing, {5, 0, 0}, f).pan, 0.8f));
      CHECK(near(hear(facing, {-5, 0, 0}, f).pan, -0.8f));
      CHECK(near(hear(facing, {0, 0, 5}, f).pan, 0));
      CHECK(near(hear(facing, {0, 0, 0}, f).pan, 0)); //(right at them)
   }
   {  // turned to face +x: what's at +z is now on their right
      const Listener3D turned{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
      CHECK(hear(turned, {0, 0, 5}, f).pan > 0.7f);
      CHECK(hear(turned, {0, 0, -5}, f).pan < -0.7f);
   }
   return UnitTest::result();
}
