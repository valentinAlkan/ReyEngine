// Convex polyhedra cut by planes, and destructible solids: volumes kept when cut, surfaces closed and facing out after
// carving, carves that miss or are full refused, what a carve took away, fracturing, and all of it the same every time.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "Destructible3D.h"
#include "UnitTest.h"

using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   /// the volume a closed surface of outward triangles holds (negative if they face in)
   double volumeOf(const std::vector<Triangle>& ts){
      double six = 0;
      for (const Triangle& t : ts) six += t.a.dot(t.b.cross(t.c));
      return six / 6;
   }
   /// a closed surface's area vectors add up to nothing
   bool closed(const std::vector<Triangle>& ts, double eps = 1e-3){
      double x = 0, y = 0, z = 0;
      for (const Triangle& t : ts) {
         const V3 n = (t.b - t.a).cross(t.c - t.a);
         x += n.x; y += n.y; z += n.z;
      }
      return std::fabs(x) < eps && std::fabs(y) < eps && std::fabs(z) < eps;
   }
   double volumeOf(const std::vector<ConvexPolyhedron>& ps){
      double v = 0;
      for (const auto& p : ps) v += p.volume();
      return v;
   }
   bool sameBits(const std::vector<Triangle>& a, const std::vector<Triangle>& b){
      return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(Triangle)) == 0);
   }
   const std::array<V3, 3> WORLD{V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
}

