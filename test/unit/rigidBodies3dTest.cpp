// Rigid bodies: convex hulls' mass and where they touch, and the solver: coming to rest and sleeping, stacks standing,
// friction on slopes, bouncing, tipping, momentum, sliding over a tiled floor without catching, not going through the
// floor when fast, waking, and all of it the same every time.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <numbers>
#include "RigidBodies3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;
using UnitTest::near;

namespace {
   constexpr float DT = 1.f / 120;
   constexpr float PI = std::numbers::pi_v<float>;

   /// a flat floor at y 0, in tiles of size (two triangles each, sharing their corners), n by n about the origin
   std::vector<Triangle> tiledFloor(int n, float size, float y = 0){
      std::vector<Triangle> out;
      const float start = -n * size / 2;
      for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
         const float x = start + (float)i * size, z = start + (float)j * size;
         const V3 a(x, y, z), b(x, y, z + size), c(x + size, y, z + size), d(x + size, y, z);
         out.push_back({a, b, d});
         out.push_back({d, b, c});
      }
      return out;
   }
   /// a plane through the origin, tilted about z by an angle (rising towards -x), as two big triangles
   std::vector<Triangle> slope(float angle, float half = 20){
      const Mat3 r = Quat::axisAngle({0, 0, 1}, angle).matrix();
      const V3 a = r * V3(-half, 0, -half), b = r * V3(-half, 0, half), c = r * V3(half, 0, half), d = r * V3(half, 0, -half);
      return {{a, b, d}, {d, b, c}};
   }
   BodyDef boxAt(const V3& center, const V3& half, const Mat3& rotation = {}){
      BodyDef def;
      def.parts.push_back(ConvexHull3D::box(half).transformed(rotation, center));
      return def;
   }
   void run(RigidBodies3D& bodies, float seconds){
      for (int i = 0; i < (int)(seconds / DT + 0.5f); i++) bodies.step(DT);
   }
   bool finite(const RigidBody3D& b){
      return std::isfinite(b.position.x) && std::isfinite(b.position.y) && std::isfinite(b.position.z) && std::isfinite(b.orientation.w);
   }
   /// how far it's turned from how it started (radians)
   float tilt(const RigidBody3D& b){return std::acos(std::clamp((b.rotation.trace() - 1) / 2, -1.f, 1.f));}
   /// how tall it stands
   float height(const RigidBody3D& b){return b.bounds.hi.y - b.bounds.lo.y;}
}

