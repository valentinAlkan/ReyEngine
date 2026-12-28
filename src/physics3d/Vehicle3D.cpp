#include "Vehicle3D.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include "DMath.h"

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

namespace {
   constexpr float TAU = 2 * std::numbers::pi_v<float>;
   /// rays across a tread: along it (as fractions of the radius) and across it (of the width)
   constexpr std::array<float, 5> ALONG{-0.7f, -0.35f, 0, 0.35f, 0.7f};
   constexpr std::array<float, 3> ACROSS{-0.35f, 0, 0.35f};
   /// passes of the tyres' impulses a step (each wheel's grip seen with what the others have done)
   constexpr int TYRE_PASSES = 4;

   /// a turning impulse (newton metre seconds, about its axis) given to a body, as a pair of opposite pushes
   void turnBy(RigidBodies3D& bodies, BodyId id, const RigidBody3D& b, const V3& angular) {
      const float size = angular.magnitude();
      if (!(size > 1e-9f)) return;
      const V3 axis = angular / size;
      const V3 other = std::fabs(axis.y) < 0.9f ? V3(0, 1, 0) : V3(1, 0, 0);
      const V3 u = axis.cross(other).normalize().value_or(V3(1, 0, 0)); //(a unit vector across the axis)
      const V3 push = angular.cross(u); //(u × push = angular: a couple, pushed half a metre either side)
      bodies.applyImpulse(id, push, b.position + u * 0.5f, false);
      bodies.applyImpulse(id, push * -1.f, b.position - u * 0.5f, false);
   }
   /// the turning impulse that changes a body's spin about an axis (a unit vector) by so much (radians a second)
   V3 spinChange(const RigidBody3D& b, const V3& axis, float change) {
      const float give = axis.dot(b.invInertiaWorld * axis);
      return give > 1e-12f ? axis * (change / give) : V3();
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Vehicle3D::Vehicle3D(BodyId body, VehicleTuning tuning, std::vector<WheelDef> wheels, std::vector<AntiRollBar> bars)
: _body(body)
, _tuning(std::move(tuning))
, _defs(std::move(wheels))
, _bars(std::move(bars))
, _wheels(_defs.size())
, _gripScale(_defs.size(), 1.f)
, _dragScale(_defs.size(), 1.f)
, _toe(_defs.size(), 0.f)
, _rpm(_tuning.idleRpm)
{
   for (size_t i = 0; i < _defs.size(); i++) _wheels[i].extension = _defs[i].travel;
}

/////////////////////////////////////////////////////////////////////////////////////////
float Vehicle3D::torqueAt(float rpm) const {
   const auto& curve = _tuning.torqueCurve;
   if (curve.empty()) return 0;
   if (rpm <= curve.front().rpm) return curve.front().torque;
   for (size_t i = 1; i < curve.size(); i++) {
      if (rpm <= curve[i].rpm) {
         const float t = (rpm - curve[i - 1].rpm) / std::max(curve[i].rpm - curve[i - 1].rpm, 1.f);
         return curve[i - 1].torque + (curve[i].torque - curve[i - 1].torque) * t;
      }
   }
   return curve.back().torque;
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t Vehicle3D::wheelsTouching() const {
   return (size_t)std::count_if(_wheels.begin(), _wheels.end(), [](const WheelState& w){return w.touching;});
}

/////////////////////////////////////////////////////////////////////////////////////////
Vehicle3D::WheelFrame Vehicle3D::wheelFrame(const RigidBody3D& body, size_t wheel) const {
   const V3 up = body.rotation * _tuning.up, fwd = body.rotation * _tuning.forward;
   const V3 right = fwd.cross(up);
   const float steer = _wheels[wheel].steer;
   const V3 forward = fwd * DMath::cos(steer) + right * DMath::sin(steer);
   return {body.toWorld(_defs[wheel].mount) - up * _wheels[wheel].extension, forward.cross(up), up, forward};
}

/////////////////////////////////////////////////////////////////////////////////////////
void Vehicle3D::step(RigidBodies3D& bodies, const PhysicsWorld3D& world, const VehicleControls& controls, float dt, uint32_t mask) {
   const RigidBody3D* b = bodies.find(_body);
   if (!b || !(dt > 0)) return;
   const VehicleControls c{std::clamp(controls.throttle, -1.f, 1.f), std::clamp(controls.steer, -1.f, 1.f), controls.handbrake};
   const bool idle = c.throttle == 0 && c.steer == 0;
   if (b->asleep) {
      // parked and left alone: it stays asleep, its wheels still
      if (idle) {
         _speed = 0;
         _throttle = 0;
         _brake = 1;
         for (WheelState& w : _wheels) w.spin = w.skid = 0;
         return;
      }
   }
   if (!idle) bodies.wake(_body); //(driven, it's kept awake, even pushing against a wall)
   const VehicleTuning& t = _tuning;
   const V3 up = b->rotation * t.up, fwd = b->rotation * t.forward;
   const V3 right = fwd.cross(up);
   _speed = b->velocity.dot(fwd);
   const float speed = std::fabs(_speed);

   // the pedals: forward drives (or brakes, rolling back), back brakes (or reverses, stopped); neither, slow, holds it still
   float drive = 0, brake = 0;
   if (c.throttle > 0) {
      if (_speed < -1) brake = c.throttle;
      else {
         drive = c.throttle;
         if (_gear < 0) _gear = 1;
      }
   } else if (c.throttle < 0) {
      if (_speed > 1) brake = -c.throttle;
      else {
         drive = -c.throttle;
         if (_gear > 0) _gear = -1;
      }
   } else if (speed < 0.5f && !(t.tracked && c.steer != 0)) { //(tracked, it turns on the spot)
      brake = 1;
   }
   _throttle = drive;
   _brake = brake;

   // steering: less lock the faster it goes, turned into a slide by itself, and back towards straight (tracked: how hard
   // it's steered, -1 to 1)
   if (t.tracked) {
      const float rate = t.steerRate * dt;
      _steer += std::clamp(c.steer - _steer, -rate, rate);
   } else {
      float target = c.steer * t.maxSteer / (1 + speed / std::max(t.steerHalfSpeed, 0.1f));
      if (_speed > 3) target += t.counterSteer * DMath::atan2(b->velocity.dot(right), _speed);
      target = std::clamp(target, -t.maxSteer, t.maxSteer);
      const bool returning = std::fabs(target) < std::fabs(_steer) || target * _steer < 0;
      const float rate = (returning ? t.returnRate : t.steerRate) * dt;
      _steer += std::clamp(target - _steer, -rate, rate);
   }

   // the engine: as fast as the driven wheels turn it (or the torque converter lets it run); the gearbox shifts by the
   // road speed (as an automatic's output shaft has it), not by wheels spinning
   float drivenSpin = 0, drivenRadius = 0;
   int driven = 0;
   for (size_t i = 0; i < _defs.size(); i++) {
      if (!_defs[i].driven) continue;
      if (t.tracked && _trackBroken[_defs[i].mount.dot(t.forward.cross(t.up)) < 0 ? 0 : 1]) continue; //(its track off: the other has all of it)
      drivenSpin += _wheels[i].spin;
      drivenRadius += _defs[i].radius;
      driven++;
   }
   if (driven > 0) {
      drivenSpin /= (float)driven;
      drivenRadius /= (float)driven;
   }
   const auto ratioOf = [&](int gear){return (gear > 0 ? t.gears[(size_t)gear - 1] : -t.reverseGear) * t.finalDrive;};
   const float roadSpin = driven > 0 ? _speed / drivenRadius : 0;
   if (_shifting > 0) _shifting -= dt;
   else if (_gear > 0 && !t.gears.empty()) {
      const float roadRpm = roadSpin * ratioOf(_gear) * 60 / TAU;
      if (roadRpm > t.shiftUpRpm && (size_t)_gear < t.gears.size()) {
         _gear++;
         _shifting = t.shiftTime;
      } else if (_gear > 1) {
         const float lower = roadRpm * t.gears[(size_t)_gear - 2] / t.gears[(size_t)_gear - 1];
         if (roadRpm < t.shiftDownRpm + 800 * drive && lower < t.shiftUpRpm - 300) {
            _gear--;
            _shifting = t.shiftTime;
         }
      }
   }
   const float wheelRpm = drivenSpin * ratioOf(_gear) * 60 / TAU;
   const float freeRpm = t.idleRpm + (t.tracked ? std::max(drive, 0.7f * std::fabs(_steer)) : drive) * (t.stallRpm - t.idleRpm);
   _rpm = std::clamp(std::max(wheelRpm, freeRpm), t.idleRpm, t.redlineRpm + 200);
   float engineTorque = 0;
   if (_shifting <= 0) {
      if (drive > 0 && _rpm < t.redlineRpm) {
         engineTorque = torqueAt(_rpm) * drive * _power;
         if (wheelRpm < _rpm) engineTorque *= 1 + (t.converterGain - 1) * (1 - std::max(0.f, wheelRpm) / _rpm);
         // traction control: the driven wheels spinning faster than the ground passes, by more than it allows, the
         // engine's held back
         if (t.tractionControl > 0 && driven > 0) {
            const float spinning = std::fabs(drivenSpin * drivenRadius) - std::fabs(_speed);
            const float allowed = t.tractionControl * std::fabs(_speed) + 1;
            if (spinning > allowed) engineTorque *= std::max(0.25f, 1 - (spinning - allowed) / 2);
         }
      } else if (drive == 0 && wheelRpm > t.idleRpm) {
         engineTorque = -t.engineBraking * _rpm / 1000;
      }
   }
   const float wheelTorque = driven > 0 ? engineTorque * ratioOf(_gear) * t.efficiency / (float)driven : 0;

   // What turns: each wheel by itself; tracked, each side's wheels as one (its track). Tracked, steering is one track
   // driven faster and the other slower, towards the turn asked for (more if it's turning less than that), as hard as
   // trackTorque; asked for none, it's held straight.
   struct Turning {float spin = 0, inertia = 0, stop = 0;}; //(stop: spin the brake can still take off it this step)
   std::vector<Turning> turnings(t.tracked ? 2 : _defs.size());
   std::vector<size_t> turns(_defs.size());
   const V3 rightLocal = t.forward.cross(t.up);
   float halfTrack = 0;
   for (size_t i = 0; i < _defs.size(); i++) {
      const float x = _defs[i].mount.dot(rightLocal);
      turns[i] = t.tracked ? (x < 0 ? 0 : 1) : i;
      halfTrack = std::max(halfTrack, std::fabs(x));
      turnings[turns[i]].inertia += _defs[i].inertia;
      turnings[turns[i]].spin = _wheels[i].spin;
   }
   const float trackYaw = t.tracked ? _steer * t.trackTurn / (1 + speed / std::max(t.trackTurnHalfSpeed, 0.1f)) : 0; //(clockwise from above)
   if (t.tracked && drivenRadius > 0 && !(brake > 0 && c.steer == 0 && speed < 0.5f)) {
      const float turning = -b->angularVelocity.dot(up);
      const float apart = (trackYaw + (trackYaw - turning)) * halfTrack / drivenRadius; //(each track so much off their middle)
      const float now = (turnings[0].spin - turnings[1].spin) / 2;
      const float most = t.trackTorque * std::min(1.f, _power) * dt;
      for (size_t side = 0; side < 2; side++) {
         Turning& track = turnings[side];
         if (track.inertia <= 0 || _trackBroken[0] || _trackBroken[1]) continue;
         const float change = std::clamp((apart - now) * track.inertia, -most, most) / track.inertia;
         track.spin += side == 0 ? change : -change;
      }
   }

   // each wheel's spring: how high the round wheel sits over what its rays meet
   struct Touch {
      size_t wheel;
      V3 at, along, across;  //where its grip pushes; along and across the tread, on the ground
      float limitAlong, limitAcross, massAlong, massAcross;
      float pushedAlong = 0, pushedAcross = 0;
   };
   std::vector<Touch> touches;
   std::vector<V3> grounds(_defs.size());
   for (size_t i = 0; i < _defs.size(); i++) {
      const WheelDef& d = _defs[i];
      WheelState& w = _wheels[i];
      w.steer = (d.steers ? _steer : 0) + _toe[i];
      const V3 mount = b->toWorld(d.mount);
      const V3 wf = fwd * DMath::cos(w.steer) + right * DMath::sin(w.steer);
      const V3 wr = wf.cross(up);
      float best = d.travel;
      std::optional<RayHit> ground;
      for (float along : ALONG) {
         const float f = along * d.radius;
         const float depth = std::sqrt(d.radius * d.radius - f * f); //(the round wheel's bottom, so far along)
         for (float across : ACROSS) {
            const V3 from = mount + wf * f + wr * (across * d.width) + up * d.radius; //(from the top of the wheel, squeezed)
            const auto hit = world.raycast(from, up * -1.f, d.travel + d.radius * 2, mask);
            if (!hit) continue;
            const float s = hit->distance - d.radius - depth;
            if (s < best) {
               best = s;
               ground = hit;
            }
         }
      }
      w.touching = ground.has_value();
      if (!ground) {
         w.extension = d.travel;
         w.compression = w.load = w.slip = w.skid = 0;
         w.groundTag = 0;
         continue;
      }
      w.extension = std::max(best, 0.f);
      w.compression = d.travel - best;
      w.contact = ground->point;
      w.normal = ground->normal;
      w.groundTag = ground->tag;
      grounds[i] = ground->point;
      const float squeezing = -b->velocityAt(ground->point).dot(up);
      float force = d.spring * std::min(w.compression, d.travel) + t.bumpStop * std::max(0.f, w.compression - d.travel)
                  + (squeezing > 0 ? d.bump : d.rebound) * squeezing;
      w.load = std::max(force, 0.f);
   }
   // the anti-roll bars: a side squeezed more than the other pushed up harder, the other less
   for (const AntiRollBar& bar : _bars) {
      if (bar.left >= _wheels.size() || bar.right >= _wheels.size()) continue;
      WheelState& l = _wheels[bar.left];
      WheelState& r = _wheels[bar.right];
      const float shift = bar.stiffness * (l.compression - r.compression);
      if (l.touching) l.load = std::max(0.f, l.load + shift);
      if (r.touching) r.load = std::max(0.f, r.load - shift);
   }
   const float liftHeight = t.forceHeight;
   for (size_t i = 0; i < _defs.size(); i++) {
      const WheelDef& d = _defs[i];
      WheelState& w = _wheels[i];
      // the wheel's spin: driven, braked (the handbrake locks it), and slowed by its tyre rolling. With ABS, the brake
      // takes off no more spin than the tyre's grip can give back in a step (most of it: some left to steer by), so it
      // never locks.
      Turning& turning = turnings[turns[i]];
      const float inertia = turning.inertia;
      const bool linked = !(t.tracked && _trackBroken[turns[i]]); //(its track off, nothing drives or brakes it)
      turning.spin += (d.driven && linked ? wheelTorque : 0) * dt / inertia;
      const bool locked = c.handbrake && d.handbrake && linked;
      if (w.touching) w.load = std::min(w.load, b->mass * 9.81f * 8); //(no wild loads off a hard landing)
      float braked = linked ? brake * d.brakeTorque * dt / inertia : 0;
      if (t.abs > 0 && w.touching && !locked) braked = std::min(braked, (1 - t.abs) * t.grip * _gripScale[i] * w.load * dt * d.radius / inertia);
      // (what's left of the brake, after slowing the wheel, holds it against the tyre's pull, in the passes below)
      float stop = braked + ((locked ? d.brakeTorque * 4 : 0) + t.rollingResistance * (linked ? 1.f : t.bareWheelDrag) * _dragScale[i] * w.load * d.radius) * dt / inertia;
      const float slowed = std::min(stop, std::fabs(turning.spin));
      turning.spin -= std::copysign(slowed, turning.spin);
      stop -= slowed;
      if (w.touching) turning.stop += stop;
      if (!w.touching) continue;
      bodies.applyImpulse(_body, up * (w.load * dt), grounds[i], false);
      const V3 n = w.normal;
      const V3 wf = fwd * DMath::cos(w.steer) + right * DMath::sin(w.steer);
      Touch touch;
      touch.wheel = i;
      touch.along = (wf - n * wf.dot(n)).normalize().value_or(fwd);
      touch.across = touch.along.cross(n);
      touch.at = grounds[i] + up * (liftHeight * std::max(0.f, (b->position - grounds[i]).dot(up)));
      const V3 r = touch.at - b->position;
      const V3 ra = r.cross(touch.along), rc = r.cross(touch.across);
      touch.massAlong = 1 / (b->invMass + ra.dot(b->invInertiaWorld * ra));
      touch.massAcross = 1 / (b->invMass + rc.dot(b->invInertiaWorld * rc));
      const V3 v = b->velocityAt(touch.at);
      const float vAlong = v.dot(touch.along), vAcross = v.dot(touch.across);
      // its grip: sideways, by how far it slides (falling gently past its peak); along, the same at its peak
      w.slip = DMath::atan2(std::fabs(vAcross), std::max(std::fabs(vAlong), 1.f));
      float curve = 1;
      if (w.slip >= t.slideSlip) curve = t.slideGrip;
      else if (w.slip > t.peakSlip) curve = 1 + (t.slideGrip - 1) * (w.slip - t.peakSlip) / std::max(t.slideSlip - t.peakSlip, 1e-3f);
      const float most = t.grip * w.load * dt * _gripScale[i];
      touch.limitAlong = most;
      touch.limitAcross = most * curve * (locked ? t.handbrakeGrip : 1) * (t.tracked ? t.trackSideGrip : 1);
      if (most > 0) touches.push_back(touch);
   }
   // the tyres' grip: each wheel's push, along (its spin against the ground) and across (what it'd take to stop it
   // sliding), held within its friction circle; passes, so each sees what the others have done
   for (int pass = 0; pass < TYRE_PASSES; pass++) {
      for (Touch& touch : touches) {
         const WheelDef& d = _defs[touch.wheel];
         Turning& w = turnings[turns[touch.wheel]];
         const V3 v = b->velocityAt(touch.at);
         const float vAlong = v.dot(touch.along);
         float across = touch.pushedAcross - v.dot(touch.across) * touch.massAcross;
         const auto within = [&](float& along, float& side){
            if (t.tracked) {
               // (a track's cleats bite along it whatever it's scrubbed across, so it still turns a heavy tank)
               along = std::clamp(along, -touch.limitAlong, touch.limitAlong);
               side = std::clamp(side, -touch.limitAcross, touch.limitAcross);
               return;
            }
            const float a = along / touch.limitAlong, s = touch.limitAcross > 0 ? side / touch.limitAcross : (side != 0 ? 1e9f : 0);
            if (const float over = a * a + s * s; over > 1) {
               const float k = 1 / std::sqrt(over);
               along *= k;
               side *= k;
            }
         };
         // held still by its brake: the tyre's pull goes into the brake (as long as it can take it), not the wheel
         if (w.spin == 0 && w.stop > 0) {
            float along = touch.pushedAlong - vAlong * touch.massAlong;
            float side = across;
            within(along, side);
            const float react = std::fabs(along - touch.pushedAlong) * d.radius / w.inertia;
            if (react <= w.stop) {
               w.stop -= react;
               bodies.applyImpulse(_body, touch.along * (along - touch.pushedAlong) + touch.across * (side - touch.pushedAcross), touch.at, false);
               touch.pushedAlong = along;
               touch.pushedAcross = side;
               continue;
            }
         }
         // turning: its spin against the ground, the push shared between the wheel and the body
         float along = touch.pushedAlong + (w.spin * d.radius - vAlong) / (1 / touch.massAlong + d.radius * d.radius / w.inertia);
         within(along, across);
         const float giveAlong = along - touch.pushedAlong, giveAcross = across - touch.pushedAcross;
         touch.pushedAlong = along;
         touch.pushedAcross = across;
         bodies.applyImpulse(_body, touch.along * giveAlong + touch.across * giveAcross, touch.at, false);
         w.spin -= giveAlong * d.radius / w.inertia;
         const float held = std::min(w.stop, std::fabs(w.spin));
         w.spin -= std::copysign(held, w.spin);
         w.stop -= held;
      }
   }
   for (size_t i = 0; i < _defs.size(); i++) _wheels[i].spin = turnings[turns[i]].spin;
   for (const Touch& touch : touches) {
      WheelState& w = _wheels[touch.wheel];
      const V3 v = b->velocityAt(touch.at);
      const float slideAlong = w.spin * _defs[touch.wheel].radius - v.dot(touch.along), slideAcross = v.dot(touch.across);
      w.skid = std::sqrt(slideAlong * slideAlong + slideAcross * slideAcross);
   }
   for (WheelState& w : _wheels) {
      w.angle = std::fmod(w.angle + w.spin * dt, TAU);
      if (w.angle < 0) w.angle += TAU;
   }

   // the air: drag against its speed
   if (const float v2 = b->velocity.dot(b->velocity); v2 > 0) {
      const float drag = 0.5f * t.airDensity * t.dragArea * std::sqrt(v2);
      bodies.applyImpulse(_body, b->velocity * (-drag * dt), b->position, false);
   }

   const size_t touching = wheelsTouching();
   if (touching >= 2 && _trackBroken[0] != _trackBroken[1]) {
      //(a track off: whatever way the other slews it, it goes)
   } else if (touching >= 2 && speed > 2) {
      // turning faster than its wheels steer it (a slide, a spin): that much more is damped
      // (its wheels knocked out of line steer it too: the front's toe as steering, the back's against it)
      float front = 0, back = 0, frontToe = 0, backToe = 0;
      int fronts = 0, backs = 0;
      for (size_t i = 0; i < _defs.size(); i++) {
         const float at = _defs[i].mount.dot(t.forward);
         if (_defs[i].steers) {front += at; frontToe += _toe[i]; fronts++;} else {back += at; backToe += _toe[i]; backs++;}
      }
      const float wheelbase = fronts && backs ? std::max(std::fabs(front / (float)fronts - back / (float)backs), 1.f) : 3.f;
      const float steer = _steer + (fronts ? frontToe / (float)fronts : 0.f) - (backs ? backToe / (float)backs : 0.f);
      const float yaw = b->angularVelocity.dot(up);
      const float steered = t.tracked ? -trackYaw : -_speed * DMath::sin(steer) / DMath::cos(steer) / wheelbase; //(steering right turns it clockwise, seen from above)
      const float excess = yaw - steered;
      if (excess * yaw > 0) turnBy(bodies, _body, *b, spinChange(*b, up, -excess * std::min(1.f, t.yawDamping * dt)));
   } else if (touching == 0) {
      if (up.y < 0.5f && b->velocity.magnitude() < 2) {
         // stopped on its side or roof: steering rocks it, to roll it back over
         if (c.steer != 0) {
            bodies.wake(_body);
            turnBy(bodies, _body, *b, spinChange(*b, fwd, c.steer * t.rightingRate * dt));
         }
      } else if (!idle) {
         // in the air: steering turns it, the throttle its nose down (and back, up)
         turnBy(bodies, _body, *b, spinChange(*b, up, -c.steer * t.airControl * dt) + spinChange(*b, right, -c.throttle * t.airControl * dt));
      }
   }
}
