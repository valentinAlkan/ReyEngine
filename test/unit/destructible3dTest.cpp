// Convex polyhedra cut by planes, and destructible solids: volumes kept when cut, surfaces closed and facing out after
// carving, carves that miss or are full refused, what a carve took away, fracturing, and all of it the same every time.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "Structure3D.h"
#include "UnitTest.h"
#include <bit>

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
   {  // a body's shape for its cells (coarseParts): a slab cut into many is one part, as big as the slab; an L of them two
      // or more, each close to what it covers; every cell's corners within a part; never more than asked
      const auto covered = [](const std::vector<ConvexPolyhedron>& cells, const std::vector<ConvexPolyhedron>& parts){
         for (const auto& cell : cells) for (const Polygon& f : cell.faces()) for (const V3& v : f) {
            if (!std::any_of(parts.begin(), parts.end(), [&v](const ConvexPolyhedron& p){return p.contains(v, -1e-3f);})) return false;
         }
         return true;
      };
      std::vector<ConvexPolyhedron> slab;
      for (int i = 0; i < 10; i++) for (int j = 0; j < 10; j++) slab.push_back(ConvexPolyhedron::box({-0.9f + 0.2f * (float)i, -0.9f + 0.2f * (float)j, 0}, {0.1f, 0.1f, 0.05f}));
      const auto one = coarseParts(slab);
      CHECK(one.size() == 1 && near(one[0].volume(), 0.4f, 1e-3) && covered(slab, one));
      std::vector<ConvexPolyhedron> ell;
      for (int i = 0; i < 10; i++) ell.push_back(ConvexPolyhedron::box({0.1f + 0.2f * (float)i, 0.1f, 0}, {0.1f, 0.1f, 0.05f}));
      for (int j = 1; j < 10; j++) ell.push_back(ConvexPolyhedron::box({0.1f, 0.1f + 0.2f * (float)j, 0}, {0.1f, 0.1f, 0.05f}));
      const auto parts = coarseParts(ell);
      float cellsVolume = 0, partsVolume = 0;
      for (const auto& c : ell) cellsVolume += c.volume();
      for (const auto& p : parts) partsVolume += p.volume();
      std::printf("   an L of 19 cells: %zu parts, %.0f%% of its volume\n", parts.size(), 100 * partsVolume / cellsVolume);
      CHECK(parts.size() >= 2 && parts.size() <= 8 && partsVolume < 1.2f * cellsVolume && covered(ell, parts));
      const auto few = coarseParts(ell, 1); //(one at most: the box round all of it)
      CHECK(few.size() == 1 && covered(ell, few));
      // a wall's cells after carving (jagged lumps out of it, so not a box): within budget, all covered
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}));
      SplitMix64 rng(5);
      for (int i = 0; i < 40; i++) wall.carve(jaggedLump(V3(rng.range(-3, 3), rng.range(0, 3), 0.3f), 0.3f, rng.next()));
      const auto wallParts = coarseParts(wall.getCells());
      std::printf("   a carved wall's %zu cells: %zu parts\n", wall.getCells().size(), wallParts.size());
      CHECK(wallParts.size() <= 8 && covered(wall.getCells(), wallParts));
   }
   {  // what's worked out after each carve (only about what changed) is as if worked out afresh: the same joints, the
      // same surface; through cuts, merges, crumbling, its smallest crumbled for the budget, and pieces taken
      DestructibleSolid3D::Limits limits{60};
      limits.crumbleSmallest = true;
      limits.up = {0, 1, 0};
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}), limits);
      SplitMix64 rng(21);
      bool same = true;
      int checked = 0;
      const auto surfaceArea = [](const DestructibleSolid3D& s){
         double a = 0;
         for (const auto& t : s.getSurface()) a += (t.triangle.b - t.triangle.a).cross(t.triangle.c - t.triangle.a).magnitude() * 0.5;
         return a;
      };
      for (int i = 0; i < 120 && !wall.empty(); i++) {
         const V3 at(rng.range(-3, 3), rng.range(0, 3), 0.3f);
         if (i % 3 == 2) wall.carve(ConvexPolyhedron::box(at, {rng.range(0.3f, 2.f), 0.015f, 0.4f})); //(a kerf right through)
         else wall.carve(jaggedLump(at, 0.3f, rng.next()));
         if (i % 10 == 9) {
            auto parts = wall.components();
            if (parts.size() > 1) wall.take(parts.back());
         }
         const auto alike = [&surfaceArea](const DestructibleSolid3D& p, const DestructibleSolid3D& q, const V3& moved){
            const auto& a = p.getJoints();
            const auto& b = q.getJoints();
            bool ok = a.size() == b.size() && p.getSurface().size() == q.getSurface().size() && std::abs(surfaceArea(p) - surfaceArea(q)) < 1e-4 * (1 + surfaceArea(q));
            for (size_t k = 0; ok && k < a.size(); k++) {
               ok = a[k].size() == b[k].size();
               for (size_t m = 0; ok && m < a[k].size(); m++) {
                  ok = a[k][m].cell == b[k][m].cell && std::abs(a[k][m].area - b[k][m].area) < 1e-5f + 1e-3f * b[k][m].area
                    && (a[k][m].at + moved - b[k][m].at).magnitude() < 1e-3f;
               }
            }
            return ok;
         };
         const DestructibleSolid3D fresh(wall.getCells(), wall.getMadeFaces(), limits); //(no cracks: carving makes none)
         bool ok = alike(wall, fresh, {});
         if (i % 5 == 4) {
            // some of it as a solid of its own: a piece of it (the last), and half of it (cut through its cells' joints)
            const auto partAlike = [&](const std::vector<size_t>& cells){
               std::vector<ConvexPolyhedron> of;
               for (size_t c : cells) of.push_back(wall.getCells()[c]);
               return alike(wall.part(cells, {}), DestructibleSolid3D(of, wall.getMadeFaces(), limits), {});
            };
            std::vector<size_t> half;
            for (size_t c = 0; c < wall.getCells().size(); c++) if (wall.getCells()[c].bounds().center().x < 0) half.push_back(c);
            ok &= partAlike(wall.components().back()) && partAlike(half);
         }
         if (i % 10 == 0) {
            // moved (as a piece is into its body's frame): what's worked out moves with it, as if worked out afresh there
            const V3 by(1.5f, -2.25f, 0.75f);
            const DestructibleSolid3D moved = wall.transformed(Mat3(), by);
            ok &= alike(fresh.transformed(Mat3(), by), DestructibleSolid3D(moved.getCells(), moved.getMadeFaces(), limits), {});
         }
         if (!ok) std::printf("   carve %d: worked out after it, not as afresh (%zu cells)\n", i, wall.getCells().size());
         same &= ok;
         checked++;
      }
      std::printf("   %d carves, each worked out as afresh: %s\n", checked, same ? "yes" : "no");
      CHECK(same && checked > 50);
   }
   {  // ...or, crumbling its smallest: it keeps within the budget, standing
      DestructibleSolid3D::Limits limits{12};
      limits.crumbleSmallest = true;
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {3, 1.5f, 0.3f}), limits);
      SplitMix64 rng(9);
      size_t trimmed = 0;
      bool collapsed = false;
      for (int i = 0; i < 60; i++) {
         const V3 at(rng.range(-3, 3), rng.range(0, 3), 0.3f);
         if (auto done = wall.carve(jaggedLump(at, 0.3f, rng.next()))) {
            collapsed |= done->collapsed;
            trimmed += done->trimmed;
         }
         CHECK(wall.getCells().size() <= 12);
      }
      CHECK(!collapsed && trimmed > 0 && !wall.empty());
   }
   {  // ...the smallest about the carve: a long wall cut up at one end, then the other; once that's cut up too, what's
      // trimmed is all at that end, and small cells the first left are still there
      DestructibleSolid3D::Limits limits{120};
      limits.crumbleSmallest = true;
      DestructibleSolid3D wall(ConvexPolyhedron::box({0, 1.5f, 0}, {4, 1.5f, 0.3f}), limits);
      SplitMix64 rng(21);
      for (int i = 0; i < 25; i++) (void)wall.carve(jaggedLump(V3(rng.range(-4, -2.5f), rng.range(0, 3), 0.3f), 0.3f, rng.next()));
      const auto leftSmall = [&wall](){
         size_t n = 0;
         for (const auto& c : wall.getCells()) n += c.bounds().center().x < -1.5f && c.volume() < 0.02f;
         return n;
      };
      size_t before = 0, trimmed = 0;
      bool near = true;
      for (int i = 0; i < 60; i++) {
         const V3 at(rng.range(2.5f, 4), rng.range(0, 3), 0.3f);
         const auto done = wall.carve(jaggedLump(at, 0.3f, rng.next()));
         if (done && i >= 30) {
            trimmed += done->trimmed;
            for (size_t k = done->crumbled.size() - done->trimmed; k < done->crumbled.size(); k++) near &= done->crumbled[k].bounds().center().x > 0.5f;
         }
         CHECK(wall.getCells().size() <= 120);
         if (i == 29) before = leftSmall();
      }
      std::printf("   trimmed at the far end %zu (all of them: %s), small cells left at the first %zu of %zu\n", trimmed, near ? "yes" : "no", leftSmall(), before);
      CHECK(trimmed > 0 && near && before > 0 && leftSmall() == before);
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
      // joined one way (a pipe on a wall): the wall holds the pipe; the pipe, held or not, doesn't hold the wall
      const auto joined = [&](const CellJoin& j){return heldUp({&base, &perched}, {ground}, {}, {}, {j})[1];};
      CHECK(all(joined({0, 0, 1, 0, true}), 1));
      CHECK(all(joined({1, 0, 0, 0, true}), 0));
      CHECK(all(joined({1, 0, 0, 0}), 1));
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
   {  // stress: a 60 cm wooden panel (10 cm thick, 21.6 kg) hanging from a wall by a strand at its top corner: a strand
      // 6 mm high is bent past wood's strength (30 MPa) and overloaded, one 4 cm high holds it; cracked, the panel's
      // apart from the wall, and stays apart when the wall's carved after, and moved
      auto hanging = [](float strand){
         const float t = 0.05f;
         std::vector<ConvexPolyhedron> cells{
            ConvexPolyhedron::box({0.5075f, 0, 0}, {0.4925f, 1, t}),                    //the wall, x 0.015 to 1
            ConvexPolyhedron::box({0.0075f, 0.6f - strand / 2, 0}, {0.0075f, strand / 2, t}), //the strand, x 0 to 0.015
            ConvexPolyhedron::box({-0.3f, 0.3f, 0}, {0.3f, 0.3f, t})};                  //the panel, x -0.6 to 0
         DestructibleSolid3D::Limits limits;
         limits.minThickness = 0.001f;
         return DestructibleSolid3D(cells, {}, limits);
      };
      const Strength wood{30e6f, 30e6f, 8e6f};
      DestructibleSolid3D thin = hanging(0.006f), thick = hanging(0.04f);
      CHECK(thin.components().size() == 1 && thin.getJoints()[2].size() == 1 && near(thin.getJoints()[2][0].area, 0.0006f, 1e-6f));
      const StressResult thinStress = stress(thin, {1, 0, 0}, 600, wood), thickStress = stress(thick, {1, 0, 0}, 600, wood);
      std::printf("   a panel on a strand: 6 mm, %.1f of its strength; 4 cm, %.2f\n", thinStress.worst, thickStress.worst);
      CHECK(!thinStress.overloaded.empty() && thinStress.worst > 1);
      CHECK(thickStress.overloaded.empty() && thickStress.worst < 0.5f);
      // (bent about its thin way: as a 6 mm by 10 cm bar, its section modulus 6e-7 m3)
      const CellJoint& joint = thin.getJoints()[2][0];
      CHECK(near(joint.secondMoment({0, 0, 1}), 0.1f * 0.006f * 0.006f * 0.006f / 12, 1e-10f));
      CHECK(near(joint.secondMoment({0, 1, 0}), 0.006f * 0.1f * 0.1f * 0.1f / 12, 1e-8f));
      // cracked: apart, and kept apart
      CHECK(thin.crack(2, 1) && thin.components().size() == 2 && thin.getCracks().size() == 1);
      CHECK(!thin.crack(2, 1));
      thin.carve(ConvexPolyhedron::box({0.8f, -0.5f, 0}, {0.05f, 0.05f, 0.2f}));
      CHECK(thin.components().size() == 2);
      CHECK(thin.transformed(Mat3(), {3, 0, 0}).components().size() == 2);
      std::vector<char> wall;
      for (const auto& cell : thin.getCells()) wall.push_back(cell.bounds().lo.x > 0.01f);
      CHECK(stress(thin, wall, 600, wood).overloaded.empty()); //(the panel's carried by nothing: it falls)
   }
   {  // stress: a cubic metre of concrete (2.4 t) on a column: 2 cm square, crushed (59 MPa, over 40); 10 cm, not
      auto standing = [](float side){
         std::vector<ConvexPolyhedron> cells{
            ConvexPolyhedron::box({0, 0.5f, 0}, {side / 2, 0.5f, side / 2}),
            ConvexPolyhedron::box({0, 1.5f, 0}, {0.5f, 0.5f, 0.5f})};
         return DestructibleSolid3D(cells, {}, DestructibleSolid3D::Limits{});
      };
      const Strength concrete{20e6f, 40e6f, 10e6f};
      const StressResult narrow = stress(standing(0.02f), {1, 0}, 2400, concrete), wide = stress(standing(0.1f), {1, 0}, 2400, concrete);
      std::printf("   a cube on a column: 2 cm, %.2f of its strength; 10 cm, %.2f\n", narrow.worst, wide.worst);
      CHECK(narrow.overloaded.size() == 1 && near(narrow.worst, 2400 * 9.81f / 0.0004f / 40e6f, 0.05f));
      CHECK(wide.overloaded.empty());
   }
   {  // stress through a cell: a panel (60 cm, 10 cm thick, concrete: 86 kg) hung on the side of a strip 1.5 cm wide whose top is
      // held between two blocks either side (the strand's inside the strip, not a joint): the strip's own section
      // between is overloaded, and cracked through there, the panel and the strip's foot come apart from the rest
      const float t = 0.05f;
      std::vector<ConvexPolyhedron> cells{
         ConvexPolyhedron::box({-0.5f, 1.25f, 0}, {0.5f, 0.25f, t}),          //held, left of the strip's top
         ConvexPolyhedron::box({0.5075f, 1.25f, 0}, {0.4925f, 0.25f, t}),     //held, right of it
         ConvexPolyhedron::box({0.0075f, 0.75f, 0}, {0.0075f, 0.75f, t}),     //the strip, 0 to 1.5 m up
         ConvexPolyhedron::box({0.315f, 0.3f, 0}, {0.3f, 0.3f, t})};          //the panel, on its side, low
      DestructibleSolid3D::Limits limits;
      limits.minThickness = 0.001f;
      DestructibleSolid3D solid(cells, {}, limits);
      const StressResult r = stress(solid, {1, 1, 0, 0}, 2400, Strength{});
      std::printf("   a panel on a strip: %zu overloaded, worst %.1f\n", r.overloaded.size(), r.worst);
      CHECK(r.overloaded.size() == 1 && r.overloaded[0].within && r.overloaded[0].a == 2);
      if (!r.overloaded.empty()) {
         CHECK(r.overloaded[0].section.normal.y > 0.9f && r.overloaded[0].section.offset > 0.5f && r.overloaded[0].section.offset < 1.0f);
         CHECK(solid.crackThrough(2, r.overloaded[0].section) && solid.getCells().size() == 5 && solid.components().size() == 2);
      }
      CHECK(!solid.crackThrough(2, {{0, 1, 0}, 5}));
      // (the strip, as strong as steel plate, holds)
      DestructibleSolid3D whole(cells, {}, limits);
      CHECK(stress(whole, {1, 1, 0, 0}, 2400, Strength{600e6f, 600e6f, 350e6f}).overloaded.empty());
   }
   {  // stress cut by distance: a concrete wall 2.4 m deep, 40 cm thick, standing out 5 m from a block that holds it, in
      // a grid of 50 cm cells: it carries itself across its whole depth (0.7 MPa where it's held), nothing overloaded
      std::vector<ConvexPolyhedron> cells;
      std::vector<char> held;
      cells.push_back(ConvexPolyhedron::box({0.5f, 1.2f, 0}, {0.5f, 1.2f, 0.2f}));
      held.push_back(1);
      for (int x = 0; x < 10; x++) for (int y = 0; y < 6; y++) {
         cells.push_back(ConvexPolyhedron::box({-0.25f - 0.5f * (float)x, 0.2f + 0.4f * (float)y, 0}, {0.25f, 0.2f, 0.2f}));
         held.push_back(0);
      }
      DestructibleSolid3D wall(cells, {}, DestructibleSolid3D::Limits{});
      const StressResult r = stress(wall, held, 2400, Strength{});
      std::printf("   a wall standing out 5 m: %.3f of its strength\n", r.worst);
      CHECK(r.overloaded.empty() && r.worst > 0.01f && r.worst < 0.1f);
   }
   {  // what a seed gives, to the bit, whatever the compiler (it depended on the order arguments were evaluated in)
      uint64_t hash = 1469598103934665603ull;
      const auto add = [&](const V3& v){for (const float f : {v.x, v.y, v.z}) hash = (hash ^ std::bit_cast<uint32_t>(f)) * 1099511628211ull;};
      SplitMix64 rng(42);
      for (int i = 0; i < 1000; i++) add(rng.direction());
      CHECK(hash == 0x946d250b4db323c9ull);
      for (const ConvexPolyhedron& p : fracture({ConvexPolyhedron::box({1, 2, 3}, {0.3f, 0.2f, 0.1f})}, 7, 12, 1e-6f)) add(p.centroid());
      CHECK(hash == 0x793ba1652b3cbd70ull);
   }
   return UnitTest::result();
}