int main(){
   {  // riding over low lips: a box sliding fast at a 5 cm step goes on over it if it rides over lips, is stopped if not;
      // a wall stops it either way
      auto slid = [](float ridesOver, float high){
         PhysicsWorld3D world;
         world.addStaticMesh(tiledFloor(20, 2));
         world.addStaticBox(Aabb({4, 0, -4}, {8, high, 4}));
         RigidBodies3D bodies(&world);
         BodyDef def = boxAt({0, 0.305f, 0}, {1, 0.3f, 0.5f});
         def.velocity = {15, 0, 0};
         def.friction = 0.1f;
         def.ridesOver = ridesOver;
         const BodyId id = bodies.add(def);
         run(bodies, 0.5f);
         CHECK(finite(*bodies.find(id)));
         return *bodies.find(id);
      };
      CHECK(slid(0, 0.05f).position.x < 4);
      const auto over = slid(0.15f, 0.05f);
      CHECK(over.position.x > 5 && over.velocity.x > 8 && over.position.y > 0.3f);
      CHECK(slid(0.15f, 1).position.x < 4);
   }
   {  // a box's mass: volume, middle, and second moment, as by hand
      const auto box = ConvexHull3D::box({1, 2, 3}, {5, -1, 2});
      CHECK(box.vertices.size() == 8 && box.faces.size() == 6 && box.edges.size() == 12);
      CHECK(near(box.volume(), 48, 1e-3));
      const V3 c = box.centroid();
      CHECK(near(c.x, 5, 1e-4) && near(c.y, -1, 1e-4) && near(c.z, 2, 1e-4));
      const Mat3 s = box.secondMoment(); //∫x² = V a²/3, for half sizes a
      CHECK(near(s.r0.x, 16, 1e-2) && near(s.r1.y, 64, 1e-2) && near(s.r2.z, 144, 5e-2));
      CHECK(near(s.r0.y, 0, 1e-2) && near(s.r0.z, 0, 1e-2) && near(s.r1.z, 0, 1e-2));
      for (const auto& e : box.edges) CHECK(e.left != e.right);
      for (const auto& f : box.faces) for (uint32_t v : f.vertices) CHECK(near(f.normal.dot(box.vertices[v]), f.offset, 1e-5));
      // turned, the same volume, and its moment turned with it
      const Mat3 r = Quat::axisAngle(V3(1, 2, 3).normalize().value(), 0.7f).matrix();
      const auto turned = box.transformed(r, {1, 1, 1});
      CHECK(near(turned.volume(), 48, 1e-2));
      const Mat3 expect = r * s * r.transposed(), got = turned.secondMoment();
      CHECK(near(got.r0.x, expect.r0.x, 0.1) && near(got.r1.z, expect.r1.z, 0.1) && near(got.r2.y, expect.r2.y, 0.1));
      // a tetrahedron's middle is its corners' average
      const V3 o(0, 0, 0), x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
      const auto tet = ConvexHull3D::fromPolygons({{o, y, x}, {o, x, z}, {o, z, y}, {x, y, z}});
      CHECK(tet.has_value() && tet->edges.size() == 6);
      CHECK(tet && near(tet->volume(), 1.0 / 6, 1e-5) && near(tet->centroid().x, 0.25, 1e-5));
      // flat, or not closed: no hull
      CHECK(!ConvexHull3D::fromPolygons({{o, x, y}, {o, y, x}}).has_value());
   }
   {  // rotations: the quaternion and its matrix agree, and turning steadily lands where it should
      const Quat q = Quat::axisAngle(V3(0.3f, -1, 0.5f).normalize().value(), 1.1f);
      const V3 p(0.4f, 2, -1.5f), a = q.rotate(p), b = q.matrix() * p;
      CHECK(near(a.x, b.x, 1e-5) && near(a.y, b.y, 1e-5) && near(a.z, b.z, 1e-5));
      Quat spun;
      for (int i = 0; i < 120; i++) spun = spun.integrated({0, PI / 2, 0}, DT);
      const V3 x = spun.rotate({1, 0, 0}); //a quarter turn about y: x goes to -z
      CHECK(near(x.x, 0, 1e-3) && near(x.z, -1, 1e-3));
      const auto inv = q.matrix().inverse();
      CHECK(inv && near((*inv * q.matrix()).r1.y, 1, 1e-5) && near((*inv).r0.y, q.matrix().r1.x, 1e-5));
   }
   {  // two boxes, one resting on the other: four points, the face's normal, their gap
      const auto a = ConvexHull3D::box({1, 0.5f, 1});
      const auto b = ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {0.2f, 1.01f, 0.1f});
      const auto m = collide(a, b, 0.02f);
      CHECK(m && m->count == 4 && near(m->normal.y, 1, 1e-5));
      if (m) for (uint32_t i = 0; i < m->count; i++) CHECK(near(m->points[i].separation, 0.01, 1e-4));
      // the other way round, the normal turns over
      const auto back = collide(b, a, 0.02f);
      CHECK(back && back->count == 4 && near(back->normal.y, -1, 1e-5));
      // too far apart: nothing; overlapping: negative
      CHECK(!collide(a, ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {0, 1.1f, 0}), 0.02f));
      const auto deep = collide(a, ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {0, 0.9f, 0}), 0.02f);
      CHECK(deep && deep->count == 4 && near(deep->points[0].separation, -0.1, 1e-4));
      // more than four (an octagon-ish prism on a box) cut to four, spread wide
      const auto prism = ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {0, 1, 0}).transformed(Quat::axisAngle({0, 1, 0}, PI / 8).matrix(), {0, 0, 0});
      const auto turned = collide(ConvexHull3D::box({0.5f, 0.5f, 0.5f}), prism, 0.02f);
      CHECK(turned && turned->count == 4);
   }
   {  // edge across edge: two boxes, each turned onto an edge, crossed: one point, between the edges
      const auto lower = ConvexHull3D::box({0.5f, 0.5f, 0.5f}).transformed(Quat::axisAngle({1, 0, 0}, PI / 4).matrix(), {});
      const float top = std::sqrt(0.5f);
      const auto upper = ConvexHull3D::box({0.5f, 0.5f, 0.5f}).transformed(Quat::axisAngle({0, 0, 1}, PI / 4).matrix(), {0, 2 * top + 0.01f, 0});
      const auto m = collide(lower, upper, 0.02f);
      CHECK(m && m->count == 1 && near(m->normal.y, 1, 1e-4));
      if (m) CHECK(near(m->points[0].separation, 0.01, 1e-4) && near(m->points[0].point.y, top + 0.005, 1e-3));
   }
   {  // a box on a triangle: from its front only
      const Triangle t{{-5, 0, -5}, {-5, 0, 5}, {5, 0, -5}};
      const auto box = ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {-1, 0.51f, -1});
      const auto m = collide(t, 7, box, 0.02f);
      CHECK(m && m->count == 4 && near(m->normal.y, 1, 1e-5) && near(m->points[0].separation, 0.01, 1e-4));
      CHECK(!collide(t, 7, ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {-1, -0.6f, -1}), 0.02f)); //(behind)
      CHECK(!collide(t, 7, ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {-1, 0.6f, -1}), 0.02f));  //(above)
   }
   {  // a tiled floor's seams aren't edges; a box's corners are
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(4, 1));
      int seams = 0, edges = 0;
      for (uint32_t i = 0; i < 32; i++) for (int e = 0; e < 3; e++) (world.activeEdges(i) >> e & 1 ? edges : seams)++;
      CHECK(edges == 16 && seams == 80); //only the rim's 16 sides are edges
      PhysicsWorld3D cube;
      cube.addStaticBox(Aabb{{-1, -1, -1}, {1, 1, 1}});
      int active = 0, total = 0;
      for (uint32_t i = 0; i < 12; i++) for (int e = 0; e < 3; e++) {total++; active += cube.activeEdges(i) >> e & 1;}
      CHECK(active == 24 && total == 36); //its twelve edges, both sides; the faces' diagonals are seams
      std::vector<uint32_t> found;
      world.trianglesIn(Aabb{{-0.5f, -0.1f, -0.5f}, {0.5f, 0.1f, 0.5f}}, found);
      CHECK(!found.empty() && found.size() < 32 && std::is_sorted(found.begin(), found.end()));
      const uint64_t revision = world.staticRevision();
      world.addStaticMesh(tiledFloor(1, 1, 3));
      CHECK(world.staticRevision() != revision);
   }
   {  // a compound body: its centre of mass is its parts', weighed
      RigidBodies3D bodies;
      BodyDef def;
      def.parts.push_back(ConvexHull3D::box({1, 0.5f, 0.5f}, {0, 0, 0}));  //volume 2
      def.parts.push_back(ConvexHull3D::box({0.5f, 0.5f, 0.5f}, {3, 0, 0})); //volume 1
      def.density = 100;
      const BodyId id = bodies.add(def);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b && near(b->mass, 300, 1e-2) && near(b->position.x, 1, 1e-4));
      CHECK(bodies.add(BodyDef{}) == NO_BODY);
   }
   {  // dropped on the floor: it lands, comes to rest flat, and sleeps
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      RigidBodies3D bodies(&world);
      const BodyId id = bodies.add(boxAt({0.3f, 2, -0.2f}, {0.5f, 0.5f, 0.5f}, Quat::axisAngle(V3(1, 0, 1).normalize().value(), 0.3f).matrix()));
      run(bodies, 4);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b && finite(*b) && b->asleep);
      CHECK(b && near(b->position.y, 0.5, 0.01) && near(height(*b), 1, 0.01)); //flat on a face
      CHECK(bodies.awakeCount() == 0);
      // woken where it is, it falls asleep again without going anywhere
      const V3 at = b->position;
      bodies.wake(Aabb{{-1, -1, -1}, {1, 1, 1}});
      CHECK(bodies.awakeCount() == 1);
      run(bodies, 2);
      b = bodies.find(id);
      CHECK(b->asleep && (b->position - at).magnitude() < 0.005f);
      // and a ray finds it
      const auto hit = bodies.raycast({0.3f, 5, -0.2f}, {0, -1, 0}, 10);
      CHECK(hit && hit->body == id && near(hit->distance, 4, 0.01) && near(hit->normal.y, 1, 1e-3));
      CHECK(!bodies.raycast({5, 5, 5}, {0, -1, 0}, 10));
   }
   {  // a stack of five stands, for ten seconds, and sleeps
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      RigidBodies3D bodies(&world);
      std::vector<BodyId> ids;
      for (int i = 0; i < 5; i++) ids.push_back(bodies.add(boxAt({0, 0.5f + 1.0f * (float)i, 0}, {0.5f, 0.5f, 0.5f})));
      run(bodies, 10);
      for (int i = 0; i < 5; i++) {
         const RigidBody3D* b = bodies.find(ids[(size_t)i]);
         CHECK(b && finite(*b));
         CHECK(near(b->position.y, 0.5 + i, 0.03) && std::fabs(b->position.x) < 0.02f && std::fabs(b->position.z) < 0.02f);
         CHECK(tilt(*b) < 0.02f);
      }
      CHECK(bodies.awakeCount() == 0);
      // the bottom one taken away: the rest wake and fall
      bodies.remove(ids[0]);
      CHECK(bodies.awakeCount() >= 1);
      run(bodies, 4);
      CHECK(near(bodies.find(ids[1])->position.y, 0.5, 0.03));
      CHECK(near(bodies.find(ids[4])->position.y, 3.5, 0.06));
   }
   {  // friction: a box on a slope stays put while tan(angle) < μ, and slides when it's more
      auto slide = [](float angle, float friction){
         PhysicsWorld3D world;
         world.addStaticMesh(slope(angle));
         RigidBodies3D bodies(&world);
         const Mat3 r = Quat::axisAngle({0, 0, 1}, angle).matrix();
         BodyDef def = boxAt(r * V3(0, 0.5f, 0), {0.5f, 0.5f, 0.5f}, r);
         def.friction = friction;
         const BodyId id = bodies.add(def);
         const V3 start = bodies.find(id)->position;
         run(bodies, 2);
         return (bodies.find(id)->position - start).magnitude();
      };
      const float mu = 0.6f; //tan 31°
      CHECK(slide(20 * PI / 180, mu) < 0.01f);
      CHECK(slide(28 * PI / 180, mu) < 0.01f);
      const float s = slide(40 * PI / 180, mu); //a = g (sin − μ cos) = 1.80: 3.6 m in 2 s
      CHECK(near(s, 0.5 * 9.81 * (std::sin(40 * PI / 180) - mu * std::cos(40 * PI / 180)) * 4, 0.3));
      CHECK(near(slide(10 * PI / 180, 0), 0.5 * 9.81 * std::sin(10 * PI / 180) * 4, 0.15)); //(without friction, anything slides)
   }
   {  // rolling: a ball on a slope rolls off it, unless it resists by more than the slope's tangent of its radius; on the
      // flat it's stopped, where one that doesn't resist goes on. What it's like to touch can change as it goes.
      constexpr float R = 0.1f;
      auto roll = [=](float angle, float rolling, float speed, bool later = false){
         PhysicsWorld3D world;
         world.addStaticMesh(slope(angle));
         RigidBodies3D bodies(&world);
         const Mat3 r = Quat::axisAngle({0, 0, 1}, angle).matrix();
         const V3 at = r * V3(0, R, 0);
         BodyDef def;
         def.parts.push_back(*ConvexHull3D::capsule(at - V3(0, 0, 0.001f), at + V3(0, 0, 0.001f), R, 16));
         def.friction = 0.9f;
         def.rolling = later ? 0 : rolling;
         def.velocity = r * V3(speed, 0, 0);
         def.angularVelocity = V3(0, 0, -speed / R);
         const BodyId id = bodies.add(def);
         if (later) CHECK(bodies.setContact(id, 0.9f, 0.1f, rolling));
         run(bodies, 2);
         return (bodies.find(id)->position - at).magnitude();
      };
      const float a = 20 * PI / 180; //(its tangent: 0.36)
      CHECK(roll(a, 0, 0) > 2);
      CHECK(roll(a, 0.6f * R, 0) < 0.02f);
      // (its flats, as it's a hull of many sides, slow even the free one a little: fast enough that they hardly matter)
      const float free = roll(0, 0, 4), held = roll(0, 0.5f * R, 2); //held: v² 1.4 / g, 0.57 m
      CHECK(free > 4);
      CHECK(near(held, 0.57, 0.2));
      CHECK(near(roll(0, 0.5f * R, 2, true), held, 0.01));
   }
   {  // bouncing: back up to restitution² of the height it fell (less a little for the air)
      for (float e : {0.f, 0.5f, 0.8f}) {
         PhysicsWorld3D world;
         world.addStaticMesh(tiledFloor(4, 4));
         RigidBodies3D bodies(&world);
         BodyDef def = boxAt({0, 2.5f, 0}, {0.5f, 0.5f, 0.5f});
         def.restitution = e;
         const BodyId id = bodies.add(def);
         float landed = 0, highest = 0;
         bool down = false;
         for (int i = 0; i < 360; i++) {
            bodies.step(DT);
            const RigidBody3D* b = bodies.find(id);
            if (!down && b->velocity.y >= 0) {down = true; landed = i;}
            if (down) highest = std::max(highest, b->position.y - 0.5f);
            if (down && b->velocity.y < 0 && i > landed + 5) break;
         }
         CHECK(near(highest, e * e * 2, 0.12));
      }
   }
   {  // tipping: a tall box leaned past its corner falls over; leaned less, it rights itself
      auto leaned = [](float angle){
         PhysicsWorld3D world;
         world.addStaticMesh(tiledFloor(8, 2));
         RigidBodies3D bodies(&world);
         const Mat3 r = Quat::axisAngle({0, 0, 1}, angle).matrix();
         const V3 corner(0.1f, -0.5f, 0); //the edge it's on stays on the floor
         const BodyId id = bodies.add(boxAt(V3(0, 0, 0) - r * corner, {0.1f, 0.5f, 0.1f}, r));
         run(bodies, 4);
         return *bodies.find(id);
      };
      // its centre's over its edge at atan(0.1/0.5) = 11.3°
      const RigidBody3D upright = leaned(-8 * PI / 180), fallen = leaned(-16 * PI / 180);
      CHECK(near(upright.position.y, 0.5, 0.02) && near(height(upright), 1, 0.01));
      CHECK(near(fallen.position.y, 0.1, 0.02) && near(height(fallen), 0.2, 0.01));
   }
   {  // in empty space: momentum kept through a collision, and a spinning cube spins on
      RigidSettings free;
      free.gravity = {};
      free.linearDamping = free.angularDamping = 0;
      RigidBodies3D bodies(nullptr, free);
      BodyDef a = boxAt({-2, 0, 0}, {0.5f, 0.5f, 0.5f});
      a.velocity = {3, 0, 0};
      a.restitution = 0.5f;
      BodyDef b = boxAt({2, 0.3f, 0.1f}, {0.3f, 0.3f, 0.3f});
      b.velocity = {-1, 0, 0};
      b.density = 3000;
      const BodyId ia = bodies.add(a), ib = bodies.add(b);
      auto momentum = [&]{
         const RigidBody3D *x = bodies.find(ia), *y = bodies.find(ib);
         return x->velocity * x->mass + y->velocity * y->mass;
      };
      const V3 before = momentum();
      bool touched = false;
      for (int i = 0; i < 240; i++) {bodies.step(DT); touched |= !bodies.contacts().empty();}
      const V3 after = momentum();
      CHECK(touched && bodies.find(ia)->velocity.x < 3);
      CHECK((after - before).magnitude() < 1e-3f * before.magnitude());

      RigidBodies3D spin(nullptr, free);
      BodyDef c = boxAt({0, 0, 0}, {0.5f, 0.5f, 0.5f});
      c.angularVelocity = {0, PI, 0};
      const BodyId ic = spin.add(c);
      run(spin, 1); //half a turn: x points to -x
      const RigidBody3D* s = spin.find(ic);
      CHECK(near(s->angularVelocity.y, PI, 1e-5) && near(s->rotation.r0.x, -1, 1e-3));
      CHECK(!s->asleep);
   }
   {  // sliding fast over a tiled floor (without friction): it doesn't catch on the seams, or hop
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(20, 0.5f));
      RigidBodies3D bodies(&world);
      BodyDef def = boxAt({-4, 0.25f, 0.1f}, {0.25f, 0.25f, 0.25f});
      def.friction = 0;
      def.velocity = {6, 0, 0};
      const BodyId id = bodies.add(def);
      float highest = 0, slowest = 6, turned = 0;
      for (int i = 0; i < 120; i++) {
         bodies.step(DT);
         const RigidBody3D* b = bodies.find(id);
         highest = std::max(highest, b->position.y);
         slowest = std::min(slowest, b->velocity.x);
         turned = std::max(turned, tilt(*b));
      }
      CHECK(highest < 0.255f && slowest > 5.8f && turned < 0.01f);
   }
   {  // dropped from twenty metres, small and fast, it doesn't go through the floor
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(2, 4));
      RigidBodies3D bodies(&world);
      BodyDef def = boxAt({0, 20, 0}, {0.05f, 0.05f, 0.05f});
      def.velocity = {0, -30, 0};
      const BodyId id = bodies.add(def);
      float lowest = 100;
      for (int i = 0; i < 360; i++) {bodies.step(DT); lowest = std::min(lowest, bodies.find(id)->position.y);}
      CHECK(lowest > 0.03f && near(bodies.find(id)->position.y, 0.05, 0.01));
      // thrown at a wall (a box of the level) at 100 m/s, it stops there
      PhysicsWorld3D walled;
      walled.addStaticMesh(tiledFloor(4, 10));
      walled.addStaticBox(Aabb{{5, 0, -5}, {5.2f, 5, 5}});
      RigidBodies3D thrown(&walled);
      BodyDef bullet = boxAt({0, 1, 0}, {0.05f, 0.05f, 0.05f});
      bullet.velocity = {100, 0, 0};
      const BodyId ib = thrown.add(bullet);
      run(thrown, 1);
      CHECK(thrown.find(ib)->position.x < 5);
   }
   {  // started overlapping (as pieces broken off something may be), they're eased apart, not thrown
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      RigidBodies3D bodies(&world);
      const BodyId low = bodies.add(boxAt({0, 0.4f, 0}, {0.5f, 0.5f, 0.5f})); //(0.1 into the floor)
      const BodyId high = bodies.add(boxAt({0.2f, 1.2f, 0}, {0.5f, 0.5f, 0.5f})); //(0.2 into the other)
      float fastest = 0;
      for (int i = 0; i < 240; i++) {
         bodies.step(DT);
         for (const auto& b : bodies.bodies()) fastest = std::max(fastest, b.velocity.magnitude());
      }
      CHECK(fastest < 0.5f);
      CHECK(near(bodies.find(low)->position.y, 0.5, 0.01) && near(bodies.find(high)->position.y, 1.5, 0.02));
   }
   {  // a body resting on one that sleeps wakes when it's hit
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      RigidBodies3D bodies(&world);
      const BodyId resting = bodies.add(boxAt({0, 0.5f, 0}, {0.5f, 0.5f, 0.5f}));
      run(bodies, 2);
      CHECK(bodies.find(resting)->asleep);
      BodyDef ball = boxAt({-3, 0.5f, 0}, {0.2f, 0.2f, 0.2f});
      ball.velocity = {10, 0, 0};
      ball.density = 5000;
      bodies.add(ball);
      run(bodies, 0.5f);
      CHECK(bodies.find(resting)->position.x > 0.05f);
      // an impulse wakes and moves it too
      run(bodies, 4);
      const float x = bodies.find(resting)->position.x;
      bodies.applyImpulse(resting, {0, 0, 2000}, bodies.find(resting)->position);
      CHECK(!bodies.find(resting)->asleep);
      run(bodies, 1);
      CHECK(bodies.find(resting)->position.z > 0.1f && near(bodies.find(resting)->position.x, x, 0.1));
   }
   {  // pushed slowly off a ledge (a box of the level), it tips over the edge and lands below, rather than hanging on
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 4));
      world.addStaticBox(Aabb{{-4, 0, -2}, {0, 1, 2}});
      RigidBodies3D bodies(&world);
      BodyDef def = boxAt({-0.6f, 1.25f, 0}, {0.25f, 0.25f, 0.25f});
      def.velocity = {3.5f, 0, 0}; //(slowing at μg, 5.9 m/s², it goes a metre)
      const BodyId id = bodies.add(def);
      run(bodies, 3);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b->position.x > 0.25f && near(b->position.y, 0.25, 0.01) && near(height(*b), 0.5, 0.01));
   }
   {  // in a groove (two slopes meeting, one mesh): it rests in the bottom, on both, without catching on the fold
      PhysicsWorld3D world;
      const float h = 2;
      world.addStaticMesh({{{-h, h, -h}, {-h, h, h}, {0, 0, -h}}, {{0, 0, -h}, {-h, h, h}, {0, 0, h}},
                           {{0, 0, -h}, {0, 0, h}, {h, h, -h}}, {{h, h, -h}, {0, 0, h}, {h, h, h}}});
      CHECK(world.activeEdges(1) >> 2 == 0 || (world.activeEdges(1) & 2) == 0); //(the fold's a seam)
      RigidBodies3D bodies(&world);
      const Mat3 r = Quat::axisAngle({0, 0, 1}, PI / 4).matrix(); //a cube on its edge, fitting the groove
      const BodyId id = bodies.add(boxAt({0.3f, 1.5f, 0}, {0.3f, 0.3f, 0.3f}, r));
      run(bodies, 4);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b->asleep && std::fabs(b->position.x) < 0.01f && near(b->position.y, 0.3 * std::sqrt(2), 0.01));
      // and a box sliding along it, down the middle, doesn't stop at the triangles' joins
      BodyDef slider = boxAt({0, 1, -1.5f}, {0.3f, 0.3f, 0.3f}, r);
      slider.friction = 0;
      slider.velocity = {0, 0, 2};
      PhysicsWorld3D w2;
      w2.addStaticMesh({{{-h, h, -h}, {-h, h, h}, {0, 0, -h}}, {{0, 0, -h}, {-h, h, h}, {0, 0, h}},
                        {{0, 0, -h}, {0, 0, h}, {h, h, -h}}, {{h, h, -h}, {0, 0, h}, {h, h, h}}});
      RigidBodies3D sliding(&w2);
      const BodyId is = sliding.add(slider);
      run(sliding, 1);
      CHECK(sliding.find(is)->velocity.z > 1.95f && sliding.find(is)->position.z > 0.3f);
   }
   {  // an L made of two boxes rests on its long leg, its centre of mass between its feet; on the short one, it falls
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      RigidBodies3D bodies(&world);
      BodyDef l;
      l.parts.push_back(ConvexHull3D::box({1, 0.1f, 0.2f}, {0, 0.1f, 0}));     //the foot, along x
      l.parts.push_back(ConvexHull3D::box({0.1f, 0.6f, 0.2f}, {-0.9f, 0.8f, 0})); //standing at its end
      const BodyId id = bodies.add(l);
      run(bodies, 3);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b->asleep && near(b->bounds.lo.y, 0, 0.01) && near(height(*b), 1.4, 0.01));
      BodyDef top; //(the same L, balanced on the end of its upright: its weight's off to one side, so over it goes)
      top.parts.push_back(ConvexHull3D::box({1, 0.1f, 0.2f}, {5, 1.3f, 0}));
      top.parts.push_back(ConvexHull3D::box({0.1f, 0.6f, 0.2f}, {4.1f, 0.6f, 0}));
      const BodyId it = bodies.add(top);
      run(bodies, 4);
      CHECK(height(*bodies.find(it)) < 1.3f);
   }
   {  // sliding on another body: it slows at μg
      RigidSettings settings;
      settings.linearDamping = 0;
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 4));
      RigidBodies3D bodies(&world, settings);
      BodyDef base = boxAt({0, 0.25f, 0}, {3, 0.25f, 1});
      BodyDef block = boxAt({-2, 0.75f, 0}, {0.25f, 0.25f, 0.25f});
      base.friction = block.friction = 0.5f;
      block.velocity = {3, 0, 0};
      const BodyId ib = bodies.add(base), ik = bodies.add(block);
      run(bodies, 0.25f); //settled onto it; then timed
      const float v0 = bodies.find(ik)->velocity.x;
      run(bodies, 0.25f);
      const float v1 = bodies.find(ik)->velocity.x;
      CHECK(near((v0 - v1) / 0.25f, 0.5 * 9.81, 0.4));
      CHECK(std::fabs(bodies.find(ib)->position.x) < 0.01f); //(the base, held by the floor's friction, stays)
   }
   {  // a long plank dropped across two blocks lands flat on both and stays
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 2));
      world.addStaticBox(Aabb{{-2, 0, -0.5f}, {-1.5f, 1, 0.5f}});
      world.addStaticBox(Aabb{{1.5f, 0, -0.5f}, {2, 1, 0.5f}});
      RigidBodies3D bodies(&world);
      const BodyId id = bodies.add(boxAt({0.05f, 2, 0}, {2, 0.05f, 0.2f}, Quat::axisAngle({0, 0, 1}, 0.05f).matrix()));
      run(bodies, 4);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b->asleep && near(b->bounds.lo.y, 1, 0.01) && near(height(*b), 0.1, 0.005));
   }
   {  // one that doesn't turn: dropped half over a ledge, it lands there, as it was, rather than tipping off
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(8, 4));
      world.addStaticBox(Aabb{{-4, 0, -2}, {0, 1, 2}});
      RigidBodies3D bodies(&world);
      BodyDef def = boxAt({0.1f, 1.8f, 0}, {0.3f, 0.3f, 0.3f});
      def.turns = false;
      const BodyId id = bodies.add(def);
      run(bodies, 2);
      const RigidBody3D* b = bodies.find(id);
      CHECK(b->asleep && near(b->position.y, 1.3, 0.01) && near(b->position.x, 0.1, 0.01) && tilt(*b) < 1e-4f);
   }
   {  // the same steps twice give the same bits: a heap of turned boxes, tumbling on each other
      auto heap = []{
         PhysicsWorld3D world;
         world.addStaticMesh(tiledFloor(8, 2));
         RigidBodies3D bodies(&world);
         for (int i = 0; i < 12; i++) {
            const Mat3 r = Quat::axisAngle(V3(1, (float)i, 2).normalize().value(), 0.3f * (float)i).matrix();
            BodyDef def = boxAt({0.3f * (float)(i % 3), 1 + 0.9f * (float)i, 0.2f * (float)(i % 2)}, {0.4f, 0.25f, 0.3f}, r);
            def.angularVelocity = {0.1f * (float)i, 0, 0};
            bodies.add(def);
         }
         run(bodies, 3);
         std::vector<float> out;
         for (const auto& b : bodies.bodies()) out.insert(out.end(), {b.position.x, b.position.y, b.position.z, b.orientation.w, b.orientation.x});
         return out;
      };
      const auto a = heap(), b = heap();
      CHECK(a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
      bool fine = true;
      for (float v : a) fine &= std::isfinite(v);
      CHECK(fine);
   }
   {  // a quaternion from its matrix: the same rotation back
      for (int i = 0; i < 24; i++) {
         const Quat q = Quat::axisAngle(V3(1, (float)i - 5, 2 - (float)(i % 3)).normalize().value(), 0.27f * (float)i - 3);
         const Quat back = Quat::fromMatrix(q.matrix());
         const float same = std::fabs(q.w * back.w + q.x * back.x + q.y * back.y + q.z * back.z); //(q and -q are one rotation)
         CHECK(near(same, 1, 1e-5));
      }
   }
   {  // a capsule's hull: closed, round its line, a little smaller than the capsule (it's cut in), and a ball with no line
      const V3 a(1, 2, 3), b(1, 3, 3);
      const auto c = ConvexHull3D::capsule(a, b, 0.2f);
      CHECK(c.has_value());
      if (c) {
         const float capsule = PI * 0.04f * 1 + 4.f / 3 * PI * 0.008f;
         CHECK(c->volume() < capsule && c->volume() > 0.8f * capsule);
         CHECK(c->contains(a) && c->contains(b) && c->contains((a + b) * 0.5f));
         CHECK(c->contains(a - V3(0, 0.12f, 0)) && !c->contains(a - V3(0, 0.15f, 0)));
         CHECK(!c->contains((a + b) * 0.5f + V3(0.21f, 0, 0)));
         CHECK(near(c->centroid().y, 2.5f, 1e-4));
      }
      const auto ball = ConvexHull3D::capsule(a, a, 0.1f);
      CHECK(ball.has_value() && ball->contains(a));
      CHECK(!ConvexHull3D::capsule(a, b, 0).has_value());
   }
   {  // kinematic: moved where it's sent and nowhere else; doesn't fall, or meet the floor; pushes, and isn't pushed
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(10, 2));
      RigidBodies3D bodies(&world);
      BodyDef paddle = boxAt({0, 0.5f, 0}, {0.1f, 0.5f, 0.5f});
      paddle.kinematic = true;
      const BodyId k = bodies.add(paddle);
      const BodyId box = bodies.add(boxAt({1, 0.25f, 0}, {0.25f, 0.25f, 0.25f}));
      run(bodies, 1); //(the box lands and sleeps; the paddle's still, and stays put, half in the floor or not)
      CHECK(bodies.find(box)->asleep);
      CHECK(near(bodies.find(k)->position.y, 0.5f, 1e-6) && bodies.find(k)->asleep);
      // swung to the box, and through where it was, at 3 metres a second
      for (int i = 1; i <= 120; i++) {
         const float x = std::min(3.f * DT * (float)i, 2.f);
         bodies.moveKinematic(k, {}, {x, -0.1f, 0}, DT);
         bodies.step(DT);
      }
      const RigidBody3D& p = *bodies.find(k);
      CHECK(near(p.position.x, 2, 1e-5) && near(p.position.y, 0.4f, 1e-5) && near(p.position.z, 0, 1e-5));
      CHECK(near(p.orientation.w, 1, 1e-6));
      const RigidBody3D& hit = *bodies.find(box);
      std::printf("knocked by the paddle: the box is at x %.2f\n", hit.position.x);
      CHECK(hit.position.x > 2.1f); //(knocked on ahead, not passed through)
      CHECK(hit.position.y > 0.2f && finite(hit));
      // turned, the way it's told: a quarter turn about y, about the origin, over half a second
      for (int i = 1; i <= 60; i++) {
         bodies.moveKinematic(k, Quat::axisAngle({0, 1, 0}, PI / 2 * (float)i / 60).matrix(), {2, -0.1f, 0}, DT);
         bodies.step(DT);
      }
      const RigidBody3D& turned = *bodies.find(k);
      CHECK(near(turned.position.x, 2, 1e-4) && near(turned.position.z, 0, 1e-4));
      CHECK(near(turned.bounds.hi.x - turned.bounds.lo.x, 1, 1e-3) && near(turned.bounds.hi.z - turned.bounds.lo.z, 0.2f, 1e-3));
      // put somewhere at once: there, and still
      bodies.moveKinematic(k, {}, {-5, 0, 0}, 0);
      CHECK(near(bodies.find(k)->position.x, -5, 1e-6) && bodies.find(k)->velocity.magnitude() == 0);
   }
   {  // carried on a kinematic platform moving sideways (friction), and asleep on it while it's still, waking when it goes
      PhysicsWorld3D world;
      RigidBodies3D bodies(&world);
      BodyDef platform = boxAt({0, -0.1f, 0}, {2, 0.1f, 2});
      platform.kinematic = true;
      const BodyId k = bodies.add(platform);
      const BodyId box = bodies.add(boxAt({0, 0.25f, 0}, {0.25f, 0.25f, 0.25f}));
      run(bodies, 1.5f);
      CHECK(bodies.find(box)->asleep);
      CHECK(near(bodies.find(box)->position.y, 0.25f, 0.01f));
      int awake = 0;
      for (int i = 0; i < 60; i++) {bodies.step(DT); awake += !bodies.find(box)->asleep;}
      CHECK(awake == 0); //(a still platform doesn't wake what's on it)
      for (int i = 1; i <= 240; i++) {
         bodies.moveKinematic(k, {}, {std::min(0.5f * DT * (float)i, 1.f), 0, 0}, DT);
         bodies.step(DT);
      }
      run(bodies, 1); //(still a sleep's time once it's stopped)
      const RigidBody3D& b = *bodies.find(box);
      std::printf("carried: the box is at x %.3f (the platform moved 1)\n", b.position.x);
      CHECK(near(b.position.x, 1, 0.05f) && near(b.position.y, 0.25f, 0.01f));
      CHECK(b.asleep);
   }
   {  // a body falling on a kinematic one doesn't sleep with it in an island, nor wake it: and two kinematics never meet
      RigidBodies3D bodies;
      BodyDef a = boxAt({0, 0, 0}, {1, 1, 1}), b = boxAt({0.5f, 0, 0}, {1, 1, 1});
      a.kinematic = b.kinematic = true;
      bodies.add(a);
      bodies.add(b);
      bodies.moveKinematic(1, {}, {0.01f, 0, 0}, DT);
      bodies.step(DT);
      CHECK(bodies.contacts().empty());
   }
   {  // groups: a box in a kinematic one's group falls through it; out of the group, it lands on it
      RigidBodies3D bodies;
      BodyDef shelf = boxAt({0, 0, 0}, {2, 0.1f, 2});
      shelf.kinematic = true;
      shelf.group = 7;
      bodies.add(shelf);
      BodyDef a = boxAt({-1, 1, 0}, {0.2f, 0.2f, 0.2f}), b = boxAt({1, 1, 0}, {0.2f, 0.2f, 0.2f});
      a.group = 7;
      const BodyId ia = bodies.add(a), ib = bodies.add(b);
      run(bodies, 1);
      CHECK(bodies.find(ia)->position.y < -1 && near(bodies.find(ib)->position.y, 0.3f, 0.01f));
      // the one fallen through, put back over it out of the group, lands
      bodies.setGroup(ia, 0);
      BodyDef again = boxAt({-1, 1, 0}, {0.2f, 0.2f, 0.2f});
      const BodyId ic = bodies.add(again);
      run(bodies, 1);
      CHECK(near(bodies.find(ic)->position.y, 0.3f, 0.01f));
   }
   // JOINTS
   auto pivotAt = [](RigidBodies3D& bodies, const V3& at){
      BodyDef def = boxAt(at, {0.02f, 0.02f, 0.02f});
      def.kinematic = true;
      return bodies.add(def);
   };
   auto ball = [](BodyId a, BodyId b, const V3& at){
      JointDef j;
      j.a = a;
      j.b = b;
      j.anchorA = j.anchorB = at;
      return j;
   };
   {  // a pendulum: a small box a metre under its pivot swings with the period of a physical pendulum, 2π√(I/mgd)
      RigidBodies3D bodies;
      const BodyId pivot = pivotAt(bodies, {0, 2, 0});
      const float start = 0.1f;
      const BodyId bob = bodies.add(boxAt({std::sin(start), 2 - std::cos(start), 0}, {0.05f, 0.05f, 0.05f}, Quat::axisAngle({0, 0, 1}, start).matrix()));
      CHECK(bodies.addJoint(ball(pivot, bob, {0, 2, 0})) != NO_JOINT);
      float last = 0, firstCross = -1, lastCross = -1, apart = 0;
      int crossings = 0;
      for (int i = 0; i < 120 * 9; i++) {
         bodies.step(DT);
         const RigidBody3D& b = *bodies.find(bob);
         apart = std::max(apart, std::fabs((b.position - V3(0, 2, 0)).magnitude() - 1));
         const float x = b.position.x;
         if (i > 0 && (last > 0) != (x > 0)) {
            const float t = DT * ((float)i - x / (x - last)); //(between the steps)
            if (firstCross < 0) firstCross = t;
            lastCross = t;
            crossings++;
         }
         last = x;
      }
      const float period = 2 * (lastCross - firstCross) / (float)(crossings - 1);
      const float expected = 2 * PI * std::sqrt((1 + 0.02f / 12) / 9.81f);
      std::printf("pendulum: period %.4f s (expected %.4f), its length off by at most %.5f m\n", period, expected, apart);
      CHECK(near(period, expected, 0.01f * expected));
      CHECK(apart < 0.002f);
      CHECK(bodies.find(bob)->position.x < 0.12f && bodies.find(bob)->position.x > -0.12f); //(its swing's not grown)
   }
   {  // a motor: a metre bar on a pivot, level at first. Limp, it falls to hang; with a motor that can bear its weight
      // (m g d), it's held level; too weak a one, it sags; aimed up, it's raised; knocked, it's swung off and comes back
      auto bar = [&](float maxTorque, const Quat& target, bool knock = false){
         RigidBodies3D bodies;
         const BodyId pivot = pivotAt(bodies, {0, 2, 0});
         const BodyId rod = bodies.add(boxAt({0.5f, 2, 0}, {0.5f, 0.05f, 0.05f}));
         const JointId j = bodies.addJoint(ball(pivot, rod, {0, 2, 0}));
         CHECK(bodies.setDrive(j, {target, 8, maxTorque}));
         float lowest = 2;
         for (int i = 0; i < 120 * 3; i++) {
            if (knock && i == 120) bodies.applyImpulse(rod, {0, -20, 0}, {1, 2, 0});
            bodies.step(DT);
            lowest = std::min(lowest, bodies.find(rod)->position.y);
         }
         return std::pair(bodies.find(rod)->position, lowest);
      };
      RigidBodies3D measure;
      const RigidBody3D& r = *measure.find(measure.add(boxAt({0, 0, 0}, {0.5f, 0.05f, 0.05f})));
      const float weight = r.mass * 9.81f * 0.5f; //(newton metres, level)
      const auto [limp, limpLowest] = bar(0, {});
      const auto held = bar(weight * 2, {}).first;
      const auto weak = bar(weight * 0.4f, {}).first;
      const auto raised = bar(weight * 2, Quat::axisAngle({0, 0, 1}, PI / 2)).first;
      const auto [knocked, low] = bar(weight * 2, {}, true);
      std::printf("motor: bar's weight %.1f N m; limp down to %.2f, held at %.3f, weak at %.2f, raised to %.3f, knocked down to %.2f and back to %.3f\n",
                  weight, limpLowest, held.y, weak.y, raised.y, low, knocked.y);
      CHECK(limpLowest < 1.51f);                         //swung down through hanging (and on: no motor to stop it)
      CHECK(near(held.y, 2, 0.02f) && near(held.x, 0.5f, 0.02f)); //level
      CHECK(near(weak.y, 2 - 0.5f * std::sqrt(1 - 0.4f * 0.4f), 0.04f)); //sagged to where its most just bears the weight
      CHECK(near(raised.y, 2.5f, 0.02f) && near(raised.x, 0, 0.03f)); //pointing up
      CHECK(low < 1.85f && near(knocked.y, 2, 0.02f));   //knocked down, and back
   }
   {  // two joined, thrown spinning (no gravity): held together; momentum kept, and their spin not grown
      RigidSettings still;
      still.gravity = {};
      still.linearDamping = still.angularDamping = 0;
      RigidBodies3D bodies(nullptr, still);
      BodyDef a = boxAt({-0.5f, 0, 0}, {0.5f, 0.1f, 0.1f}), b = boxAt({0.5f, 0, 0}, {0.5f, 0.2f, 0.2f});
      a.velocity = {0, 1, 0};
      a.angularVelocity = {0, 0, 3};
      b.velocity = {0, -0.5f, 0.3f};
      const BodyId ia = bodies.add(a), ib = bodies.add(b);
      const JointId j = bodies.addJoint(ball(ia, ib, {0, 0, 0}));
      auto momentum = [&]{return bodies.find(ia)->velocity * bodies.find(ia)->mass + bodies.find(ib)->velocity * bodies.find(ib)->mass;};
      auto energy = [&]{
         float e = 0;
         for (BodyId id : {ia, ib}) {
            const RigidBody3D& r = *bodies.find(id);
            const Mat3 inertia = (r.rotation * r.invInertia * r.rotation.transposed()).inverse().value_or(Mat3::zero());
            e += 0.5f * r.mass * r.velocity.dot(r.velocity) + 0.5f * r.angularVelocity.dot(inertia * r.angularVelocity);
         }
         return e;
      };
      bodies.step(DT);
      const V3 p0 = momentum();
      const float e0 = energy();
      float apart = 0;
      for (int i = 0; i < 600; i++) {
         bodies.step(DT);
         apart = std::max(apart, bodies.angles(j).apart);
      }
      const V3 p1 = momentum();
      std::printf("joined pair: apart at most %.5f m; energy %.3f to %.3f\n", apart, e0, energy());
      CHECK(apart < 0.003f);
      CHECK(near(p1.x, p0.x, 1e-2f * (1 + p0.magnitude())) && near(p1.y, p0.y, 1e-2f * (1 + p0.magnitude())) && near(p1.z, p0.z, 1e-2f * (1 + p0.magnitude())));
      CHECK(energy() <= e0 * 1.01f);
   }
   {  // a hinged door (about y, off a post): pushed, it swings about the hinge only, and doesn't sag
      RigidBodies3D bodies;
      const BodyId post = pivotAt(bodies, {0, 1, 0});
      const BodyId door = bodies.add(boxAt({0.5f, 1, 0}, {0.5f, 1, 0.03f}));
      JointDef j = ball(post, door, {0, 1, 0});
      j.kind = JointKind::HINGE;
      j.frameA = j.frameB = Mat3::columns({0, 1, 0}, {0, 0, 1}, {1, 0, 0}); //(x: up)
      const JointId hinge = bodies.addJoint(j);
      bodies.applyImpulse(door, {0, 0, -30}, {1, 1, 0}); //(120 kg, 40 kg m² about the hinge: 0.75 rad/s)
      float sag = 0, apart = 0;
      for (int i = 0; i < 240; i++) {
         bodies.step(DT);
         sag = std::max(sag, bodies.angles(hinge).swing);
         apart = std::max(apart, bodies.angles(hinge).apart);
      }
      const RigidBody3D& d = *bodies.find(door);
      std::printf("door: turned %.2f rad, sagged at most %.4f rad, apart %.5f m\n", bodies.angles(hinge).twist, sag, apart);
      CHECK(std::fabs(bodies.angles(hinge).twist) > 0.5f); //(it swung)
      CHECK(sag < 0.01f && apart < 0.003f);
      CHECK(near(d.position.y, 1, 0.01f));
   }
   {  // a hinge's range: a plank on a hinge across it falls, and stops at its limit
      RigidBodies3D bodies;
      const BodyId post = pivotAt(bodies, {0, 1, 0});
      const BodyId plank = bodies.add(boxAt({0, 1, -0.5f}, {0.05f, 0.02f, 0.5f})); //(level, out along -z)
      JointDef j = ball(post, plank, {0, 1, 0});
      j.kind = JointKind::HINGE;
      j.twistLow = -0.6f; //(turning about +x takes -z down: negative)
      j.twistHigh = 0.6f;
      const JointId hinge = bodies.addJoint(j);
      float least = 0;
      for (int i = 0; i < 360; i++) {
         bodies.step(DT);
         least = std::min(least, bodies.angles(hinge).twist);
      }
      std::printf("plank on a hinge, range ±0.6: at %.3f, at the most %.3f\n", bodies.angles(hinge).twist, least);
      CHECK(near(bodies.angles(hinge).twist, -0.6f, 0.02f));
      CHECK(least > -0.66f);
      CHECK(bodies.find(plank)->asleep);
   }
   {  // a ball joint's cone and twist: knocked hard about, it stays within them
      RigidBodies3D bodies;
      const BodyId pivot = pivotAt(bodies, {0, 2, 0});
      const BodyId bob = bodies.add(boxAt({0, 1.5f, 0}, {0.1f, 0.5f, 0.1f}));
      JointDef j = ball(pivot, bob, {0, 2, 0});
      j.frameA = j.frameB = Mat3::columns({0, -1, 0}, {1, 0, 0}, {0, 0, 1}); //(x: down it; right handed)
      j.swing = 0.5f;
      j.twistLow = -0.3f;
      j.twistHigh = 0.3f;
      const JointId id = bodies.addJoint(j);
      bodies.applyImpulse(bob, {60, 0, 30}, {0, 1, 0});
      bodies.setVelocity(bob, bodies.find(bob)->velocity, bodies.find(bob)->angularVelocity + V3(0, 12, 0));
      float swing = 0, twist = 0;
      for (int i = 0; i < 360; i++) {
         bodies.step(DT);
         swing = std::max(swing, bodies.angles(id).swing);
         twist = std::max(twist, std::fabs(bodies.angles(id).twist));
      }
      std::printf("cone 0.5, twist ±0.3: swung at most %.3f, twisted at most %.3f\n", swing, twist);
      CHECK(swing < 0.56f && swing > 0.4f);
      CHECK(twist < 0.36f && twist > 0.2f);
   }
   {  // a chain of ten links hung from a pivot, let fall from level: holds together, swings down, hangs and sleeps; twice the same
      auto chain = []{
         RigidSettings damped; //(a chain swings a long while: air's as thick as this, to see it hang still)
         damped.linearDamping = damped.angularDamping = 0.6f;
         RigidBodies3D bodies(nullptr, damped);
         BodyId last = bodies.add([]{BodyDef d = boxAt({0, 3, 0}, {0.02f, 0.02f, 0.02f}); d.kinematic = true; return d;}());
         std::vector<JointId> joints;
         for (int i = 0; i < 10; i++) {
            const float x = 0.2f * (float)i;
            const BodyId link = bodies.add(boxAt({x + 0.1f, 3, 0}, {0.1f, 0.03f, 0.03f}));
            JointDef j;
            j.a = last;
            j.b = link;
            j.anchorA = j.anchorB = {x, 3, 0};
            joints.push_back(bodies.addJoint(j));
            last = link;
         }
         float apart = 0;
         for (int i = 0; i < 120 * 20; i++) {
            bodies.step(DT);
            for (JointId j : joints) apart = std::max(apart, bodies.angles(j).apart);
         }
         std::vector<float> out{apart};
         for (const auto& b : bodies.bodies()) out.insert(out.end(), {b.position.x, b.position.y, b.position.z, b.asleep ? 1.f : 0.f});
         return out;
      };
      const auto a = chain(), b = chain();
      CHECK(a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
      std::printf("chain: apart at most %.4f m; its end at %.3f %.3f\n", a[0], a[a.size() - 4], a[a.size() - 3]);
      CHECK(a[0] < 0.01f);
      bool hanging = true, asleep = true;
      for (size_t i = 5; i < a.size(); i += 4) {hanging &= std::fabs(a[i]) < 0.1f && a[i + 1] < 3; asleep &= a[i + 3] == 1;}
      CHECK(hanging);
      CHECK(asleep);
   }
   {  // a body of joined parts (a rough ragdoll: torso, head, arms, legs) dropped on the floor: lands, comes to rest, sleeps
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(10, 2));
      RigidBodies3D bodies(&world);
      auto part = [&](const V3& at, const V3& half){
         BodyDef d = boxAt(at, half);
         d.group = 1; //(its parts pass through each other)
         return bodies.add(d);
      };
      const BodyId torso = part({0, 2, 0}, {0.18f, 0.3f, 0.1f});
      std::vector<JointId> joints;
      auto join = [&](BodyId b, const V3& at, JointKind kind, float swing, float lo, float hi, const Mat3& frame){
         JointDef j = ball(torso, b, at);
         j.kind = kind;
         j.swing = swing;
         j.twistLow = lo;
         j.twistHigh = hi;
         j.frameA = j.frameB = frame;
         joints.push_back(bodies.addJoint(j));
      };
      const Mat3 down = Mat3::columns({0, -1, 0}, {1, 0, 0}, {0, 0, 1});
      join(part({0, 2.45f, 0}, {0.1f, 0.12f, 0.1f}), {0, 2.3f, 0}, JointKind::BALL, 0.6f, -0.8f, 0.8f, Mat3::columns({0, 1, 0}, {0, 0, 1}, {1, 0, 0}));
      join(part({-0.25f, 2, 0}, {0.05f, 0.3f, 0.05f}), {-0.25f, 2.3f, 0}, JointKind::BALL, 1.5f, -1, 1, down);
      join(part({0.25f, 2, 0}, {0.05f, 0.3f, 0.05f}), {0.25f, 2.3f, 0}, JointKind::BALL, 1.5f, -1, 1, down);
      join(part({-0.1f, 1.3f, 0}, {0.07f, 0.4f, 0.07f}), {-0.1f, 1.7f, 0}, JointKind::BALL, 1.2f, -0.5f, 0.5f, down);
      join(part({0.1f, 1.3f, 0}, {0.07f, 0.4f, 0.07f}), {0.1f, 1.7f, 0}, JointKind::BALL, 1.2f, -0.5f, 0.5f, down);
      bodies.setVelocity(torso, {0.5f, 0, -1}, {1, 0.5f, 2});
      float apart = 0, lowest = 10;
      int steps = 0;
      for (; steps < 120 * 6 && bodies.awakeCount() > 0; steps++) {
         bodies.step(DT);
         for (JointId j : joints) apart = std::max(apart, bodies.angles(j).apart);
         for (const auto& b : bodies.bodies()) lowest = std::min(lowest, b.bounds.lo.y);
      }
      std::printf("ragdoll: asleep after %.2f s, apart at most %.4f m, lowest %.4f\n", (float)steps * DT, apart, lowest);
      CHECK(bodies.awakeCount() == 0);
      CHECK(apart < 0.02f);
      CHECK(lowest > -0.03f);
   }
   {  // two hundred boxes falling into a pile: how long a step takes, and they settle
      PhysicsWorld3D world;
      world.addStaticMesh(tiledFloor(10, 2));
      RigidBodies3D bodies(&world);
      for (int i = 0; i < 200; i++) {
         const float x = (float)(i % 5) * 1.5f - 3, z = (float)(i / 5 % 5) * 1.5f - 3, y = 0.6f + (float)(i / 25) * 1.5f; //(apart, turned any way)
         bodies.add(boxAt({x, y, z}, {0.5f, 0.5f, 0.5f}, Quat::axisAngle({0, 1, 0}, 0.05f * (float)i).matrix()));
      }
      const auto start = std::chrono::steady_clock::now();
      int steps = 0, awakeSteps = 0;
      for (; steps < 1200; steps++) {
         bodies.step(DT);
         if (bodies.awakeCount()) awakeSteps++;
      }
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      std::printf("200 boxes: %.3f ms a step (awake for %d of %d steps; %zu awake at the end)\n", ms / steps, awakeSteps, steps, bodies.awakeCount());
      bool fine = true;
      for (const auto& b : bodies.bodies()) fine &= finite(b) && b.position.y > 0.4f;
      CHECK(fine);
      CHECK(bodies.awakeCount() == 0);
   }
   {  // reshaped (a vehicle crumpled): its new parts are what it meets, its mass and inertia as they were
      PhysicsWorld3D world;
      RigidBodies3D bodies(&world);
      BodyDef def;
      def.parts.push_back(ConvexHull3D::box({1, 0.5f, 2}, {0, 3, 0}));
      def.mass = 1000;
      const BodyId id = bodies.add(def);
      const RigidBody3D before = *bodies.find(id);
      CHECK(bodies.reshape(id, {ConvexHull3D::box({1, 0.5f, 1.5f}, {0, 0, 0.5f})}));
      const RigidBody3D& after = *bodies.find(id);
      CHECK(near(after.bounds.lo.z, before.position.z - 1, 1e-4f));
      CHECK(near(after.bounds.hi.z, before.position.z + 2, 1e-4f));
      CHECK(after.mass == before.mass && after.invInertia.r0.x == before.invInertia.r0.x);
      CHECK(!bodies.reshape(id, {}));
      // a part of it moved on it
      CHECK(bodies.reshape(id, {ConvexHull3D::box({1, 0.5f, 1.5f}), ConvexHull3D::box({0.1f, 0.1f, 1}, {0, 0.8f, -2})}));
      CHECK(bodies.movePart(id, 1, ConvexHull3D::box({1, 0.1f, 0.1f}, {2, 0.8f, 0})));
      CHECK(near(bodies.find(id)->bounds.hi.x, before.position.x + 3, 1e-4f) && near(bodies.find(id)->bounds.lo.z, before.position.z - 1.5f, 1e-4f));
      CHECK(bodies.find(id)->mass == before.mass && !bodies.movePart(id, 2, ConvexHull3D::box({1, 1, 1})));
   }   return UnitTest::result();
}