int main(){
   {  // a box: its volume, middle, faces out, and what's in it
      const auto box = ConvexPolyhedron::box({1, 2, 3}, {1, 0.5f, 2});
      CHECK(box.faces().size() == 6);
      CHECK(near(box.volume(), 8));
      CHECK(near(volumeOf(box.triangles()), 8));
      CHECK(closed(box.triangles()));
      CHECK((box.centroid() - V3(1, 2, 3)).magnitude() < 1e-4f);
      CHECK(box.contains({1, 2, 3}));
      CHECK(!box.contains({2.1f, 2, 3}));
      CHECK(near(box.bounds().lo.x, 0) && near(box.bounds().hi.z, 5));
      // turned
      const float s = std::sqrt(0.5f);
      const auto turned = ConvexPolyhedron::box({}, {1, 1, 1}, {V3(s, s, 0), V3(-s, s, 0), V3(0, 0, 1)});
      CHECK(near(turned.volume(), 8, 1e-3));
      CHECK(near(turned.bounds().hi.x, 2 * s, 1e-4));
   }
   {  // cut in two: both closed, the volumes adding up
      const auto box = ConvexPolyhedron::box({}, {1, 1, 1});
      const V3 n = V3(1, 2, 0.5f).normalize().value();
      const auto [in, out] = box.split(Plane::through({0.2f, 0.1f, 0}, n));
      CHECK(!in.empty() && !out.empty());
      CHECK(near(in.volume() + out.volume(), 8, 1e-3));
      CHECK(closed(in.triangles()) && closed(out.triangles()));
      CHECK(near(volumeOf(in.triangles()), in.volume(), 1e-3));
      CHECK(in.contains({-0.9f, -0.9f, 0}) && out.contains({0.9f, 0.9f, 0}));
      // through a corner, or missing: all one side
      const auto [all, none] = box.split(Plane::through({1, 1, 1}, V3(1, 1, 1).normalize().value()));
      CHECK(!all.empty() && none.empty() && near(all.volume(), 8, 1e-3));
      const auto [none2, all2] = box.split(Plane::through({-1, 0, 0}, {1, 0, 0}));
      CHECK(none2.empty() && !all2.empty());
      // along a face: nothing on the other side (not a sliver)
      const auto [whole, sliver] = box.split(Plane::through({1, 0, 0}, {1, 0, 0}));
      CHECK(!whole.empty() && sliver.empty());
   }
   {  // intersection and difference: the pieces outside, and the part inside, make the whole
      const auto a = ConvexPolyhedron::box({}, {1, 1, 1});
      const auto b = jaggedLump({0.8f, 0.7f, 0.2f}, 0.9f, 42);
      const auto both = a.intersection(b);
      const auto rest = a.minus(b);
      CHECK(!both.empty() && !rest.empty());
      CHECK(near(both.volume() + volumeOf(rest), 8, 2e-3));
      for (const auto& r : rest) CHECK(closed(r.triangles()));
      // apart: nothing shared, the whole left
      const auto far = ConvexPolyhedron::box({5, 0, 0}, {1, 1, 1});
      CHECK(a.intersection(far).empty());
      CHECK(a.minus(far).size() == 1 && near(a.minus(far)[0].volume(), 8));
   }
   {  // polygons: cut, and with a solid taken out
      const Polygon square{{-1, 0, -1}, {-1, 0, 1}, {1, 0, 1}, {1, 0, -1}};
      CHECK(near(polygonArea(square), 4));
      const auto s = splitPolygon(square, Plane::through({0.5f, 0, 0}, {1, 0, 0}));
      CHECK(near(polygonArea(s.inside), 3) && near(polygonArea(s.outside), 1));
      const auto onIt = splitPolygon(square, Plane::through({0, 0, 0}, {0, 1, 0}));
      CHECK(onIt.inside.empty() && onIt.outside.size() == 4); //lying on the plane: outside
      std::vector<Polygon> left;
      subtractPolygon(square, ConvexPolyhedron::box({0, 0, 0}, {0.5f, 0.5f, 0.5f}), left);
      float area = 0;
      for (const auto& p : left) area += polygonArea(p);
      CHECK(near(area, 3));
   }
   {  // a lump: the same from the same seed, different from another, about its centre, jagged
      const auto a = jaggedLump({1, 1, 1}, 0.5f, 7), b = jaggedLump({1, 1, 1}, 0.5f, 7), c = jaggedLump({1, 1, 1}, 0.5f, 8);
      CHECK(sameBits(a.triangles(), b.triangles()));
      CHECK(!sameBits(a.triangles(), c.triangles()));
      CHECK(a.contains({1, 1, 1}, 0.2f));
      CHECK(a.volume() > 0.1f && a.volume() < 1.f); //cut down from the 1 m box it started as
      CHECK(a.faces().size() > 6);
      CHECK(closed(a.triangles()));
   }
   {  // a wall carved: a hole in it, the surface closed and facing out, the volume gone what the carves took
      const auto solid = ConvexPolyhedron::box({0, 1, 0}, {2, 1, 0.25f});
      DestructibleSolid3D wall(solid);
      CHECK(wall.getSurface().size() == 12);
      CHECK(near(volumeOf(wall.getTriangles()), 4));
      double taken = 0;
      for (int i = 0; i < 6; i++) {
         const V3 at(-1.5f + 0.5f * i, 1 + 0.1f * i, 0.25f);
         CHECK(wall.carve(jaggedLump(at, 0.3f, 100 + i)));
         taken += volumeOf(wall.removedBy(wall.getCarves().size() - 1));
         CHECK(closed(wall.getTriangles(), 2e-3));
         CHECK(near(volumeOf(wall.getTriangles()), 4 - taken, 2e-3));
      }
      CHECK(wall.getRevision() == 6);
      CHECK(std::any_of(wall.getSurface().begin(), wall.getSurface().end(), [](const SurfaceTriangle& s){return s.fracture;}));
      CHECK(!wall.contains({-1.5f, 1, 0.24f}));   //in the first hole
      CHECK(wall.contains({0, 0.2f, 0}));         //low in the middle, untouched
      // overlapping carves: the second takes only what the first didn't
      DestructibleSolid3D block(ConvexPolyhedron::box({}, {1, 1, 1}));
      CHECK(block.carve(ConvexPolyhedron::box({1, 0, 0}, {0.5f, 0.5f, 0.5f})));
      CHECK(block.carve(ConvexPolyhedron::box({0.75f, 0, 0}, {0.5f, 0.5f, 0.5f})));
      CHECK(near(volumeOf(block.removedBy(0)), 0.5));
      CHECK(near(volumeOf(block.removedBy(1)), 0.25));
      CHECK(near(volumeOf(block.getTriangles()), 8 - 0.75, 1e-3));
      CHECK(closed(block.getTriangles()));
      // right through: a tunnel
      CHECK(block.carve(ConvexPolyhedron::box({0, 0, 0}, {0.2f, 0.2f, 3})));
      CHECK(near(volumeOf(block.getTriangles()), 8 - 0.75 - 0.16 * 2, 1e-3));
      CHECK(closed(block.getTriangles()));
   }
   {  // carves that take nothing, and a full solid, are refused
      DestructibleSolid3D block(ConvexPolyhedron::box({}, {1, 1, 1}), 2);
      CHECK(!block.carve(ConvexPolyhedron::box({5, 0, 0}, {0.5f, 0.5f, 0.5f}))); //misses
      CHECK(block.carve(ConvexPolyhedron::box({1, 0, 0}, {0.5f, 0.5f, 0.5f})));
      CHECK(!block.carve(ConvexPolyhedron::box({1.2f, 0, 0}, {0.2f, 0.2f, 0.2f}))); //all in that hole already
      CHECK(block.getCarves().size() == 1);
      CHECK(block.carve(ConvexPolyhedron::box({-1, 0, 0}, {0.5f, 0.5f, 0.5f})));
      CHECK(block.isFull());
      CHECK(!block.carve(ConvexPolyhedron::box({0, 1, 0}, {0.5f, 0.5f, 0.5f}))); //full
   }
   {  // fractured: as many pieces as asked (or as small as allowed), the volume kept
      const auto lump = jaggedLump({}, 0.5f, 3);
      const auto bits = fracture({lump}, 11, 6, 0.0001f);
      CHECK(bits.size() == 6);
      CHECK(near(volumeOf(bits), lump.volume(), 1e-3));
      for (const auto& b : bits) CHECK(closed(b.triangles()) && b.volume() > 0);
      const auto few = fracture({lump}, 11, 50, lump.volume() / 3);
      CHECK(few.size() < 50 && few.size() >= 2);
      CHECK(fracture({}, 1, 5, 0).empty());
   }
   {  // the same carves, the same surface, to the bit
      auto build = []{
         DestructibleSolid3D w(ConvexPolyhedron::box({0, 1, 0}, {2, 1, 0.25f}, WORLD));
         for (int i = 0; i < 10; i++) w.carve(jaggedLump(V3(-1.8f + 0.4f * i, 1.2f, 0.25f), 0.35f, 900 + i));
         return w.getTriangles();
      };
      CHECK(sameBits(build(), build()));
   }
   {  // battered: a wall carved as full as it gets, at random, stays closed with the volume right
      SplitMix64 rng(5);
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}));
      double taken = 0;
      int tries = 0;
      while (!wall.isFull() && tries++ < 500) {
         const V3 at(rng.range(-3, 3), rng.range(0, 3), rng.range(-0.3f, 0.3f));
         if (wall.carve(jaggedLump(at, rng.range(0.1f, 0.6f), rng.next()))) taken += volumeOf(wall.removedBy(wall.getCarves().size() - 1));
      }
      CHECK(wall.isFull());
      CHECK(closed(wall.getTriangles(), 1e-2));
      CHECK(near(volumeOf(wall.getTriangles()), 3 * 6 * 0.6 - taken, 1e-2));
      std::printf("a wall with %zu carves: %zu triangles\n", wall.getCarves().size(), wall.getSurface().size());
   }
   return UnitTest::result();
}
