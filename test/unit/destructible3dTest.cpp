// Convex polyhedra cut by planes, and destructible solids: volumes kept when cut, surfaces closed and facing out after
// carving, carves that miss or are full refused, what a carve took away, fracturing, and all of it the same every time.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "Structure3D.h"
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
      CHECK(wall.getSurface().size() == 12 && wall.getCells().size() == 1);
      CHECK(near(volumeOf(wall.getTriangles()), 4));
      double taken = 0;
      const uint32_t revision = wall.getRevision();
      for (int i = 0; i < 6; i++) {
         const V3 at(-1.5f + 0.5f * i, 1 + 0.1f * i, 0.25f);
         const auto done = wall.carve(jaggedLump(at, 0.3f, 100 + i));
         CHECK(done && !done->removed.empty() && !done->collapsed);
         if (done) taken += volumeOf(done->removed) + volumeOf(done->crumbled);
         CHECK(closed(wall.getTriangles(), 2e-3));
         CHECK(near(volumeOf(wall.getTriangles()), 4 - taken, 2e-3));
         CHECK(near(wall.volume(), 4 - taken, 2e-3));
      }
      CHECK(wall.getRevision() == revision + 6);
      CHECK(wall.components().size() == 1); //(holes, but all one piece)
      std::printf("a wall with 6 holes: %zu cells, %zu triangles\n", wall.getCells().size(), wall.getSurface().size());
      CHECK(std::any_of(wall.getSurface().begin(), wall.getSurface().end(), [](const SurfaceTriangle& s){return s.fracture;}));
      CHECK(std::any_of(wall.getSurface().begin(), wall.getSurface().end(), [](const SurfaceTriangle& s){return !s.fracture;}));
      CHECK(!wall.contains({-1.5f, 1, 0.24f}));   //in the first hole
      CHECK(wall.contains({0, 0.2f, 0}));         //low in the middle, untouched
      // overlapping carves: the second takes only what the first didn't
      DestructibleSolid3D block(ConvexPolyhedron::box({}, {1, 1, 1}));
      const auto first = block.carve(ConvexPolyhedron::box({1, 0, 0}, {0.5f, 0.5f, 0.5f}));
      const auto second = block.carve(ConvexPolyhedron::box({0.75f, 0, 0}, {0.5f, 0.5f, 0.5f}));
      CHECK(first && near(volumeOf(first->removed), 0.5) && first->crumbled.empty());
      CHECK(second && near(volumeOf(second->removed), 0.25));
      CHECK(near(volumeOf(block.getTriangles()), 8 - 0.75, 1e-3));
      CHECK(closed(block.getTriangles()));
      // right through: a tunnel
      CHECK(block.carve(ConvexPolyhedron::box({0, 0, 0}, {0.2f, 0.2f, 3})).has_value());
      CHECK(near(volumeOf(block.getTriangles()), 8 - 0.75 - 0.16 * 2, 1e-3));
      CHECK(closed(block.getTriangles()));
   }
   {  // carves that take nothing are refused
      DestructibleSolid3D block(ConvexPolyhedron::box({}, {1, 1, 1}));
      CHECK(!block.carve(ConvexPolyhedron::box({5, 0, 0}, {0.5f, 0.5f, 0.5f}))); //misses
      CHECK(block.carve(ConvexPolyhedron::box({1, 0, 0}, {0.5f, 0.5f, 0.5f})).has_value());
      const uint32_t revision = block.getRevision();
      CHECK(!block.carve(ConvexPolyhedron::box({1.2f, 0, 0}, {0.2f, 0.2f, 0.2f}))); //all in that hole already
      CHECK(block.getRevision() == revision);
   }
   {  // cells: a notch cut from a box's edge leaves pieces merged back to as few as are convex (two, here), glued
      DestructibleSolid3D block(ConvexPolyhedron::box({}, {1, 1, 1}));
      CHECK(block.carve(ConvexPolyhedron::box({1, 1, 0}, {0.5f, 0.5f, 2})).has_value()); //(the full length of an edge)
      CHECK(block.getCells().size() == 2);
      CHECK(block.getNeighbours()[0].size() == 1 && block.components().size() == 1);
      // two blocks side by side merge into one; a box and a turned one don't
      const auto a = ConvexPolyhedron::box({0, 0, 0}, {1, 1, 1}), b = ConvexPolyhedron::box({2, 0, 0}, {1, 1, 1});
      const auto ab = a.mergedWith(b);
      CHECK(ab && near(ab->volume(), 16, 1e-3) && ab->faces().size() == 6);
      CHECK(!a.mergedWith(ConvexPolyhedron::box({2, 0.5f, 0}, {1, 1, 1})));             //(offset: an L, not convex)
      CHECK(!a.mergedWith(ConvexPolyhedron::box({2.5f, 0, 0}, {1, 1, 1})));             //(apart)
      CHECK(near(ConvexPolyhedron::box({}, {1, 0.1f, 2}).thickness(), 0.2, 1e-5));
   }
   {  // cut right through: two pieces, each found, and one taken away leaves the other whole
      DestructibleSolid3D beam(ConvexPolyhedron::box({0, 1, 0}, {2, 0.2f, 0.2f}));
      const auto cut = beam.carve(ConvexPolyhedron::box({0.5f, 1, 0}, {0.1f, 1, 1}));
      CHECK(cut && cut->crumbled.empty());
      const auto parts = beam.components();
      CHECK(parts.size() == 2);
      const auto taken = beam.take(parts[1]);
      CHECK(taken.size() == parts[1].size() && beam.components().size() == 1);
      CHECK(near(beam.volume() + volumeOf(taken), 3.8 * 0.16, 1e-3));
      CHECK(closed(beam.getTriangles()));
      // made a solid of its own, moved: the same volume, the made faces moved with it (still not fracture)
      DestructibleSolid3D piece(taken, beam.getMadeFaces());
      const DestructibleSolid3D moved = piece.transformed(Quat::axisAngle({0, 1, 0}, 0.5f).matrix(), {0, 3, 0});
      CHECK(near(moved.volume(), piece.volume(), 1e-4) && moved.bounds().lo.y > 2.5f);
      size_t made = 0, broken = 0;
      for (const auto& t : moved.getSurface()) (t.fracture ? broken : made)++;
      CHECK(made > 0 && broken > 0);
   }
   {  // slivers crumble: a carve leaving a skin a few millimetres thick takes it too
      DestructibleSolid3D slab(ConvexPolyhedron::box({}, {1, 1, 0.5f}));
      const auto done = slab.carve(ConvexPolyhedron::box({0, 0, 0.1f}, {2, 2, 0.395f})); //(0.005 left at the back)
      CHECK(done && !done->crumbled.empty() && done->removed.size() == 1);
      CHECK(near(slab.volume() + volumeOf(done->removed) + volumeOf(done->crumbled), 4, 1e-3));
      CHECK(slab.volume() < 1.9f);
   }
   {  // broken into more cells than it may have: it all crumbles, and says so
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}), 12);
      SplitMix64 rng(9);
      bool collapsed = false;
      for (int i = 0; i < 200 && !collapsed; i++) {
         const V3 at(rng.range(-3, 3), rng.range(0, 3), 0.3f);
         if (auto done = wall.carve(jaggedLump(at, 0.3f, rng.next()))) collapsed = done->collapsed;
      }
      CHECK(collapsed && wall.empty() && wall.getSurface().empty());
   }
   {  // what holds up what: a stack of breakables on the ground stands; cut the bottom one in two, high up: its top half
      // and all above it are held by nothing
      const ConvexPolyhedron ground = ConvexPolyhedron::box({0, -0.5f, 0}, {10, 0.5f, 10});
      DestructibleSolid3D bottom(ConvexPolyhedron::box({0, 0.5f, 0}, {0.5f, 0.5f, 0.5f}));
      DestructibleSolid3D middle(ConvexPolyhedron::box({0, 1.5f, 0}, {0.5f, 0.5f, 0.5f}));
      DestructibleSolid3D top(ConvexPolyhedron::box({0.3f, 2.5f, 0}, {0.5f, 0.5f, 0.5f})); //(overhanging, still on it)
      DestructibleSolid3D beside(ConvexPolyhedron::box({1.5f, 1.5f, 0}, {0.5f, 0.5f, 0.5f})); //(against middle's side, above the ground)
      auto held = [&]{return heldUp({&bottom, &middle, &top, &beside}, {ground});};
      auto all = [](const std::vector<char>& h, char v){return std::all_of(h.begin(), h.end(), [v](char c){return c == v;});};
      auto h = held();
      CHECK(all(h[0], 1) && all(h[1], 1) && all(h[2], 1) && all(h[3], 0));
      CHECK(bottom.carve(ConvexPolyhedron::box({0, 0.7f, 0}, {2, 0.05f, 2})).has_value()); //sliced through
      h = held();
      CHECK(bottom.components().size() == 2);
      int heldCells = 0, loose = 0;
      for (size_t c = 0; c < bottom.getCells().size(); c++) (h[0][c] ? heldCells : loose)++;
      CHECK(heldCells >= 1 && loose >= 1);
      CHECK(all(h[1], 0) && all(h[2], 0));
      // resting a little apart, a little turned (as fallen things come to rest), still held
      DestructibleSolid3D fallen(ConvexPolyhedron::box({}, {0.3f, 0.3f, 0.3f}).transformed(Quat::axisAngle({1, 0, 0}, 0.05f).matrix(), {4, 0.31f, 0}));
      CHECK(all(heldUp({&fallen}, {ground})[0], 1));
      DestructibleSolid3D floating(ConvexPolyhedron::box({4, 0.4f, 0}, {0.3f, 0.05f, 0.3f}));
      CHECK(all(heldUp({&floating}, {ground})[0], 0));
      // known to rest on something (a rough spot of it, say, or a corner): held, while that is, where it rests
      DestructibleSolid3D base(ConvexPolyhedron::box({4, 0.25f, 0}, {0.3f, 0.25f, 0.3f}));
      DestructibleSolid3D perched(ConvexPolyhedron::box({}, {0.2f, 0.2f, 0.2f}).transformed(Quat::axisAngle({0, 0, 1}, 0.785f).matrix(), {4, 0.8f, 0}));
      const Aabb corner{{3.95f, 0.45f, -0.25f}, {4.05f, 0.55f, 0.25f}};
      CHECK(all(heldUp({&base, &perched}, {ground})[1], 0)); //(on a corner: no faces lie against each other)
      CHECK(all(heldUp({&base, &perched}, {ground}, {}, {{1, 0, corner}})[1], 1));
      CHECK(all(heldUp({&base, &perched}, {}, {}, {{1, 0, corner}})[1], 0)); //(the base held by nothing: nor's what's on it)
      CHECK(all(heldUp({&perched}, {}, {}, {{0, RestingOn::LEVEL, corner}})[0], 1));
   }
   {  // lying together any way: faces flat against each other (their area), sunk in (more), an edge (a little: the gap times its length)
      const ConvexPolyhedron a = ConvexPolyhedron::box({0, 0.5f, 0}, {0.5f, 0.5f, 0.5f});
      CHECK(near(joinedArea(a, ConvexPolyhedron::box({0, 1.5f, 0}, {0.5f, 0.5f, 0.5f}), 0.01f), 1.0, 0.01));
      CHECK(near(joinedArea(a, ConvexPolyhedron::box({0.5f, 1.5f, 0}, {0.5f, 0.5f, 0.5f}), 0.01f), 0.5, 0.01));
      CHECK(joinedArea(a, ConvexPolyhedron::box({0, 1.4f, 0}, {0.5f, 0.5f, 0.5f}), 0.01f) > 5);
      CHECK(near(joinedArea(a, ConvexPolyhedron::box({1, 1.5f, 0}, {0.5f, 0.5f, 0.5f}), 0.01f), 0.01, 0.002));
      CHECK(joinedArea(a, ConvexPolyhedron::box({0, 2, 0}, {0.5f, 0.5f, 0.5f}), 0.01f) == 0);
   }
   {  // what's built together stands together: a post at a slant, sunk into the ground, is held by it; a lintel between
      // two pillars, glued to them, is held (not glued, it isn't); so's what hangs from it, glued under it; cut one pillar
      // through and the lintel's held by the other; cut the other, and the lintel and what hangs from it fall
      auto all = [](const std::vector<char>& h, char v){return std::all_of(h.begin(), h.end(), [v](char c){return c == v;});};
      const ConvexPolyhedron ground = ConvexPolyhedron::box({0, -0.5f, 0}, {10, 0.5f, 10});
      DestructibleSolid3D post(ConvexPolyhedron::box({}, {0.15f, 1, 0.15f}).transformed(Quat::axisAngle({1, 0, 0}, 0.2f).matrix(), {5, 0.9f, 0}));
      CHECK(all(heldUp({&post}, {ground})[0], 1));
      DestructibleSolid3D left(ConvexPolyhedron::box({-1, 1, 0}, {0.2f, 1, 0.2f}));
      DestructibleSolid3D right(ConvexPolyhedron::box({1, 1, 0}, {0.2f, 1, 0.2f}));
      DestructibleSolid3D lintel(ConvexPolyhedron::box({0, 1.8f, 0}, {0.8f, 0.2f, 0.2f})); //(between them, against their sides)
      DestructibleSolid3D hanging(ConvexPolyhedron::box({0, 1.4f, 0}, {0.1f, 0.2f, 0.05f})); //(under it)
      auto held = [&](bool glued){
         std::vector<CellJoin> joins;
         if (glued) {
            for (const auto& j : joinsBetween(left, 0, lintel, 2)) joins.push_back(j);
            for (const auto& j : joinsBetween(right, 1, lintel, 2)) joins.push_back(j);
            for (const auto& j : joinsBetween(lintel, 2, hanging, 3)) joins.push_back(j);
         }
         return heldUp({&left, &right, &lintel, &hanging}, {ground}, {}, {}, joins);
      };
      CHECK(joinsBetween(left, 0, right, 1).empty() && joinsBetween(lintel, 2, hanging, 3).size() == 1);
      auto h = held(false);
      CHECK(all(h[0], 1) && all(h[1], 1) && all(h[2], 0) && all(h[3], 0));
      h = held(true);
      CHECK(all(h[2], 1) && all(h[3], 1));
      CHECK(left.carve(ConvexPolyhedron::box({-1, 0.5f, 0}, {1, 0.05f, 1})).has_value());
      h = held(true);
      CHECK(left.components().size() == 2 && all(h[0], 1) && all(h[2], 1) && all(h[3], 1)); //(left's top, cut off, glued to the lintel: held by it)
      CHECK(right.carve(ConvexPolyhedron::box({1, 0.5f, 0}, {0.3f, 0.05f, 1})).has_value());
      h = held(true);
      CHECK(all(h[2], 0) && all(h[3], 0));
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
   {  // battered: a wall carved at random, many times, stays closed with the volume right (until it collapses)
      SplitMix64 rng(5);
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}));
      double taken = 0;
      int carves = 0;
      for (int tries = 0; tries < 60; tries++) {
         const V3 at(rng.range(-3, 3), rng.range(0, 3), rng.range(-0.3f, 0.3f));
         if (auto done = wall.carve(jaggedLump(at, rng.range(0.1f, 0.6f), rng.next()))) {
            carves++;
            taken += volumeOf(done->removed) + volumeOf(done->crumbled);
            if (done->collapsed) break;
         }
      }
      CHECK(closed(wall.getTriangles(), 1e-2));
      CHECK(near(volumeOf(wall.getTriangles()), 3 * 6 * 0.6 - taken, 1e-2));
      CHECK(near(wall.volume(), 3 * 6 * 0.6 - taken, 1e-2));
      std::printf("a wall with %d carves: %zu cells, %zu pieces, %zu triangles\n", carves, wall.getCells().size(), wall.components().size(), wall.getSurface().size());
   }
   {  // limits: a small solid (a forearm) keeps thin slivers a wall would crumble, when it's told it may
      const auto arm = ConvexPolyhedron::box({}, {0.05f, 0.15f, 0.05f});
      const auto bite = ConvexPolyhedron::box({0, 0, 0.008f}, {0.1f, 0.03f, 0.05f}); //(leaving an 8 mm sliver)
      DestructibleSolid3D wall(arm), body(arm, DestructibleSolid3D::Limits{64, 1e-6f, 0.004f});
      const auto asWall = wall.carve(bite), asBody = body.carve(bite);
      CHECK(asWall && asBody);
      CHECK(!asWall->crumbled.empty());
      CHECK(asBody->crumbled.empty());
      CHECK(near(body.volume(), arm.volume() - volumeOf(asBody->removed), 1e-6));
      CHECK(body.transformed(Mat3{}, {1, 0, 0}).getLimits().minVolume == 1e-6f);
   }
   {  // several carved at once: as if one after another (what's left, and what's taken)
      const auto block = ConvexPolyhedron::box({}, {0.5f, 0.5f, 0.5f});
      const std::vector<ConvexPolyhedron> holes{jaggedLump({0.4f, 0, 0}, 0.2f, 1), jaggedLump({0.25f, 0.1f, 0}, 0.2f, 2), ConvexPolyhedron::box({0, -0.4f, 0}, {0.6f, 0.05f, 0.05f})};
      DestructibleSolid3D once(block), apart(block);
      const auto together = once.carve(holes);
      double takenApart = 0;
      for (const auto& h : holes) if (auto r = apart.carve(h)) takenApart += volumeOf(r->removed) + volumeOf(r->crumbled);
      CHECK(together.has_value());
      CHECK(near(once.volume(), apart.volume(), 1e-4));
      CHECK(near(volumeOf(together->removed) + volumeOf(together->crumbled), takenApart, 1e-4));
      CHECK(closed(once.getTriangles(), 1e-2));
      CHECK(!once.carve(std::vector<ConvexPolyhedron>{ConvexPolyhedron::box({5, 5, 5}, {0.1f, 0.1f, 0.1f})}).has_value());
   }
   return UnitTest::result();
}
