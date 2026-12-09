// The 3D maths types on their own, without raylib: this program isn't linked to it, and fails to build if
// ReyMath3D.h ever pulls it in.
#include "ReyMath3D.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "ReyMath3D.h must not include raylib"
#endif

using namespace ReyEngine;
using UnitTest::near;

int main(){
   {  // Vec3 arithmetic
      Vec3<float> a(1, 2, 3), b(4, 5, 6);
      CHECK((a + b) == Vec3<float>(5, 7, 9));
      CHECK((b - a) == Vec3<float>(3, 3, 3));
      CHECK(a.dot(b) == 32);
      CHECK(Vec3<float>(1, 0, 0).cross({0, 1, 0}) == Vec3<float>(0, 0, 1));
      CHECK(near(Vec3<float>(3, 4, 0).magnitude(), 5));
      CHECK(!Vec3<float>().normalize());
      CHECK(near(Vec3<float>(0, 0, 9).normalize()->z, 1));
      CHECK(Vec3<float>::fromString("{1.5, -2, 3}") == Vec3<float>(1.5f, -2, 3));
   }
   {  // UnitVector3
      UnitVector3 u(0, 3, 4);
      CHECK(u.valid());
      CHECK(near(u.y(), 0.6) && near(u.z(), 0.8));
      CHECK(!UnitVector3(0, 0, 0).valid());
   }
   {  // Box
      auto box = Box<float>::fromCenter({0, 0, 0}, Size3<float>(2));
      CHECK(box.min() == Pos3<float>(-1, -1, -1));
      CHECK(box.contains(Vec3<float>(0.5f, 0.5f, -0.5f)));
      CHECK(!box.contains(Vec3<float>(1.5f, 0, 0)));
      CHECK(box.intersects(Box<float>(0.5f, 0.5f, 0.5f, 3, 3, 3)));
      CHECK(!box.intersects(Box<float>(2, 2, 2, 1, 1, 1)));
      auto merged = box.merge(Box<float>(2, 2, 2, 1, 1, 1));
      CHECK(merged.max() == Pos3<float>(3, 3, 3));
   }
   {  // Ray3D against a box: from outside, from inside, missing, and behind
      auto box = Box<float>::fromCenter({0, 0, 0}, Size3<float>(2));
      Ray3D toward({-5, 0, 0}, {1, 0, 0});
      CHECK(toward.intersects(box) && near(*toward.intersects(box), 4));
      Ray3D inside({0, 0, 0}, {0, 1, 0});
      CHECK(inside.intersects(box) && near(*inside.intersects(box), 1)); //to where it leaves
      Ray3D miss({-5, 3, 0}, {1, 0, 0});
      CHECK(!miss.intersects(box));
      Ray3D away({-5, 0, 0}, {-1, 0, 0});
      CHECK(!away.intersects(box));
      Ray3D parallelOutside({-5, 1.5f, 0}, {1, 0, 0});
      CHECK(!parallelOutside.intersects(box));
      CHECK(near(toward.at(4).x, -1));
   }
   return UnitTest::result();
}
