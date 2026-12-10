// The 3D maths types with raylib: converting to and from its types, and that what was moved out of raylib's hands
// (Ray3D::intersects, Math::floatEquals) gives what raylib's own functions give.
#include <random>
#include <sstream>
#include "ReyEngine.h"
#include "UnitTest.h"

using namespace ReyEngine;
using UnitTest::near;

int main(){
   {  // conversions both ways
      Vector3 v{1, 2, 3};
      Vec3<float> a(v);
      Vector3 back = a;
      CHECK(back.x == 1 && back.y == 2 && back.z == 3);
      Pos3<float> p(v);
      Size3<float> s(v);
      CHECK(p == Vec3<float>(1, 2, 3) && s == Vec3<float>(1, 2, 3));
      BoundingBox bb{{-1, -2, -3}, {1, 2, 3}};
      Box<float> box(bb);
      CHECK(box.size() == Vec3<float>(2, 4, 6));
      BoundingBox bb2 = box;
      CHECK(bb2.min.x == -1 && bb2.max.z == 3);
      Ray r{{0, 1, 2}, {0, 0, 1}};
      Ray3D ray(r);
      Ray r2 = ray;
      CHECK(r2.position.y == 1 && r2.direction.z == 1);
   }
   {  // transforms by a raylib matrix
      Matrix m = MatrixTranslate(10, 0, 0);
      CHECK(Vec3<float>(1, 2, 3).transform(m) == Vec3<float>(11, 2, 3));
      CHECK(Pos3<float>(1, 2, 3).transform(m) == Pos3<float>(11, 2, 3));
      auto moved = Box<float>(0, 0, 0, 1, 1, 1).transform(m);
      CHECK(moved.min() == Pos3<float>(10, 0, 0));
      auto movedRay = Ray3D({0, 0, 0}, {1, 0, 0}).transform(m);
      CHECK(movedRay.origin == Pos3<float>(10, 0, 0));
   }
   {  // Ray3D::intersects agrees with raylib's GetRayCollisionBox, which it replaced, on rays every which way: from
      // outside and inside, hitting and missing
      std::mt19937 rng(1234);
      std::uniform_real_distribution<float> spread(-4, 4), sizes(0.2f, 3);
      int tested = 0, agreed = 0, hits = 0;
      constexpr int TRIES = 20000;
      for (int i = 0; i < TRIES; i++) {
         Box<float> box(spread(rng), spread(rng), spread(rng), sizes(rng), sizes(rng), sizes(rng));
         Ray3D ray({spread(rng), spread(rng), spread(rng)}, {spread(rng), spread(rng), spread(rng)});
         if (i % 2) ray.direction = Vec3<float>(box.center() - ray.origin) + ray.direction * 0.1f; //half aimed at the box
         if (auto unit = ray.direction.normalize()) ray.direction = *unit; else continue;
         tested++;
         auto ours = ray.intersects(box);
         auto theirs = GetRayCollisionBox(ray, box);
         bool same = ours.has_value() == theirs.hit && (!ours || near(*ours, theirs.distance, 1e-3));
         if (same) agreed++;
         else std::printf("disagree: ray %s box %s: ours %s, raylib %s %f\n", (std::ostringstream() << ray).str().c_str(), box.toString().c_str(),
                          ours ? std::to_string(*ours).c_str() : "miss", theirs.hit ? "hit" : "miss", theirs.distance);
         if (theirs.hit) hits++;
      }
      CHECK(agreed == tested);
      CHECK(hits > tested / 4 && hits < tested * 3 / 4); //(plenty of both, hits and misses, to mean something)
      std::printf("ray/box: %d of %d agree with raylib (%d hits)\n", agreed, tested, hits);
   }
   {  // floatEquals is raymath's FloatEquals
      const float pairs[][2] = {{1, 1}, {1, 1.0000001f}, {1, 1.001f}, {1000, 1000.0001f}, {0, 1e-7f}, {0, 1e-5f}};
      for (auto& [a, b] : pairs) CHECK(Math::floatEquals(a, b) == (bool)FloatEquals(a, b));
   }
   return UnitTest::result();
}
