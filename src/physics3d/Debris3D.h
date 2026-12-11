#pragma once
#include <array>
#include "PhysicsWorld3D.h"

namespace ReyEngine::Physics3D {
   struct DebrisSettings {
      float radius = 0.1f;          //it's met as a ball this big, about its centre
      float gravity = 9.81f;        //down, metres a second a second
      float restitution = 0.3f;     //of its speed into a surface, how much it bounces back
      float friction = 0.5f;        //along a surface, speed a bounce takes off, for its speed into it
      float rollingDrag = 4;        //on the ground, its speed along it lost a second (metres a second)
      float spinDamping = 0.4f;     //of its spin, how much each bounce takes off
      float sleepSpeed = 0.12f;     //slower than this on the ground, it settles and stops
      uint32_t mask = ALL_LAYERS;   //what it bounces off
      /// A long piece (an arm, a plank): its length along this axis (as it starts, in world space; zero for a ball), half
      /// of it each way of its centre. On the ground, it tips over to lie along it, its ends kept out of the ground.
      V3 longAxis;
      float halfLength = 0;
      float layDownSpeed = 5;       //radians a second it tips over at, on the ground
   };

   /// A loose piece thrown about for show (a gib, a shell casing, rubble): it falls, tumbles, bounces off the world's
   /// static colliders (by raycasts, as a ball, so it's cheap), slides to a stop and settles. Nothing is pushed by it and
   /// it pushes nothing: it's not the simulation's, and needs no fixed step (give it the frame's).
   class Debris3D {
   public:
      Debris3D(const V3& center, const V3& velocity, const V3& spin, const DebrisSettings& settings = {});
      void step(const PhysicsWorld3D& world, float dt);
      [[nodiscard]] const V3& getCenter() const {return _center;}
      [[nodiscard]] const V3& getVelocity() const {return _velocity;}
      /// how it's turned: its axes (unit, at right angles) in world space; at first the world's
      [[nodiscard]] const std::array<V3, 3>& getAxes() const {return _axes;}
      /// where a point that was at local, relative to where it started, is now
      [[nodiscard]] V3 point(const V3& fromStart) const {return _center + _axes[0] * fromStart.x + _axes[1] * fromStart.y + _axes[2] * fromStart.z;}
      [[nodiscard]] bool isAsleep() const {return _asleep;}
      /// how hard it struck something in its last step: its speed into the surface (0: it struck nothing), for a sound
      /// (asleep, it isn't stepped: this is still the step it fell asleep in)
      [[nodiscard]] float getLastHit() const {return _lastHit;}
      /// to look again at what's under it, when that may have gone (it sleeps again at once if it's still held)
      void wake() {_asleep = false;}
      /// pushed: its speed changed by this much, at once (a blast throwing it); it wakes
      void push(const V3& change) {_velocity = _velocity + change; _asleep = false;}
      /// its long axis now (unit; zero for a ball)
      [[nodiscard]] V3 getLongAxis() const {return point(_longAxis) - _center;}
      [[nodiscard]] const DebrisSettings& getSettings() const {return _settings;}
   private:
      void turn(float dt);
      /// off a surface facing n, if it's going into it
      void bounceOff(const V3& n);
      DebrisSettings _settings;
      V3 _center, _velocity, _spin;   //spin: radians a second, about its axis
      std::array<V3, 3> _axes{V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
      V3 _longAxis;                   //unit, as it started
      bool _asleep = false;
      float _lastHit = 0;
   };
}
