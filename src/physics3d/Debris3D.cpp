#include "Debris3D.h"
#include <algorithm>
#include <cmath>

using namespace ReyEngine::Physics3D;

namespace {
   constexpr float MAX_STEP = 1.f / 120;  //longer frames are taken in steps of this
   constexpr int MAX_BOUNCES = 3;         //surfaces met in one step, at most
   constexpr float GROUND_GAP = 0.01f;    //this close under it, it's on the ground
   constexpr float LYING = 0.08f;         //a long piece this little upright (its axis' height, of 1) is lying down
   constexpr float REST_BOUNCE = 0.4f;    //bouncing off the ground slower than this (metres a second), it doesn't
}

/////////////////////////////////////////////////////////////////////////////////////////
Debris3D::Debris3D(const V3& center, const V3& velocity, const V3& spin, const DebrisSettings& settings)
: _settings(settings)
, _center(center)
, _velocity(velocity)
, _spin(spin)
, _longAxis(settings.halfLength > 0 ? settings.longAxis.normalize().value_or(V3()) : V3())
{}

/////////////////////////////////////////////////////////////////////////////////////////
void Debris3D::turn(float dt) {
   // each axis turned by spin × axis (small steps), then made unit and square again
   for (auto& a : _axes) a = a + _spin.cross(a) * dt;
   _axes[0] = _axes[0].normalize().value_or(V3(1, 0, 0));
   _axes[1] = (_axes[1] - _axes[0] * _axes[0].dot(_axes[1])).normalize().value_or(V3(0, 1, 0));
   _axes[2] = _axes[0].cross(_axes[1]);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Debris3D::bounceOff(const V3& n) {
   const float vn = _velocity.dot(n);
   if (vn >= 0) return; //leaving it already
   _lastHit = std::max(_lastHit, -vn);
   // the push back, and friction along the surface in proportion to it (so resting, it's only the ground's drag)
   const V3 normal = n * vn;
   V3 along = _velocity - normal;
   const float speed = along.magnitude();
   const float lost = _settings.friction * (1 + _settings.restitution) * -vn;
   if (speed > 0) along = along * (std::max(0.f, speed - lost) / speed);
   _velocity = along - normal * _settings.restitution;
   if (-vn > REST_BOUNCE) _spin = _spin * (1 - _settings.spinDamping);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Debris3D::step(const PhysicsWorld3D& world, float dt) {
   _lastHit = 0;
   if (_asleep || dt <= 0) return;
   const float r = _settings.radius;
   while (dt > 0) {
      const float h = std::min(dt, MAX_STEP);
      dt -= h;
      _velocity.y -= _settings.gravity * h;
      // along its way, bouncing off what's ahead of its centre
      float left = h;
      for (int bounce = 0; bounce < MAX_BOUNCES && left > 0; bounce++) {
         const V3 move = _velocity * left;
         const float length = move.magnitude();
         if (length <= 0) break;
         const V3 dir = move * (1 / length);
         const auto hit = world.raycast(_center, dir, length + r, _settings.mask);
         if (!hit) {
            _center = _center + move;
            break;
         }
         // up to the surface, a radius off it
         const float into = -dir.dot(hit->normal);
         const float travel = std::min(length, std::max(0.f, hit->distance - r / std::max(into, 0.25f)));
         _center = _center + dir * travel;
         left *= 1 - travel / length;
         bounceOff(hit->normal);
      }
      // What's under it (met edge on, or grazed, the way ahead misses): out of it, and off it. A long piece stands as
      // high as its lower end reaches.
      const V3 axis = getLongAxis();
      const float tilt = axis.y;
      const float clearance = std::max(r, _settings.halfLength * std::fabs(tilt));
      bool grounded = false;
      if (const auto below = world.raycast(_center, {0, -1, 0}, clearance + GROUND_GAP, _settings.mask); below && below->normal.y > 0.7f) {
         if (below->distance < clearance) _center.y += clearance - below->distance;
         bounceOff(below->normal);
         grounded = true;
      }
      const bool lying = _settings.halfLength <= 0 || std::fabs(tilt) < LYING;
      if (grounded && !lying) {
         // tipping over: turned about the level line across it, down, the faster the more upright
         const V3 across = axis.cross({0, 1, 0}).normalize().value_or(V3(1, 0, 0));
         _spin = across * (tilt > 0 ? -1.f : 1.f) * _settings.layDownSpeed * std::min(1.f, 3 * std::fabs(tilt));
      }
      if (grounded) {
         // too small a bounce to see: resting; and slowed along the ground, till it stops
         if (std::fabs(_velocity.y) < REST_BOUNCE) _velocity.y = 0;
         V3 along(_velocity.x, 0, _velocity.z);
         const float speed = along.magnitude();
         if (speed > 0) along = along * (std::max(0.f, speed - _settings.rollingDrag * h) / speed);
         _velocity = {along.x, _velocity.y, along.z};
         if (lying) _spin = _spin * std::max(0.f, 1 - 3 * h);
         if (lying && _velocity.magnitude() < _settings.sleepSpeed) {
            _velocity = {};
            _spin = {};
            _asleep = true;
            return;
         }
      }
      turn(h);
   }
}
