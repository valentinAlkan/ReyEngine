// 3D physics without raylib: the geometry, the tree (against looking at everything), and the world's queries.
#include <random>
#include "PhysicsWorld3D.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "the physics must not include raylib"
#endif

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   bool nearV(const V3& a, const V3& b, float eps = 1e-4f){return (a - b).magnitude() <= eps;}
   std::mt19937 rng(42);
   float uniform(float lo, float hi){return std::uniform_real_distribution<float>(lo, hi)(rng);}
   V3 randomPoint(float extent){return {uniform(-extent, extent), uniform(-extent, extent), uniform(-extent, extent)};}
   Triangle randomTriangle(float extent, float size){
      const V3 c = randomPoint(extent);
      return {c + randomPoint(size), c + randomPoint(size), c + randomPoint(size)};
   }
}

int main(){
   {  // a raycast just after a change (looking at every collider's box, not the tree of them: see SCANS_BEFORE_REBUILD)
      // meets the same as one after the tree's made again: the nearest, ties to the lower triangle
      auto boxAt = [](const V3& c, float s){return boxTriangles(c - V3(s, s, s), c + V3(s, s, s));};
      PhysicsWorld3D scanned, rebuilt;
      std::mt19937 place(11);
      std::uniform_real_distribution<float> at(-6, 6);
      std::vector<ColliderId> ids;
      for (int i = 0; i < 300; i++) {
         // on a grid half the time, so faces of neighbours lie in one plane (ties)
         const V3 c = i % 2 ? V3(std::round(at(place)), std::round(at(place)), std::round(at(place))) : V3(at(place), at(place), at(place));
         const auto box = boxAt(c, 0.5f);
         const std::vector<Triangle> triangles(box.begin(), box.end());
         ids.push_back(scanned.addStaticMesh(triangles, i % 5 ? 1u : 2u, (uint64_t)i));
         rebuilt.addStaticMesh(triangles, i % 5 ? 1u : 2u, (uint64_t)i);
      }
      bool same = true;
      int hits = 0;
      for (int k = 0; k < 400; k++) {
         if (k % 3 == 0) { //(changed: a collider moved, in both)
            const size_t which = (size_t)k % ids.size();
            const auto box = boxAt(V3(at(place), at(place), at(place)), 0.4f);
            const std::vector<Triangle> triangles(box.begin(), box.end());
            CHECK(scanned.replaceStaticMesh(ids[which], triangles));
            CHECK(rebuilt.replaceStaticMesh(ids[which], triangles));
            (void)rebuilt.bounds(); //(its tree made again)
         }
         const V3 from(at(place) * 2, at(place) * 2, at(place) * 2);
         const V3 way = (V3(at(place), at(place), at(place)) - from).normalize().value_or(V3(0, -1, 0));
         const uint32_t mask = k % 4 ? ALL_LAYERS : 1u;
         const auto a = scanned.raycast(from, way, 30, mask), b = rebuilt.raycast(from, way, 30, mask);
         same = same && a.has_value() == b.has_value();
         if (a && b) {
            hits++;
            same = same && a->distance == b->distance && a->triangle == b->triangle && a->collider == b->collider && a->tag == b->tag && a->point == b->point;
         }
      }
      CHECK(same);
      CHECK(hits > 200);
   }
   {  // colliders added, replaced and taken out: the world answers as one made afresh of the same, in the same order
      // (each collider's own tree, under a tree of them: only that's made again as one changes)
      auto boxAt = [](float x, float y, float z, float s){return Aabb{{x - s, y - s, z - s}, {x + s, y + s, z + s}};};
      auto trianglesOf = [](const Aabb& b){
         PhysicsWorld3D w;
         w.addStaticBox(b);
         std::vector<Triangle> out;
         for (uint32_t i = 0; i < w.triangleCount(); i++) out.push_back(w.triangle(i));
         return out;
      };
      PhysicsWorld3D changed;
      std::vector<ColliderId> ids;
      for (int i = 0; i < 12; i++) ids.push_back(changed.addStaticMesh(trianglesOf(boxAt((float)(i % 4) * 3, 0, (float)(i / 4) * 3, 1)), i % 3 == 0 ? 2u : 1u, (uint64_t)i));
      std::vector<Triangle> ground{{{-10, -1, -10}, {-10, -1, 20}, {20, -1, 20}}, {{-10, -1, -10}, {20, -1, 20}, {20, -1, -10}}};
      const ColliderId groundId = changed.addStaticMesh(ground, 1, 99);
      CHECK(changed.raycast({0, 5, 0}, {0, -1, 0}, 10).has_value()); //(its trees made)
      CHECK(changed.replaceStaticMesh(ids[5], trianglesOf(boxAt(4, 2, 4, 0.5f))));
      CHECK(changed.remove(ids[2]));
      CHECK(changed.replaceStaticMesh(ids[0], trianglesOf(boxAt(0, 0, 0, 0.6f))));
      // afresh: the same, in the order the changed world has them (those replaced, last)
      PhysicsWorld3D fresh;
      for (int i : {1, 3, 4, 6, 7, 8, 9, 10, 11}) fresh.addStaticMesh(trianglesOf(boxAt((float)(i % 4) * 3, 0, (float)(i / 4) * 3, 1)), i % 3 == 0 ? 2u : 1u, (uint64_t)i);
      fresh.addStaticMesh(ground, 1, 99);
      fresh.addStaticMesh(trianglesOf(boxAt(4, 2, 4, 0.5f)), 1, 5);
      fresh.addStaticMesh(trianglesOf(boxAt(0, 0, 0, 0.6f)), 2, 0);
      CHECK(changed.triangleCount() == fresh.triangleCount() && changed.colliderCount() == fresh.colliderCount());
      bool same = true;
      for (uint32_t i = 0; i < changed.triangleCount(); i++) {
         const Triangle& a = changed.triangle(i);
         const Triangle& b = fresh.triangle(i);
         same = same && a.a == b.a && a.b == b.b && a.c == b.c && changed.tagOf(i) == fresh.tagOf(i) && changed.activeEdges(i) == fresh.activeEdges(i);
      }
      CHECK(same);
      std::mt19937 rng(7);
      std::uniform_real_distribution<float> u(-2, 12);
      int hits = 0;
      for (int k = 0; k < 400; k++) {
         const V3 from(u(rng), u(rng) * 0.5f + 3, u(rng)), to(u(rng), -1.5f, u(rng));
         const uint32_t mask = k % 4 == 0 ? 2u : k % 4 == 1 ? 1u : ALL_LAYERS;
         const auto a = changed.raycast(from, to - from, 1, mask), b = fresh.raycast(from, to - from, 1, mask);
         same = same && a.has_value() == b.has_value() && (!a || (a->distance == b->distance && a->triangle == b->triangle && a->tag == b->tag));
         hits += a.has_value();
         std::vector<uint32_t> inA, inB;
         const Aabb box = boxAt(from.x, from.y - 3, from.z, 1.5f);
         changed.trianglesIn(box, inA, mask);
         fresh.trianglesIn(box, inB, mask);
         same = same && inA == inB;
         const Capsule cap{{from.x, 0, from.z}, {from.x, 1, from.z}, 0.8f};
         const auto ca = changed.contacts(cap, mask), cb = fresh.contacts(cap, mask);
         same = same && ca.size() == cb.size();
         for (size_t i = 0; same && i < ca.size(); i++) same = ca[i].tag == cb[i].tag && ca[i].depth == cb[i].depth;
      }
      CHECK(same && hits > 100);
      CHECK(changed.raycast({4, 5, 4}, {0, -1, 0}, 10)->tag == 5); //(the box put higher, met)
      CHECK(changed.raycast({6, 5, 0}, {0, -1, 0}, 10)->tag == 99); //(the one taken out, not: the ground)
      (void)groundId;
   }
   const Triangle tri{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
   {  // the nearest point on a triangle, from each kind of region
      CHECK(nearV(closestPointOnTriangle({0.2f, 5, 0.2f}, tri), {0.2f, 0, 0.2f})); //over the face
      CHECK(nearV(closestPointOnTriangle({-1, 0, -1}, tri), {0, 0, 0}));            //past a corner
      CHECK(nearV(closestPointOnTriangle({0.5f, 0, -1}, tri), {0.5f, 0, 0}));       //past an edge
      CHECK(nearV(closestPointOnTriangle({1, 0, 1}, tri), {0.5f, 0, 0.5f}));        //past the long edge
      // against brute force: no point of the triangle (sampled) is nearer
      bool ok = true;
      for (int i = 0; i < 200; i++) {
         const Triangle t = randomTriangle(2, 1);
         const V3 p = randomPoint(3);
         const float best = (closestPointOnTriangle(p, t) - p).magnitude();
         for (int u = 0; u <= 20; u++) for (int v = 0; u + v <= 20; v++) {
            const V3 sample = t.a + (t.b - t.a) * (u / 20.f) + (t.c - t.a) * (v / 20.f);
            if ((sample - p).magnitude() < best - 1e-4f) ok = false;
         }
      }
      CHECK(ok);
   }
   {  // segments
      auto pair = closestPointsSegmentSegment({-1, 0, 0}, {1, 0, 0}, {0, -1, 1}, {0, 1, 1});
      CHECK(nearV(pair.onFirst, {0, 0, 0}) && nearV(pair.onSecond, {0, 0, 1}) && near(pair.distanceSquared, 1));
      auto parallel = closestPointsSegmentSegment({0, 0, 0}, {1, 0, 0}, {0, 2, 0}, {1, 2, 0});
      CHECK(near(parallel.distanceSquared, 4));
      auto point = closestPointsSegmentSegment({0, 0, 0}, {0, 0, 0}, {-1, 1, 0}, {1, 1, 0});
      CHECK(nearV(point.onSecond, {0, 1, 0}));
      CHECK(nearV(closestPointOnSegment({5, 5, 0}, {0, 0, 0}, {1, 0, 0}), {1, 0, 0}));
   }
   {  // a segment and a triangle: crossing, beside it, and past an edge
      auto crossing = closestPointsSegmentTriangle({0.2f, -1, 0.2f}, {0.2f, 1, 0.2f}, tri);
      CHECK(crossing.distanceSquared == 0 && nearV(crossing.onTriangle, {0.2f, 0, 0.2f}));
      auto above = closestPointsSegmentTriangle({0.2f, 1, 0.2f}, {0.2f, 3, 0.2f}, tri);
      CHECK(near(above.distanceSquared, 1));
      auto pastEdge = closestPointsSegmentTriangle({0.5f, 1, -1}, {0.5f, -1, -1}, tri); //upright, beside the z=0 edge
      CHECK(near(pastEdge.distanceSquared, 1) && nearV(pastEdge.onTriangle, {0.5f, 0, 0}));
   }
   {  // rays and triangles, from both sides
      CHECK(rayTriangle({0.2f, 5, 0.2f}, {0, -1, 0}, tri, 100) && near(*rayTriangle({0.2f, 5, 0.2f}, {0, -1, 0}, tri, 100), 5));
      CHECK(rayTriangle({0.2f, -5, 0.2f}, {0, 1, 0}, tri, 100).has_value());
      CHECK(!rayTriangle({0.2f, 5, 0.2f}, {0, 1, 0}, tri, 100));  //away from it
      CHECK(!rayTriangle({2, 5, 2}, {0, -1, 0}, tri, 100));       //beside it
      CHECK(!rayTriangle({0.2f, 5, 0.2f}, {0, -1, 0}, tri, 4));   //short of it
   }
   {  // a capsule against a triangle: resting on it, through it, and clear of it
      Capsule standing{{0.2f, 0.3f, 0.2f}, {0.2f, 1.5f, 0.2f}, 0.4f};
      auto contact = capsuleTriangleContact(standing, tri);
      CHECK(contact && near(contact->depth, 0.1f) && nearV(contact->normal, {0, 1, 0}));
      Capsule through{{0.2f, -0.5f, 0.2f}, {0.2f, 1, 0.2f}, 0.4f};
      contact = capsuleTriangleContact(through, tri);
      CHECK(contact && nearV(contact->normal, {0, 1, 0}) && near(contact->depth, 0.9f)); //out the way its middle is
      CHECK(!capsuleTriangleContact(standing.moved({0, 1, 0}), tri));
   }
   {  // a box's triangles face out, and cover it
      auto triangles = boxTriangles({-1, -2, -3}, {1, 2, 3});
      bool out = true;
      float area = 0;
      for (auto& t : triangles) {
         if (t.normal().dot(t.centroid()) <= 0) out = false;
         area += (t.b - t.a).cross(t.c - t.a).magnitude() / 2;
      }
      CHECK(out);
      CHECK(near(area, 2 * (2 * 4 + 4 * 6 + 2 * 6), 1e-3));
   }
   {  // the tree finds just what looking at everything finds, boxes and rays
      std::vector<Triangle> triangles;
      std::vector<Aabb> boxes;
      for (int i = 0; i < 2000; i++) {triangles.push_back(randomTriangle(50, 2)); boxes.push_back(triangles.back().bounds());}
      Bvh3D tree(boxes);
      bool same = true;
      for (int q = 0; q < 200; q++) {
         const V3 c = randomPoint(50);
         const Aabb box(c - V3(3, 3, 3), c + V3(3, 3, 3));
         std::vector<uint32_t> found, expected;
         tree.query(box, [&found](uint32_t i){found.push_back(i);});
         for (uint32_t i = 0; i < boxes.size(); i++) if (boxes[i].overlaps(box)) expected.push_back(i);
         std::sort(found.begin(), found.end());
         if (found != expected) same = false;
      }
      CHECK(same);
      int hits = 0;
      bool sameRays = true;
      for (int q = 0; q < 300; q++) {
         const V3 origin = randomPoint(60);
         const V3 direction = *randomPoint(1).normalize();
         std::optional<float> expected;
         for (auto& t : triangles) if (auto d = rayTriangle(origin, direction, t, 200)) expected = std::min(expected.value_or(*d), *d);
         auto found = tree.raycast(origin, direction, 200, [&](uint32_t i, float maxT){return rayTriangle(origin, direction, triangles[i], maxT);});
         if (found.has_value() != expected.has_value() || (found && !near(*found, *expected))) sameRays = false;
         if (expected) hits++;
      }
      CHECK(sameRays);
      CHECK(hits > 20);
   }
   {  // the world: rays hit the nearest box, with its tag, from the right side; layers and masks; taking colliders out
      PhysicsWorld3D world;
      const auto floor = world.addStaticBox(Aabb({-50, -1, -50}, {50, 0, 50}), DEFAULT_LAYER, 100);
      const auto crate = world.addStaticBox(Aabb({-1, 0, -11}, {1, 2, -9}), DEFAULT_LAYER, 200);
      const auto glass = world.addStaticBox(Aabb({-1, 0, -6}, {1, 2, -5}), 2, 300); //only on layer 2
      CHECK(world.colliderCount() == 3 && world.triangleCount() == 36);
      auto hit = world.raycast({0, 1, 0}, {0, 0, -1}, 100);
      CHECK(hit && hit->collider == glass && hit->tag == 300 && near(hit->distance, 5) && nearV(hit->normal, {0, 0, 1}));
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 100, DEFAULT_LAYER); //through the glass
      CHECK(hit && hit->collider == crate && near(hit->distance, 9) && nearV(hit->point, {0, 1, -9}));
      hit = world.raycast({0, 5, 0}, {0, -1, 0}, 100);
      CHECK(hit && hit->collider == floor && near(hit->distance, 5) && nearV(hit->normal, {0, 1, 0}));
      CHECK(!world.raycast({0, 5, 0}, {0, 1, 0}, 100));
      CHECK(!world.raycast({0, 5, 0}, {0, -1, 0}, 4)); //not that far
      CHECK(world.remove(glass) && !world.contains(glass) && !world.remove(glass));
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 100);
      CHECK(hit && hit->collider == crate && hit->tag == 200);
      hit = world.raycast({0, 5, 0}, {0, -1, 0}, 100);
      CHECK(hit && hit->collider == floor && hit->tag == 100); //(the triangles after the one taken out still know theirs)
      // a capsule on the floor touches it; one in the crate's corner touches both
      auto contacts = world.contacts({{0, 0.39f, 0}, {0, 1.4f, 0}, 0.4f});
      CHECK(contacts.size() >= 1 && contacts[0].collider == floor && nearV(contacts[0].normal, {0, 1, 0}));
      CHECK(!world.overlaps({{0, 0.41f, 0}, {0, 1.4f, 0}, 0.4f}));
      contacts = world.contacts({{1.2f, 0.39f, -8.8f}, {1.2f, 1.4f, -8.8f}, 0.4f});
      bool floorToo = false, crateToo = false;
      for (auto& c : contacts) {floorToo |= c.collider == floor; crateToo |= c.collider == crate;}
      CHECK(floorToo && crateToo);
      // a turned box
      const float s = std::sqrt(0.5f);
      const auto turned = world.addStaticBox({20, 1, 0}, {1, 1, 1}, {V3(s, 0, s), V3(0, 1, 0), V3(-s, 0, s)});
      hit = world.raycast({10, 1, 0.1f}, {1, 0, 0}, 100); //(off the corner a little: at 45 degrees, its face is 0.1 further)
      CHECK(hit && hit->collider == turned && near(hit->distance, 10 - std::sqrt(2.f) + 0.1f, 1e-3));
      world.clear();
      CHECK(!world.raycast({0, 5, 0}, {0, -1, 0}, 100));
   }
   {  // the same questions, the same answers, every time
      PhysicsWorld3D a, b;
      for (int i = 0; i < 300; i++) {
         const Triangle t = randomTriangle(20, 2);
         a.addStaticMesh({t});
         b.addStaticMesh({t});
      }
      bool same = true;
      for (int q = 0; q < 100; q++) {
         const V3 o = randomPoint(25), d = *randomPoint(1).normalize();
         auto ha = a.raycast(o, d, 100), hb = b.raycast(o, d, 100);
         if (ha.has_value() != hb.has_value() || (ha && (ha->triangle != hb->triangle || ha->distance != hb->distance))) same = false;
      }
      CHECK(same);
   }
   {  // a ray against a capsule: its side, its ends, a miss, and from inside
      const Capsule c{{0, 0, 0}, {0, 2, 0}, 0.5f};
      auto side = rayCapsule({-5, 1, 0}, {1, 0, 0}, c, 100);
      CHECK(side && near(side->t, 4.5f) && nearV(side->normal, {-1, 0, 0}));
      auto top = rayCapsule({0, 10, 0}, {0, -1, 0}, c, 100);
      CHECK(top && near(top->t, 7.5f) && nearV(top->normal, {0, 1, 0}));
      auto slant = rayCapsule({-5, 2.3f, 0}, {1, 0, 0}, c, 100); //over the side, into the top's round
      CHECK(slant && near(slant->t, 5 - std::sqrt(0.25f - 0.09f)) && slant->normal.y > 0.5f);
      CHECK(!rayCapsule({-5, 1, 0}, {1, 0, 0}, c, 4)); //too short
      CHECK(!rayCapsule({-5, 1, 0.6f}, {1, 0, 0}, c, 100)); //passes by
      CHECK(!rayCapsule({-5, 1, 0}, {-1, 0, 0}, c, 100)); //away from it
      auto inside = rayCapsule({0, 1, 0.1f}, {1, 0, 0}, c, 100);
      CHECK(inside && inside->t == 0 && nearV(inside->normal, {-1, 0, 0}));
      auto longer = rayCapsule({-5, 1, 0}, {2, 0, 0}, c, 100); //t is in lengths of the direction
      CHECK(longer && near(longer->t, 2.25f));
   }
   {  // a ray against a turned box: which face, and its normal
      const float s = std::sqrt(0.5f);
      const Obb box{{0, 0, 0}, {1, 1, 1}, {V3(s, s, 0), V3(-s, s, 0), V3(0, 0, 1)}}; //turned 45 degrees about z
      auto hit = rayObb({-5, 0, 0}, {1, 0, 0}, box, 100);
      CHECK(hit && near(hit->t, 5 - std::sqrt(2.f)) && hit->normal.x < -0.7f);
      auto face = rayObb({0, 0, 5}, {0, 0, -1}, box, 100);
      CHECK(face && near(face->t, 4) && nearV(face->normal, {0, 0, 1}));
      CHECK(!rayObb({-5, 1.5f, 0}, {1, 0, 0}, box, 100));
      const Aabb b = box.bounds();
      CHECK(near(b.hi.x, std::sqrt(2.f)) && near(b.lo.y, -std::sqrt(2.f)) && near(b.hi.z, 1));
   }
   {  // shapes in the world: the nearer of a wall and a shape wins, they move, masks and tags, and removing them
      PhysicsWorld3D world;
      world.addStaticBox(Aabb({-5, 0, -10}, {5, 3, -9}), 1, 100);                 //a wall at z = -9
      const auto zone = world.addShape(Capsule{{0, 0.5f, -5}, {0, 1.5f, -5}, 0.3f}, 2, 7);
      auto hit = world.raycast({0, 1, 0}, {0, 0, -1}, 50);
      CHECK(hit && hit->collider == zone && hit->tag == 7 && near(hit->distance, 4.7f) && hit->triangle == NO_TRIANGLE);
      CHECK(world.moveShape(zone, Capsule{{0, 0.5f, -12}, {0, 1.5f, -12}, 0.3f}));    //behind the wall now
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 50);
      CHECK(hit && hit->tag == 100 && near(hit->distance, 9));
      world.moveShape(zone, Capsule{{0, 0.5f, -5}, {0, 1.5f, -5}, 0.3f});
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 50, 1);                            //only layer 1: through it
      CHECK(hit && hit->tag == 100);
      const auto box = world.addShape(Obb{{0, 1, -3}, {0.2f, 0.2f, 0.2f}}, 2, 8);  //in front of the capsule
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 50);
      CHECK(hit && hit->collider == box && near(hit->distance, 2.8f) && nearV(hit->normal, {0, 0, 1}));
      CHECK(world.shapeCount() == 2 && world.contains(box) && world.remove(box) && !world.contains(box));
      hit = world.raycast({0, 1, 0}, {0, 0, -1}, 50);
      CHECK(hit && hit->collider == zone);
      CHECK(!world.overlaps(Capsule{{0, 0.5f, -5}, {0, 1.5f, -5}, 0.3f}, 1)); //shapes don't block characters (yet)
      CHECK(!world.moveShape(9999, Capsule{}));
   }
   {  // shapes: an equal distance goes to the one added first, every time
      PhysicsWorld3D world;
      const auto first = world.addShape(Capsule{{0, 0, -5}, {0, 0, -5}, 1}, 1, 1);
      world.addShape(Capsule{{0, 0, -5}, {0, 0, -5}, 1}, 1, 2);
      auto hit = world.raycast({0, 0, 0}, {0, 0, -1}, 50);
      CHECK(hit && hit->collider == first);
   }
   {  // moving meshes: posed anywhere, met by rays, capsule contacts and overlaps as a static copy posed so would be,
      // without counting as a change to the static world
      const auto cube = boxTriangles({-1, -0.5f, -2}, {1, 0.5f, 2});
      const float c = 0.8f, s = 0.6f; //(turned about y)
      MeshPose pose;
      pose.axes = {V3(c, 0, -s), V3(0, 1, 0), V3(s, 0, c)};
      pose.origin = {3, 1, -4};
      std::vector<Triangle> placed;
      for (const Triangle& t : cube) placed.push_back({pose.toWorld(t.a), pose.toWorld(t.b), pose.toWorld(t.c)});
      PhysicsWorld3D moving, still;
      moving.addStaticBox(Aabb({-20, -1, -20}, {20, 0, 20}));
      still.addStaticBox(Aabb({-20, -1, -20}, {20, 0, 20}));
      const uint64_t before = moving.staticRevision();
      const ColliderId mesh = moving.addMovingMesh({cube.begin(), cube.end()}, MeshPose{}, 4, 77);
      CHECK(moving.poseMovingMesh(mesh, pose));
      CHECK(moving.staticRevision() == before && moving.movingMeshCount() == 1);
      still.addStaticMesh(placed, 4, 77);
      bool same = true;
      for (int i = 0; i < 400; i++) {
         const V3 from = randomPoint(8) + V3(3, 3, -4), to = randomPoint(4) + V3(3, 1, -4);
         const V3 way = (to - from).normalize().value_or(V3(0, -1, 0));
         const auto a = moving.raycast(from, way, 30), b = still.raycast(from, way, 30);
         same = same && a.has_value() == b.has_value();
         if (a && b) same = same && near(a->distance, b->distance, 1e-4) && nearV(a->normal, b->normal, 1e-3f) && a->tag == b->tag;
         const Capsule cap{from * 0.3f + to * 0.7f, from * 0.3f + to * 0.7f + V3(0, 1, 0), 0.4f};
         same = same && moving.overlaps(cap) == still.overlaps(cap) && moving.overlaps(cap, 1) == still.overlaps(cap, 1);
         const auto ca = moving.contacts(cap), cb = still.contacts(cap);
         same = same && ca.size() == cb.size();
         if (ca.size() == cb.size()) {
            float da = 0, db = 0;
            for (const auto& x : ca) da += x.depth;
            for (const auto& x : cb) db += x.depth;
            same = same && near(da, db, 1e-3);
         }
      }
      CHECK(same);
      auto hit = moving.raycast({3, 10, -4}, {0, -1, 0}, 20);
      CHECK(hit && hit->collider == mesh && hit->tag == 77 && near(hit->point.y, 1.5f, 1e-4) && hit->triangle == NO_TRIANGLE);
      hit = moving.raycast({3, 10, -4}, {0, -1, 0}, 20, 1); //(not in the mask: the ground)
      CHECK(hit && hit->collider != mesh && near(hit->point.y, 0, 1e-4));
      // moved away, then given other triangles, then gone
      MeshPose away = pose;
      away.origin = {-10, 1, 10};
      CHECK(moving.poseMovingMesh(mesh, away));
      CHECK(!moving.overlaps(Capsule{{3, 0.5f, -4}, {3, 1.5f, -4}, 0.3f}, 4));
      CHECK(moving.overlaps(Capsule{{-10, 0.5f, 10}, {-10, 1.5f, 10}, 0.3f}, 4));
      const auto small = boxTriangles({-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f});
      CHECK(moving.replaceMovingMesh(mesh, {small.begin(), small.end()}));
      CHECK(!moving.overlaps(Capsule{{-10, 1.5f, 10.8f}, {-10, 2.5f, 10.8f}, 0.3f}, 4));
      CHECK(moving.staticRevision() == before && moving.contains(mesh));
      CHECK(moving.remove(mesh) && !moving.contains(mesh) && moving.movingMeshCount() == 0);
      CHECK(!moving.poseMovingMesh(mesh, pose));
   }
   return UnitTest::result();
}
