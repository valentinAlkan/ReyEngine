// Shapes3D: the shapes drawn without a mesh are closed, face out, and are the size asked for; outlines have the lines
// they should; and see-through things are put furthest first.
#include <cstdio>
#include <map>
#include <tuple>
#include "Shapes3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using V3 = Shapes3D::V3;

namespace {
   /// every edge of a closed surface is used once each way round
   bool closed(const std::vector<V3>& tris) {
      std::map<std::tuple<long, long, long, long, long, long>, int> edges;
      auto key = [](const V3& a, const V3& b){
         auto q = [](float f){return std::lround(f * 1e4);};
         return std::make_tuple(q(a.x), q(a.y), q(a.z), q(b.x), q(b.y), q(b.z));
      };
      for (size_t i = 0; i < tris.size(); i += 3) {
         for (int k = 0; k < 3; k++) edges[key(tris[i + k], tris[i + (k + 1) % 3])]++;
      }
      for (const auto& [edge, count] : edges) {
         const auto& [ax, ay, az, bx, by, bz] = edge;
         const auto back = edges.find({bx, by, bz, ax, ay, az});
         if (count != 1 || back == edges.end() || back->second != 1) return false;
      }
      return true;
   }
   /// every triangle faces away from inside
   bool outward(const std::vector<V3>& tris, const V3& inside) {
      for (size_t i = 0; i < tris.size(); i += 3) {
         const V3 n = (tris[i + 1] - tris[i]).cross(tris[i + 2] - tris[i]);
         const V3 middle = (tris[i] + tris[i + 1] + tris[i + 2]) * (1.f / 3);
         if (n.dot(middle - inside) <= 0) return false;
      }
      return true;
   }
}

int main() {
   // spheres: closed, out, every point on the unit sphere, as many triangles as raylib's less the poles' slivers
   for (auto [rings, slices] : {std::pair{5, 7}, std::pair{8, 10}, std::pair{3, 4}}) {
      const auto s = Shapes3D::sphere(rings, slices);
      CHECK(s.size() % 3 == 0);
      CHECK(closed(s));
      CHECK(outward(s, {}));
      float worst = 0;
      for (const V3& p : s) worst = std::max(worst, std::fabs(p.magnitude() - 1));
      CHECK(worst < 1e-5f);
      CHECK(s.size() / 3 == (size_t)((rings + 2) * slices * 2 - 2 * slices));
   }
   std::printf("sphere 5x7: %zu triangles\n", Shapes3D::sphere(5, 7).size() / 3);

   // a box: twelve triangles, closed, out, its corners at a half
   {
      const auto b = Shapes3D::box();
      CHECK(b.size() == 36);
      CHECK(closed(b));
      CHECK(outward(b, {}));
      for (const V3& p : b) CHECK(std::fabs(p.x) == 0.5f && std::fabs(p.y) == 0.5f && std::fabs(p.z) == 0.5f);
   }

   // a cylinder, tapering, at a slant: closed, out, its ends where asked
   {
      const V3 a(1, 2, 3), b(2, 4, 1);
      const auto c = Shapes3D::cylinder(a, b, 0.3f, 0.1f, 8);
      CHECK(c.size() == 8 * 4 * 3);
      CHECK(closed(c));
      CHECK(outward(c, (a + b) * 0.5f));
      int atA = 0, atB = 0;
      for (const V3& p : c) {
         if (UnitTest::near((p - a).magnitude(), 0.3f) || (p - a).magnitude() < 1e-6f) atA++;
         if (UnitTest::near((p - b).magnitude(), 0.1f) || (p - b).magnitude() < 1e-6f) atB++;
      }
      CHECK(atA + atB == (int)c.size());
   }

   // a box's edges: twelve, each as long as the box is along it
   {
      const std::array<V3, 3> axes = {V3(0.6f, 0.8f, 0), V3(-0.8f, 0.6f, 0), V3(0, 0, 1)};
      const auto e = Shapes3D::boxEdges({1, 1, 1}, axes, {0.5f, 1, 2});
      CHECK(e.size() == 24);
      int x = 0, y = 0, z = 0;
      for (size_t i = 0; i < e.size(); i += 2) {
         const float length = (e[i + 1] - e[i]).magnitude();
         if (UnitTest::near(length, 1)) x++;
         else if (UnitTest::near(length, 2)) y++;
         else if (UnitTest::near(length, 4)) z++;
      }
      CHECK(x == 4 && y == 4 && z == 4);
   }

   // a capsule's outline: every point on it (radius from its axis segment)
   {
      const V3 a(0, 0, 0), b(0, 2, 0);
      const auto e = Shapes3D::capsuleEdges(a, b, 0.25f, 8, 3);
      CHECK(e.size() == 8 * (6 + 3 * 4));
      float worst = 0;
      for (const V3& p : e) {
         const float t = std::clamp(p.y, 0.f, 2.f);
         worst = std::max(worst, std::fabs((p - V3(0, t, 0)).magnitude() - 0.25f));
      }
      CHECK(worst < 1e-5f);
   }

   // furthest first; ties keep their order
   {
      const std::vector<V3> points = {{0, 0, 1}, {0, 0, 5}, {0, 0, 3}, {0, 0, -5}, {0, 0, 2}};
      const auto order = Shapes3D::backToFront(points, {0, 0, 0});
      CHECK((order == std::vector<size_t>{1, 3, 2, 4, 0}));
      const auto empty = Shapes3D::backToFront({}, {0, 0, 0});
      CHECK(empty.empty());
   }
   return UnitTest::result();
}
