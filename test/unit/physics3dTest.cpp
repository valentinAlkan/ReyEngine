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
   return UnitTest::result();
}
