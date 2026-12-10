#include "RigidBodies3D.h"
#include <algorithm>
#include <numeric>

using namespace ReyEngine::Physics3D;

namespace {
   /// how fast an overlap's pushed apart, at most (metres a second): deep ones mustn't fly apart
   constexpr float MAX_CORRECTION_SPEED = 3;
   /// how far a contact's point may have moved on its body since the last step and still be taken for the same one
   constexpr float MATCH_DISTANCE = 0.03f;
   /// how far ahead of a body (beyond the margin) contacts are looked for, at most, however fast it goes
   constexpr float MAX_LOOKAHEAD = 1.5f;

   /// two unit vectors at right angles to a unit normal, and each other, always the same for the same normal
   void tangents(const V3& n, V3& t1, V3& t2){
      t1 = std::fabs(n.x) >= 0.57735f ? V3(n.y, -n.x, 0) : V3(0, n.z, -n.y);
      t1 = t1.normalize().value_or(V3(1, 0, 0));
      t2 = n.cross(t1);
   }

   float lookahead(const RigidBody3D& b, float dt){return b.asleep ? 0 : std::min(b.velocity.magnitude() * dt, MAX_LOOKAHEAD);}
}

/////////////////////////////////////////////////////////////////////////////////////////
RigidBodies3D::RigidBodies3D(const PhysicsWorld3D* statics, const RigidSettings& settings)
: _statics(statics)
, _settings(settings)
{}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::refresh(RigidBody3D& body) const {
   body.rotation = body.orientation.matrix();
   body.invInertiaWorld = body.rotation * body.invInertia * body.rotation.transposed();
   body.worldParts.resize(body.parts.size());
   body.bounds = Aabb();
   for (size_t i = 0; i < body.parts.size(); i++) {
      body.worldParts[i] = body.parts[i].transformed(body.rotation, body.position);
      body.bounds.add(body.worldParts[i].bounds());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
BodyId RigidBodies3D::add(const BodyDef& def) {
   // its mass, centre of mass and inertia: its parts' summed, each moved to the whole's centre (parallel axes)
   float volume = 0;
   V3 weighted;
   for (const auto& part : def.parts) {
      const float v = part.volume();
      volume += v;
      weighted += part.centroid() * v;
   }
   if (!(volume > 1e-12f) || !(def.density > 0)) return NO_BODY;
   const V3 center = weighted / volume;
   Mat3 moment = Mat3::zero();
   for (const auto& part : def.parts) {
      const V3 d = part.centroid() - center;
      moment = moment + part.secondMoment() + Mat3::outer(d, d) * part.volume();
   }
   const Mat3 inertia = (Mat3::diagonal({moment.trace(), moment.trace(), moment.trace()}) - moment) * def.density;

   RigidBody3D body;
   body.id = _nextId++;
   body.tag = def.tag;
   for (const auto& part : def.parts) body.parts.push_back(part.transformed(Mat3(), center * -1.f));
   body.mass = volume * def.density;
   body.invMass = def.kinematic ? 0 : 1 / body.mass;
   body.invInertia = def.turns && !def.kinematic ? inertia.inverse().value_or(Mat3::zero()) : Mat3::zero();
   body.position = center;
   body.kinematic = def.kinematic;
   body.group = def.group;
   body.addedAt = center;
   body.targetPosition = center;
   body.asleep = def.kinematic; //(still, till it's moved)
   body.velocity = def.velocity;
   body.angularVelocity = def.angularVelocity;
   body.friction = def.friction;
   body.restitution = def.restitution;
   refresh(body);
   _bodies.push_back(std::move(body));
   return _bodies.back().id;
}

/////////////////////////////////////////////////////////////////////////////////////////
int RigidBodies3D::indexOf(BodyId id) const {
   auto it = std::lower_bound(_bodies.begin(), _bodies.end(), id, [](const RigidBody3D& b, BodyId i){return b.id < i;});
   return it != _bodies.end() && it->id == id ? (int)(it - _bodies.begin()) : -1;
}

/////////////////////////////////////////////////////////////////////////////////////////
const RigidBody3D* RigidBodies3D::find(BodyId id) const {
   const int i = indexOf(id);
   return i < 0 ? nullptr : &_bodies[(size_t)i];
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::remove(BodyId id) {
   const int i = indexOf(id);
   if (i < 0) return false;
   wake(_bodies[(size_t)i].bounds.grown(_settings.contactMargin)); //(what rested on it falls)
   _bodies.erase(_bodies.begin() + i);
   std::erase_if(_cache, [id](const Cached& c){return c.key.a == id || c.key.b == id;});
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::clear() {
   _bodies.clear();
   _cache.clear();
   _manifolds.clear();
   _points.clear();
   _contacts.clear();
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t RigidBodies3D::awakeCount() const {
   return (size_t)std::count_if(_bodies.begin(), _bodies.end(), [](const RigidBody3D& b){return !b.asleep;});
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::wakeAt(size_t index) {
   if (_bodies[index].kinematic) return; //(awake only while it's moved)
   _bodies[index].asleep = false;
   _bodies[index].stillFor = 0;
}

void RigidBodies3D::wake(BodyId id) {
   if (const int i = indexOf(id); i >= 0) wakeAt((size_t)i);
}

void RigidBodies3D::wake(const Aabb& region) {
   for (size_t i = 0; i < _bodies.size(); i++) if (_bodies[i].bounds.grown(_settings.contactMargin).overlaps(region)) wakeAt(i);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::setVelocity(BodyId id, const V3& velocity, const V3& angularVelocity) {
   const int i = indexOf(id);
   if (i < 0) return false;
   _bodies[(size_t)i].velocity = velocity;
   _bodies[(size_t)i].angularVelocity = angularVelocity;
   wakeAt((size_t)i);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::setGroup(BodyId id, uint32_t group) {
   const int i = indexOf(id);
   if (i < 0) return false;
   _bodies[(size_t)i].group = group;
   wakeAt((size_t)i);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::moveKinematic(BodyId id, const Mat3& rotation, const V3& translation, float dt) {
   const int i = indexOf(id);
   if (i < 0 || !_bodies[(size_t)i].kinematic) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.targetPosition = rotation * b.addedAt + translation;
   b.targetOrientation = Quat::fromMatrix(rotation);
   if (!(dt > 0)) {
      b.position = b.targetPosition;
      b.orientation = b.targetOrientation;
      b.velocity = b.angularVelocity = {};
      b.asleep = true;
      refresh(b);
      return true;
   }
   // the velocities that take it there: the turn left to make, as an angle about an axis (the short way round)
   b.velocity = (b.targetPosition - b.position) / dt;
   Quat turn = b.targetOrientation * b.orientation.conjugate();
   if (turn.w < 0) turn = {-turn.w, -turn.x, -turn.y, -turn.z};
   const V3 axis(turn.x, turn.y, turn.z);
   const float s = axis.magnitude();
   b.angularVelocity = s > 1e-7f ? axis * (2 * DMath::atan2(s, turn.w) / s / dt) : V3();
   b.asleep = b.velocity.dot(b.velocity) == 0 && b.angularVelocity.dot(b.angularVelocity) == 0;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::applyImpulse(BodyId id, const V3& impulse, const V3& at) {
   const int i = indexOf(id);
   if (i < 0) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.velocity += impulse * b.invMass;
   b.angularVelocity += b.invInertiaWorld * (at - b.position).cross(impulse);
   wakeAt((size_t)i);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::step(float dt) {
   if (!(dt > 0)) return;
   // the static world changed: its triangles are numbered afresh, so what was kept of contacts with them is no good
   if (_statics && _statics->staticRevision() != _staticRevision) {
      std::erase_if(_cache, [](const Cached& c){return c.key.a == NO_BODY;});
      _staticRevision = _statics->staticRevision();
   }
   const float linear = 1 / (1 + _settings.linearDamping * dt), angular = 1 / (1 + _settings.angularDamping * dt);
   for (RigidBody3D& b : _bodies) {
      if (b.asleep || b.kinematic) continue;
      b.velocity = (b.velocity + _settings.gravity * dt) * linear;
      b.angularVelocity = b.angularVelocity * angular;
      const float spin = b.angularVelocity.magnitude();
      if (spin > _settings.maxAngularSpeed) b.angularVelocity = b.angularVelocity * (_settings.maxAngularSpeed / spin);
   }
   findContacts(dt);
   solve();
   push();
   for (size_t i = 0; i < _bodies.size(); i++) {
      RigidBody3D& b = _bodies[i];
      if (b.kinematic) {
         // just where it was sent, and still till it's moved again
         if (b.asleep) continue;
         b.position = b.targetPosition;
         b.orientation = b.targetOrientation;
         b.velocity = b.angularVelocity = {};
         b.asleep = true;
         refresh(b);
         continue;
      }
      if (b.asleep) continue;
      b.position += (b.velocity + _pushVelocity[i]) * dt;
      b.orientation = b.orientation.integrated(b.angularVelocity + _pushSpin[i], dt);
      refresh(b);
   }
   sleep(dt);

   // kept for the next step's warm start, and for looking at
   _cache.clear();
   _contacts.clear();
   for (const Manifold& m : _manifolds) {
      Cached c{m.key, {}, {}, m.count};
      BodyContact contact{m.a < 0 ? NO_BODY : _bodies[(size_t)m.a].id, _bodies[(size_t)m.b].id, m.key.triangle, m.found, {}};
      for (uint32_t i = 0; i < m.count; i++) {
         const Point& p = _points[m.first + i];
         c.anchors[i] = p.anchor;
         c.impulses[i] = {p.normalImpulse, p.tangentImpulse1, p.tangentImpulse2};
         contact.impulses[i] = p.normalImpulse;
      }
      _cache.push_back(c);
      _contacts.push_back(contact);
   }
   std::sort(_cache.begin(), _cache.end(), [](const Cached& x, const Cached& y){return x.key < y.key;});
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::findContacts(float dt) {
   _manifolds.clear();
   _points.clear();
   const float margin = _settings.contactMargin;

   // bodies against each other: swept along x, a pair's boxes (grown by how far they'll go) overlapping
   std::vector<size_t> order(_bodies.size());
   std::iota(order.begin(), order.end(), size_t(0));
   std::sort(order.begin(), order.end(), [&](size_t i, size_t j){
      const float a = _bodies[i].bounds.lo.x, b = _bodies[j].bounds.lo.x;
      return a != b ? a < b : i < j;
   });
   struct Pair {size_t a, b;};
   std::vector<Pair> pairs;
   for (size_t oi = 0; oi < order.size(); oi++) {
      const RigidBody3D& x = _bodies[order[oi]];
      const float reachX = margin + lookahead(x, dt);
      for (size_t oj = oi + 1; oj < order.size(); oj++) {
         const RigidBody3D& y = _bodies[order[oj]];
         const float reach = reachX + lookahead(y, dt);
         if (y.bounds.lo.x > x.bounds.hi.x + reach) break;
         if ((x.asleep && y.asleep) || (x.kinematic && y.kinematic) || (x.group && x.group == y.group)) continue;
         if (!x.bounds.grown(reach).overlaps(y.bounds)) continue;
         pairs.push_back({std::min(order[oi], order[oj]), std::max(order[oi], order[oj])});
      }
   }
   std::sort(pairs.begin(), pairs.end(), [](const Pair& p, const Pair& q){return p.a != q.a ? p.a < q.a : p.b < q.b;});
   for (const Pair& pair : pairs) {
      const RigidBody3D& x = _bodies[pair.a];
      const RigidBody3D& y = _bodies[pair.b];
      const float reach = margin + lookahead(x, dt) + lookahead(y, dt);
      bool touching = false;
      for (size_t pa = 0; pa < x.worldParts.size(); pa++) {
         for (size_t pb = 0; pb < y.worldParts.size(); pb++) {
            if (!x.worldParts[pa].bounds().grown(reach).overlaps(y.worldParts[pb].bounds())) continue;
            if (auto found = collide(x.worldParts[pa], y.worldParts[pb], reach)) {
               touching = true;
               addManifold({x.id, y.id, (uint32_t)pa, (uint32_t)pb, 0}, (int)pair.a, (int)pair.b, *found, dt);
            }
         }
      }
      // one asleep, touched by one awake: it wakes (and joins in from now); a kinematic one, still, is only still
      if (touching && ((x.asleep && !x.kinematic) || (y.asleep && !y.kinematic))) {
         wakeAt(pair.a);
         wakeAt(pair.b);
      }
   }

   // bodies against the static world's triangles
   if (!_statics) return;
   for (size_t i = 0; i < _bodies.size(); i++) {
      const RigidBody3D& b = _bodies[i];
      if (b.asleep || b.kinematic) continue;
      const float reach = margin + lookahead(b, dt);
      _statics->trianglesIn(b.bounds.grown(reach), _triangles, _settings.staticMask);
      for (uint32_t t : _triangles) {
         const Triangle& triangle = _statics->triangle(t);
         const Aabb tb = triangle.bounds();
         for (size_t p = 0; p < b.worldParts.size(); p++) {
            if (!b.worldParts[p].bounds().grown(reach).overlaps(tb)) continue;
            if (auto found = collide(triangle, _statics->activeEdges(t), b.worldParts[p], reach)) {
               addManifold({NO_BODY, b.id, 0, (uint32_t)p, t}, -1, (int)i, *found, dt);
            }
         }
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::addManifold(const Key& key, int a, int b, const ContactManifold& found, float dt) {
   const RigidBody3D* A = a < 0 ? nullptr : &_bodies[(size_t)a];
   const RigidBody3D& B = _bodies[(size_t)b];
   Manifold m;
   m.key = key;
   m.a = a;
   m.b = b;
   m.normal = found.normal;
   m.friction = A ? std::sqrt(A->friction * B.friction) : B.friction;
   m.restitution = A ? std::max(A->restitution, B.restitution) : B.restitution;
   m.first = (uint32_t)_points.size();
   m.found = found;
   auto cached = std::lower_bound(_cache.begin(), _cache.end(), key, [](const Cached& c, const Key& k){return c.key < k;});
   const Cached* before = cached != _cache.end() && cached->key == key ? &*cached : nullptr;

   const V3 n = found.normal;
   const float invMassA = A ? A->invMass : 0;
   for (uint32_t k = 0; k < found.count; k++) {
      const ContactPoint& c = found.points[k];
      Point p;
      p.rA = A ? c.point - A->position : V3();
      p.rB = c.point - B.position;
      tangents(n, p.tangent1, p.tangent2);
      auto effective = [&](const V3& dir){
         float k = invMassA + B.invMass + (B.invInertiaWorld * p.rB.cross(dir)).cross(p.rB).dot(dir);
         if (A) k += (A->invInertiaWorld * p.rA.cross(dir)).cross(p.rA).dot(dir);
         return k > 0 ? 1 / k : 0.f;
      };
      p.normalMass = effective(n);
      p.tangentMass1 = effective(p.tangent1);
      p.tangentMass2 = effective(p.tangent2);
      // how fast they may close along the normal: a gap closes this step and no more; an overlap opens a little; a
      // hit fast enough to bounce, about to land, bounces
      const V3 relative = B.velocityAt(c.point) - (A ? A->velocityAt(c.point) : V3());
      const float approach = relative.dot(n);
      const float s = c.separation;
      p.minSpeed = s > 0 ? -s / dt : 0;
      p.pushSpeed = std::min(_settings.correction / dt * std::max(0.f, -s - _settings.allowedPenetration), MAX_CORRECTION_SPEED);
      if (approach < -_settings.bounceThreshold && s < -approach * dt) p.minSpeed = std::max(p.minSpeed, -m.restitution * approach);
      p.anchor = B.rotation.transposed() * (c.point - B.position);
      // the same point as last step (near enough on b): starts from what pushed it then
      if (before) {
         float nearest = MATCH_DISTANCE * MATCH_DISTANCE;
         for (uint32_t j = 0; j < before->count; j++) {
            const V3 d = before->anchors[j] - p.anchor;
            if (d.dot(d) < nearest) {
               nearest = d.dot(d);
               p.normalImpulse = before->impulses[j][0];
               p.tangentImpulse1 = before->impulses[j][1];
               p.tangentImpulse2 = before->impulses[j][2];
            }
         }
      }
      _points.push_back(p);
   }
   m.count = found.count;
   _manifolds.push_back(m);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::solve() {
   auto apply = [&](const Manifold& m, const Point& p, const V3& impulse){
      if (m.a >= 0) {
         RigidBody3D& A = _bodies[(size_t)m.a];
         A.velocity -= impulse * A.invMass;
         A.angularVelocity -= A.invInertiaWorld * p.rA.cross(impulse);
      }
      RigidBody3D& B = _bodies[(size_t)m.b];
      B.velocity += impulse * B.invMass;
      B.angularVelocity += B.invInertiaWorld * p.rB.cross(impulse);
   };
   auto relative = [&](const Manifold& m, const Point& p){
      const RigidBody3D& B = _bodies[(size_t)m.b];
      V3 v = B.velocity + B.angularVelocity.cross(p.rB);
      if (m.a >= 0) {
         const RigidBody3D& A = _bodies[(size_t)m.a];
         v -= A.velocity + A.angularVelocity.cross(p.rA);
      }
      return v;
   };
   // warm start: last step's pushes, again
   for (const Manifold& m : _manifolds) {
      for (uint32_t i = 0; i < m.count; i++) {
         const Point& p = _points[m.first + i];
         apply(m, p, m.normal * p.normalImpulse + p.tangent1 * p.tangentImpulse1 + p.tangent2 * p.tangentImpulse2);
      }
   }
   for (int iteration = 0; iteration < _settings.iterations; iteration++) {
      for (const Manifold& m : _manifolds) {
         // friction, no more than the normal push allows (a circle of it)
         for (uint32_t i = 0; i < m.count; i++) {
            Point& p = _points[m.first + i];
            const V3 v = relative(m, p);
            const float old1 = p.tangentImpulse1, old2 = p.tangentImpulse2;
            float t1 = old1 - p.tangentMass1 * v.dot(p.tangent1), t2 = old2 - p.tangentMass2 * v.dot(p.tangent2);
            const float limit = m.friction * p.normalImpulse, size = std::sqrt(t1 * t1 + t2 * t2);
            if (size > limit) {
               const float scale = size > 0 ? limit / size : 0;
               t1 *= scale;
               t2 *= scale;
            }
            p.tangentImpulse1 = t1;
            p.tangentImpulse2 = t2;
            apply(m, p, p.tangent1 * (t1 - old1) + p.tangent2 * (t2 - old2));
         }
         // the normal: pushes only, never pulls
         for (uint32_t i = 0; i < m.count; i++) {
            Point& p = _points[m.first + i];
            const float vn = relative(m, p).dot(m.normal);
            const float old = p.normalImpulse;
            p.normalImpulse = std::max(0.f, old + p.normalMass * (p.minSpeed - vn));
            apply(m, p, m.normal * (p.normalImpulse - old));
         }
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::push() {
   // Overlaps pushed apart by velocities of their own, which move the bodies this step and are then forgotten: pushing
   // by their real velocities would set them flying apart, with energy they never had.
   _pushVelocity.assign(_bodies.size(), V3());
   _pushSpin.assign(_bodies.size(), V3());
   bool any = false;
   for (const Manifold& m : _manifolds) for (uint32_t i = 0; i < m.count; i++) any |= _points[m.first + i].pushSpeed > 0;
   if (!any) return;
   for (int iteration = 0; iteration < _settings.pushIterations; iteration++) {
      for (const Manifold& m : _manifolds) {
         for (uint32_t i = 0; i < m.count; i++) {
            Point& p = _points[m.first + i];
            if (!(p.pushSpeed > 0) && !(p.pushImpulse > 0)) continue;
            const size_t b = (size_t)m.b;
            V3 v = _pushVelocity[b] + _pushSpin[b].cross(p.rB);
            if (m.a >= 0) v -= _pushVelocity[(size_t)m.a] + _pushSpin[(size_t)m.a].cross(p.rA);
            const float old = p.pushImpulse;
            p.pushImpulse = std::max(0.f, old + p.normalMass * (p.pushSpeed - v.dot(m.normal)));
            const V3 impulse = m.normal * (p.pushImpulse - old);
            if (m.a >= 0) {
               const RigidBody3D& A = _bodies[(size_t)m.a];
               _pushVelocity[(size_t)m.a] -= impulse * A.invMass;
               _pushSpin[(size_t)m.a] -= A.invInertiaWorld * p.rA.cross(impulse);
            }
            const RigidBody3D& B = _bodies[b];
            _pushVelocity[b] += impulse * B.invMass;
            _pushSpin[b] += B.invInertiaWorld * p.rB.cross(impulse);
         }
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::sleep(float dt) {
   const float slow = _settings.sleepSpeed * _settings.sleepSpeed;
   for (RigidBody3D& b : _bodies) {
      if (b.asleep || b.kinematic) continue;
      const bool still = b.velocity.dot(b.velocity) < slow && b.angularVelocity.dot(b.angularVelocity) < slow;
      b.stillFor = still ? b.stillFor + dt : 0;
   }
   // islands: bodies touching, through each other; each sleeps when all of it's been still long enough
   std::vector<size_t> parent(_bodies.size());
   std::iota(parent.begin(), parent.end(), size_t(0));
   auto root = [&](size_t i){
      while (parent[i] != i) i = parent[i] = parent[parent[i]];
      return i;
   };
   for (const Manifold& m : _manifolds) {
      // (the static world, and kinematic bodies, hold an island up, but don't join islands together)
      if (m.a < 0 || _bodies[(size_t)m.a].kinematic || _bodies[(size_t)m.b].kinematic) continue;
      const size_t ra = root((size_t)m.a), rb = root((size_t)m.b);
      if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
   }
   std::vector<char> restless(_bodies.size(), 0);
   for (size_t i = 0; i < _bodies.size(); i++) {
      if (!_bodies[i].kinematic && !_bodies[i].asleep && _bodies[i].stillFor < _settings.sleepTime) restless[root(i)] = 1;
   }
   for (size_t i = 0; i < _bodies.size(); i++) {
      RigidBody3D& b = _bodies[i];
      if (b.asleep || b.kinematic || restless[root(i)]) continue;
      b.asleep = true;
      b.velocity = {};
      b.angularVelocity = {};
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<BodyRayHit> RigidBodies3D::raycast(const V3& origin, const V3& direction, float maxT) const {
   std::optional<BodyRayHit> best;
   for (const RigidBody3D& b : _bodies) {
      const float limit = best ? best->distance : maxT;
      if (!b.bounds.rayRange(origin, direction, limit)) continue;
      for (const auto& part : b.worldParts) {
         const auto hit = part.raycast(origin, direction, best ? best->distance : maxT);
         if (hit && (!best || hit->t < best->distance)) best = BodyRayHit{b.id, b.tag, hit->t, origin + direction * hit->t, hit->normal};
      }
   }
   return best;
}
