#include "RigidBodies3D.h"
#include <algorithm>
#include <limits>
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

   V3 column(const Mat3& m, int i){return i == 0 ? V3(m.r0.x, m.r1.x, m.r2.x) : i == 1 ? V3(m.r0.y, m.r1.y, m.r2.y) : V3(m.r0.z, m.r1.z, m.r2.z);}
   /// a limit's no limit, this far round or more
   constexpr float UNLIMITED = 3.14f;

   /// Whether a contact with a static triangle is only with the side of a low lip: pushed off sideways more than up, and
   /// the triangle's top no higher than `most` over the solid's underside at each point they touch (BodyDef::ridesOver)
   bool lowLip(const Triangle& t, const ConvexHull3D& solid, const ContactManifold& found, float most){
      constexpr float STEEP = 0.7f, UNDERSIDE = -0.5f; //(a normal's y: a side's under the one, an underside's under the other)
      if (std::fabs(found.normal.y) >= STEEP) return false;
      const float top = std::max({t.a.y, t.b.y, t.c.y});
      for (uint32_t i = 0; i < found.count; i++) {
         const V3& p = found.points[i].point;
         float under = -std::numeric_limits<float>::max();
         for (const auto& f : solid.faces) {
            if (f.normal.y < UNDERSIDE) under = std::max(under, (f.offset - f.normal.x * p.x - f.normal.z * p.z) / f.normal.y);
         }
         if (top > under + most) return false; //(no underside: none's low)
      }
      return found.count > 0;
   }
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
   if (body.worldParts.size() != body.parts.size()) body.worldParts = body.parts;
   body.partBounds.resize(body.parts.size());
   body.bounds = Aabb();
   for (size_t i = 0; i < body.parts.size(); i++) {
      body.parts[i].transformInto(body.worldParts[i], body.rotation, body.position);
      body.partBounds[i] = body.worldParts[i].bounds();
      body.bounds.add(body.partBounds[i]);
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
   const V3 center = def.centreOfMass.value_or(weighted / volume);
   const float density = def.mass > 0 ? def.mass / volume : def.density;
   Mat3 moment = Mat3::zero();
   for (const auto& part : def.parts) {
      const V3 d = part.centroid() - center;
      moment = moment + part.secondMoment() + Mat3::outer(d, d) * part.volume();
   }
   Mat3 inertia = (Mat3::diagonal({moment.trace(), moment.trace(), moment.trace()}) - moment) * density;
   if (def.inertiaScale != V3(1, 1, 1)) {
      // scaled about each axis: D I D, D the scales' square roots (each axis's moment times its scale)
      const Mat3 d = Mat3::diagonal({std::sqrt(def.inertiaScale.x), std::sqrt(def.inertiaScale.y), std::sqrt(def.inertiaScale.z)});
      inertia = d * inertia * d;
   }

   RigidBody3D body;
   body.id = _nextId++;
   body.tag = def.tag;
   for (const auto& part : def.parts) body.parts.push_back(part.transformed(Mat3(), center * -1.f));
   body.mass = volume * density;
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
   body.rolling = def.rolling;
   body.ridesOver = def.ridesOver;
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
   std::erase_if(_joints, [id](const Joint3D& j){return j.a == id || j.b == id;});
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::clear() {
   _bodies.clear();
   _joints.clear();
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
bool RigidBodies3D::setContact(BodyId id, float friction, float restitution, float rolling) {
   const int i = indexOf(id);
   if (i < 0) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.friction = friction;
   b.restitution = restitution;
   b.rolling = rolling;
   return true;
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
bool RigidBodies3D::place(BodyId id, const Mat3& rotation, const V3& translation, const V3& velocity, const V3& angularVelocity) {
   const int i = indexOf(id);
   if (i < 0) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.position = b.targetPosition = rotation * b.addedAt + translation;
   b.orientation = b.targetOrientation = Quat::fromMatrix(rotation);
   b.velocity = b.kinematic ? V3() : velocity;
   b.angularVelocity = b.kinematic ? V3() : angularVelocity;
   refresh(b);
   std::erase_if(_cache, [id](const Cached& c){return c.key.a == id || c.key.b == id;}); //(where it touched is no good)
   if (!b.kinematic) wakeAt((size_t)i);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::reshape(BodyId id, std::vector<ConvexHull3D> parts) {
   const int i = indexOf(id);
   if (i < 0 || parts.empty()) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.parts = std::move(parts);
   b.worldParts.clear();
   refresh(b);
   std::erase_if(_cache, [id](const Cached& c){return c.key.a == id || c.key.b == id;}); //(where it touched is no good)
   wakeAt((size_t)i);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::movePart(BodyId id, size_t part, ConvexHull3D to) {
   const int i = indexOf(id);
   if (i < 0 || part >= _bodies[(size_t)i].parts.size()) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   b.parts[part] = std::move(to);
   if (part < b.worldParts.size()) b.worldParts[part] = b.parts[part]; //(it may have other vertices)
   refresh(b);
   if (b.asleep) wakeAt((size_t)i);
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
JointId RigidBodies3D::addJoint(const JointDef& def) {
   const int ia = indexOf(def.a), ib = indexOf(def.b);
   if (ia < 0 || ib < 0 || ia == ib) return NO_JOINT;
   const RigidBody3D& A = _bodies[(size_t)ia];
   const RigidBody3D& B = _bodies[(size_t)ib];
   if (A.kinematic && B.kinematic) return NO_JOINT;
   Joint3D j;
   j.id = _nextJoint++;
   j.a = def.a;
   j.b = def.b;
   j.kind = def.kind;
   j.anchorA = A.rotation.transposed() * (def.anchorA - A.position);
   j.anchorB = B.rotation.transposed() * (def.anchorB - B.position);
   j.frameA = A.rotation.transposed() * def.frameA;
   j.frameB = B.rotation.transposed() * def.frameB;
   j.swing = def.swing;
   j.twistLow = def.twistLow;
   j.twistHigh = def.twistHigh;
   _joints.push_back(j);
   wakeAt((size_t)ia);
   wakeAt((size_t)ib);
   return j.id;
}

bool RigidBodies3D::removeJoint(JointId id) {
   auto it = std::lower_bound(_joints.begin(), _joints.end(), id, [](const Joint3D& j, JointId i){return j.id < i;});
   if (it == _joints.end() || it->id != id) return false;
   wake(it->a);
   wake(it->b);
   _joints.erase(it);
   return true;
}

const Joint3D* RigidBodies3D::findJoint(JointId id) const {
   auto it = std::lower_bound(_joints.begin(), _joints.end(), id, [](const Joint3D& j, JointId i){return j.id < i;});
   return it != _joints.end() && it->id == id ? &*it : nullptr;
}

void RigidBodies3D::measure(const Joint3D& j, V3& pA, V3& pB, Mat3& fA, Mat3& fB, float& swing, float& twist) const {
   const RigidBody3D& A = _bodies[(size_t)indexOf(j.a)];
   const RigidBody3D& B = _bodies[(size_t)indexOf(j.b)];
   pA = A.toWorld(j.anchorA);
   pB = B.toWorld(j.anchorB);
   fA = A.rotation * j.frameA;
   fB = B.rotation * j.frameB;
   // B's axes in A's: the turn between them, as a swing of x and a twist about it
   Quat q = Quat::fromMatrix(fA.transposed() * fB);
   if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
   twist = 2 * DMath::atan2(q.x, q.w);
   const V3 xA = column(fA, 0), xB = column(fB, 0);
   swing = DMath::atan2(xA.cross(xB).magnitude(), xA.dot(xB));
}

JointAngles RigidBodies3D::angles(JointId id) const {
   const Joint3D* j = findJoint(id);
   if (!j) return {};
   V3 pA, pB;
   Mat3 fA, fB;
   JointAngles out;
   measure(*j, pA, pB, fA, fB, out.swing, out.twist);
   out.apart = (pB - pA).magnitude();
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::setDrive(JointId id, const JointDrive& drive) {
   for (Joint3D& j : _joints) {
      if (j.id != id) continue;
      j.drive = drive;
      if (drive.maxTorque <= 0) j.impulses[5] = j.impulses[6] = j.impulses[7] = 0;
      wakeAt((size_t)indexOf(j.a));
      wakeAt((size_t)indexOf(j.b));
      return true;
   }
   return false;
}

Quat RigidBodies3D::relative(JointId id) const {
   const Joint3D* j = findJoint(id);
   if (!j) return {};
   V3 pA, pB;
   Mat3 fA, fB;
   float swing, twist;
   measure(*j, pA, pB, fA, fB, swing, twist);
   return Quat::fromMatrix(fA.transposed() * fB);
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::prepareJoints(float dt) {
   _jointSteps.clear();
   _jointRows.clear();
   const float correct = _settings.jointCorrection / dt;
   for (size_t ji = 0; ji < _joints.size(); ji++) {
      Joint3D& j = _joints[ji];
      const int ia = indexOf(j.a), ib = indexOf(j.b);
      RigidBody3D& A = _bodies[(size_t)ia];
      RigidBody3D& B = _bodies[(size_t)ib];
      if (A.asleep && B.asleep) continue;
      V3 pA, pB;
      Mat3 fA, fB;
      float swing, twist;
      measure(j, pA, pB, fA, fB, swing, twist);
      JointStep step;
      step.joint = ji;
      step.a = ia;
      step.b = ib;
      step.rA = pA - A.position;
      step.rB = pB - B.position;
      // the point: its 3x3 effective mass, column by column
      auto k = [&](const V3& e){
         return e * (A.invMass + B.invMass) + (A.invInertiaWorld * step.rA.cross(e)).cross(step.rA) + (B.invInertiaWorld * step.rB.cross(e)).cross(step.rB);
      };
      step.pointMass = Mat3::columns(k({1, 0, 0}), k({0, 1, 0}), k({0, 0, 1})).inverse().value_or(Mat3::zero());
      step.pointPush = (pA - pB) * correct;
      step.first = (uint32_t)_jointRows.size();
      std::array<bool, 8> used{};
      auto row = [&](const V3& axis, float speed, float pushSpeed, int bound, int slot, float most = 0){
         const float k = axis.dot(A.invInertiaWorld * axis) + axis.dot(B.invInertiaWorld * axis);
         if (!(k > 0)) return;
         _jointRows.push_back({axis, 1 / k, speed, pushSpeed, bound, slot, most});
         used[(size_t)slot] = true;
      };
      const V3 xA = column(fA, 0), xB = column(fB, 0);
      if (j.kind == JointKind::HINGE) {
         // only about its axis: not about the two across it (and the axes put back in line)
         const V3 out = xA.cross(xB);
         const V3 y = column(fA, 1), z = column(fA, 2);
         row(y, 0, -out.dot(y) * correct, 0, 0);
         row(z, 0, -out.dot(z) * correct, 0, 1);
      } else if (j.swing < UNLIMITED && swing > 1e-4f) {
         // swung no further than its cone
         const V3 n = xA.cross(xB).normalize().value_or(column(fA, 1));
         row(n, std::max(0.f, j.swing - swing) / dt, (j.swing - swing) * correct, 1, 2);
      }
      // twisted (a hinge: turned) within its range
      const V3 t = j.kind == JointKind::HINGE ? xA : (xA + xB).normalize().value_or(xA);
      if (j.twistHigh < UNLIMITED) row(t, std::max(0.f, j.twistHigh - twist) / dt, (j.twistHigh - twist) * correct, 1, 3);
      if (j.twistLow > -UNLIMITED) row(t, std::min(0.f, j.twistLow - twist) / dt, (j.twistLow - twist) * correct, -1, 4);
      // its motor: turned towards its target, as fast as it's off, no harder than it can push (about A's three axes)
      if (j.drive.maxTorque > 0) {
         Quat off = j.drive.target * Quat::fromMatrix(fA.transposed() * fB).conjugate(); //(in A's axes)
         if (off.w < 0) off = {-off.w, -off.x, -off.y, -off.z};
         const V3 v(off.x, off.y, off.z);
         const float s = v.magnitude();
         const V3 turnA = s > 1e-6f ? v * (2 * DMath::atan2(s, off.w) / s) : v * 2;
         const V3 turn = fA * turnA;
         const float most = j.drive.maxTorque * dt;
         for (int k = 0; k < 3; k++) {
            const V3 axis = column(fA, k);
            row(axis, turn.dot(axis) * j.drive.rate, 0, 0, 5 + k, most);
         }
      }
      step.count = (uint32_t)_jointRows.size() - step.first;
      // warm start: last step's pushes, again (none for a row not there this step)
      for (size_t s = 0; s < used.size(); s++) if (!used[s]) j.impulses[s] = 0;
      const V3 p = j.pointImpulse;
      A.velocity -= p * A.invMass;
      A.angularVelocity -= A.invInertiaWorld * step.rA.cross(p);
      B.velocity += p * B.invMass;
      B.angularVelocity += B.invInertiaWorld * step.rB.cross(p);
      for (uint32_t r = step.first; r < step.first + step.count; r++) {
         const V3 turn = _jointRows[r].axis * j.impulses[(size_t)_jointRows[r].slot];
         A.angularVelocity -= A.invInertiaWorld * turn;
         B.angularVelocity += B.invInertiaWorld * turn;
      }
      _jointSteps.push_back(step);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::solveJoints() {
   for (const JointStep& s : _jointSteps) {
      Joint3D& j = _joints[s.joint];
      RigidBody3D& A = _bodies[(size_t)s.a];
      RigidBody3D& B = _bodies[(size_t)s.b];
      for (uint32_t r = s.first; r < s.first + s.count; r++) {
         const JointRow& row = _jointRows[r];
         const float speed = (B.angularVelocity - A.angularVelocity).dot(row.axis);
         float& total = j.impulses[(size_t)row.slot];
         const float old = total;
         total = old - row.mass * (speed - row.speed);
         if (row.bound > 0) total = std::min(total, 0.f);
         if (row.bound < 0) total = std::max(total, 0.f);
         if (row.most > 0) total = std::clamp(total, -row.most, row.most);
         const V3 turn = row.axis * (total - old);
         A.angularVelocity -= A.invInertiaWorld * turn;
         B.angularVelocity += B.invInertiaWorld * turn;
      }
      // the point, last: it matters most
      const V3 relative = B.velocity + B.angularVelocity.cross(s.rB) - A.velocity - A.angularVelocity.cross(s.rA);
      const V3 p = s.pointMass * (relative * -1.f);
      j.pointImpulse += p;
      A.velocity -= p * A.invMass;
      A.angularVelocity -= A.invInertiaWorld * s.rA.cross(p);
      B.velocity += p * B.invMass;
      B.angularVelocity += B.invInertiaWorld * s.rB.cross(p);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void RigidBodies3D::pushJoints() {
   for (JointStep& s : _jointSteps) {
      const size_t a = (size_t)s.a, b = (size_t)s.b;
      const RigidBody3D& A = _bodies[a];
      const RigidBody3D& B = _bodies[b];
      for (uint32_t r = s.first; r < s.first + s.count; r++) {
         JointRow& row = _jointRows[r];
         if (row.most > 0) continue; //(a motor pushes, but doesn't put things back where they were)
         const float speed = (_pushSpin[b] - _pushSpin[a]).dot(row.axis);
         const float old = row.pushImpulse;
         row.pushImpulse = old - row.mass * (speed - row.pushSpeed);
         if (row.bound > 0) row.pushImpulse = std::min(row.pushImpulse, 0.f);
         if (row.bound < 0) row.pushImpulse = std::max(row.pushImpulse, 0.f);
         const V3 turn = row.axis * (row.pushImpulse - old);
         _pushSpin[a] -= A.invInertiaWorld * turn;
         _pushSpin[b] += B.invInertiaWorld * turn;
      }
      const V3 relative = _pushVelocity[b] + _pushSpin[b].cross(s.rB) - _pushVelocity[a] - _pushSpin[a].cross(s.rA);
      const V3 p = s.pointMass * (s.pointPush - relative);
      _pushVelocity[a] -= p * A.invMass;
      _pushSpin[a] -= A.invInertiaWorld * s.rA.cross(p);
      _pushVelocity[b] += p * B.invMass;
      _pushSpin[b] += B.invInertiaWorld * s.rB.cross(p);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
bool RigidBodies3D::applyImpulse(BodyId id, const V3& impulse, const V3& at, bool wake) {
   const int i = indexOf(id);
   if (i < 0) return false;
   RigidBody3D& b = _bodies[(size_t)i];
   if (!wake && b.asleep) return false;
   b.velocity += impulse * b.invMass;
   b.angularVelocity += b.invInertiaWorld * (at - b.position).cross(impulse);
   if (wake) wakeAt((size_t)i);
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
   // joined: one awake wakes the other
   for (const Joint3D& j : _joints) {
      const int ia = indexOf(j.a), ib = indexOf(j.b);
      if (_bodies[(size_t)ia].kinematic || _bodies[(size_t)ib].kinematic) continue; //(as still as it's moved)
      if (_bodies[(size_t)ia].asleep != _bodies[(size_t)ib].asleep) {
         wakeAt((size_t)ia);
         wakeAt((size_t)ib);
      }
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
   prepareJoints(dt);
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
   // joined bodies don't meet: the joint holds them as they're meant to be
   std::vector<std::pair<BodyId, BodyId>> joined;
   joined.reserve(_joints.size());
   for (const Joint3D& j : _joints) joined.emplace_back(std::min(j.a, j.b), std::max(j.a, j.b));
   std::sort(joined.begin(), joined.end());
   auto areJoined = [&joined](BodyId p, BodyId q){return std::binary_search(joined.begin(), joined.end(), std::make_pair(std::min(p, q), std::max(p, q)));};
   for (size_t oi = 0; oi < order.size(); oi++) {
      const RigidBody3D& x = _bodies[order[oi]];
      const float reachX = margin + lookahead(x, dt);
      for (size_t oj = oi + 1; oj < order.size(); oj++) {
         const RigidBody3D& y = _bodies[order[oj]];
         const float reach = reachX + lookahead(y, dt);
         if (y.bounds.lo.x > x.bounds.hi.x + reach) break;
         if ((x.asleep && y.asleep) || (x.kinematic && y.kinematic) || (x.group && x.group == y.group)) continue;
         if (!x.bounds.grown(reach).overlaps(y.bounds)) continue;
         if (!joined.empty() && areJoined(x.id, y.id)) continue;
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
            if (!x.partBounds[pa].grown(reach).overlaps(y.partBounds[pb])) continue;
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
            if (!b.partBounds[p].grown(reach).overlaps(tb)) continue;
            if (auto found = collide(triangle, _statics->activeEdges(t), b.worldParts[p], reach)) {
               if (b.ridesOver > 0 && lowLip(triangle, b.worldParts[p], *found, b.ridesOver)) continue;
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
   m.rolling = A ? std::max(A->rolling, B.rolling) : B.rolling;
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
      solveJoints();
      for (Manifold& m : _manifolds) {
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
         // rolling: held back, no harder than the normal push allows
         if (m.rolling > 0) {
            RigidBody3D& B = _bodies[(size_t)m.b];
            RigidBody3D* A = m.a < 0 ? nullptr : &_bodies[(size_t)m.a];
            const V3 turning = B.angularVelocity - (A ? A->angularVelocity : V3());
            const float speed = turning.magnitude();
            if (speed < 1e-6f) continue;
            const V3 axis = turning / speed;
            const float eases = (B.invInertiaWorld * axis).dot(axis) + (A ? (A->invInertiaWorld * axis).dot(axis) : 0);
            if (!(eases > 0)) continue;
            float pushed = 0;
            for (uint32_t i = 0; i < m.count; i++) pushed += _points[m.first + i].normalImpulse;
            const V3 old = m.rollingImpulse;
            V3 now = old - turning / eases;
            const float limit = m.rolling * pushed, size = now.magnitude();
            if (size > limit) now = now * (limit / size);
            m.rollingImpulse = now;
            B.angularVelocity += B.invInertiaWorld * (now - old);
            if (A) A->angularVelocity -= A->invInertiaWorld * (now - old);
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
   if (!any && _jointSteps.empty()) return;
   for (int iteration = 0; iteration < _settings.pushIterations; iteration++) {
      pushJoints();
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
   for (const Joint3D& j : _joints) {
      if (_bodies[(size_t)indexOf(j.a)].kinematic || _bodies[(size_t)indexOf(j.b)].kinematic) continue;
      const size_t ra = root((size_t)indexOf(j.a)), rb = root((size_t)indexOf(j.b));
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
std::optional<BodyRayHit> RigidBodies3D::raycast(const V3& origin, const V3& direction, float maxT, uint64_t ignoreTags) const {
   std::optional<BodyRayHit> best;
   for (const RigidBody3D& b : _bodies) {
      if (b.tag & ignoreTags) continue;
      const float limit = best ? best->distance : maxT;
      if (!b.bounds.rayRange(origin, direction, limit)) continue;
      for (const auto& part : b.worldParts) {
         const auto hit = part.raycast(origin, direction, best ? best->distance : maxT);
         if (hit && (!best || hit->t < best->distance)) best = BodyRayHit{b.id, b.tag, hit->t, origin + direction * hit->t, hit->normal};
      }
   }
   return best;
}
