#pragma once
#include <vector>
#include "RigidBodies3D.h"

// A wheeled vehicle on a rigid body: its wheels, suspension, tyres, engine, gearbox, brakes and steering, as forces on
// the body before each step of the bodies. Maths only, and deterministic (DMath), like the rest of the physics.
//
// Realistic at its core, forgiving by tuning (as GTA's cars are): each wheel is a spring and damper under the body, its
// tyre gripping by how far it slides (sideways: grip falls off gently past its peak, never off a cliff; along: the
// wheel's spin against the ground), under one friction circle; the engine has a torque curve, a torque converter and an
// automatic gearbox. What makes it forgiving: steering that narrows with speed and centres itself, help steering into a
// slide, the yaw damped when the body turns faster than its wheels steer it, ABS, a little control in the air, rocking it
// back over when it's stopped on its side or roof, and (the game's choice) a low centre of mass and more roll inertia.
//
// Tracked (VehicleTuning::tracked), a side's wheels turn as one, its track: it steers by driving one track faster than the
// other (on the spot, one forward and one back), scrubbing its tracks round.
//
// Each wheel meets the ground by a fan of rays across its tread, each finding how high the round wheel would sit over
// what it meets, so it rolls up a kerb or a block's edge rather than dropping off it or jolting.
namespace ReyEngine::Physics3D {
   /// a wheel and its suspension
   struct WheelDef {
      V3 mount;                  //the top of its travel (its centre, its spring fully squeezed), in the body's own space
                                 //(about its centre of mass, unturned, as RigidBody3D::parts are)
      float radius = 0.39f;
      float width = 0.27f;
      float travel = 0.24f;      //how far its centre goes down from the mount, the spring let all the way out
      float spring = 60000;      //newtons a metre squeezed (from all the way out)
      float bump = 4500;         //newton seconds a metre: the damper squeezing, and coming back out
      float rebound = 6500;
      bool steers = false;
      bool driven = false;
      bool handbrake = false;    //the handbrake locks it
      float brakeTorque = 3000;  //newton metres, the brake pedal all the way down
      float inertia = 1.6f;      //kg m², the wheel, tyre, brake and its share of the axle
   };

   /// two wheels across an axle, their springs tied by a bar that resists the body rolling
   struct AntiRollBar {
      size_t left = 0, right = 1;
      float stiffness = 25000;   //newtons, for each metre one's squeezed more than the other
   };

   /// a torque curve's point: so many newton metres at so many revolutions a minute (between points: a straight line)
   struct TorquePoint {float rpm, torque;};

   struct VehicleTuning {
      V3 forward{0, 0, -1};      //the body's own forward and up (as it's added)
      V3 up{0, 1, 0};
      // engine and gearbox
      std::vector<TorquePoint> torqueCurve{{800, 300}, {1600, 500}, {2800, 500}, {3600, 420}, {4200, 330}};
      float idleRpm = 800, redlineRpm = 4200;
      float stallRpm = 2200;     //the torque converter lets the engine run this fast, the wheels still, at full throttle
      float converterGain = 1.9f; //and multiplies its torque this much then (less as the wheels catch up)
      std::vector<float> gears{3.6f, 2.09f, 1.49f, 1.0f, 0.69f, 0.58f};
      float reverseGear = 3.73f;
      float finalDrive = 3.91f;
      float efficiency = 0.85f;
      float shiftUpRpm = 3500, shiftDownRpm = 1500;
      float shiftTime = 0.25f;   //seconds without drive, changing gear
      float engineBraking = 25;  //newton metres at the engine, for each 1000 rpm, off the throttle
      // steering
      float maxSteer = 0.6f;     //radians, the front wheels' lock, standing still
      float steerHalfSpeed = 20; //m/s at which the lock's halved (and a third at twice that...)
      float steerRate = 2.5f;    //radians a second the wheels turn
      float returnRate = 4;      //and come back towards straight
      float counterSteer = 0.5f; //of the body's slide angle the front wheels are turned into it, by themselves
      // tyres
      float grip = 1.1f;         //at its peak (times the load): sideways and along
      float peakSlip = 0.14f;    //radians the tyre slides sideways at its peak grip
      float slideSlip = 0.5f;    //and past this, it grips only slideGrip of its peak
      float slideGrip = 0.8f;
      float handbrakeGrip = 0.55f; //a locked wheel's sideways grip, of its usual (so the back slides)
      float tractionControl = 0.2f; //the driven wheels let spin this much faster than the ground passes (and 1 m/s), at most (0: none)
      float abs = 0.15f;         //braking, a wheel's held to turning at least this much less than the ground passes (0: no ABS)
      float rollingResistance = 0.015f; //times the load
      float forceHeight = 0.3f;  //the tyres' grip pushes this far from the ground towards the centre of mass (0: at the ground, real)
      float bumpStop = 400000;   //newtons a metre squeezed past its travel
      // the body
      float dragArea = 1.1f;     //square metres (drag coefficient times frontal area)
      float airDensity = 1.2f;
      float yawDamping = 3;      //how hard a body turning faster than its wheels steer it is slowed (per second)
      float airControl = 1.2f;   //radians a second, each second, steering and throttle turn it in the air
      float rightingRate = 20;   //and stopped on its side or roof, steering rocks it (radians a second, each second)
      // tracks (its wheels all alike: as big, driven and braked): those left of its middle one track, those right the other
      bool tracked = false;
      float trackTurn = 0.8f;    //radians a second it turns at full steering, on the spot
      float trackTurnHalfSpeed = 9; //m/s at which that's halved
      float trackTorque = 90000; //newton metres at most speeding one track up, and slowing the other, to steer
      float trackSideGrip = 0.45f; //of its grip, across a track (what turning scrubs it against)
      float bareWheelDrag = 5;      //its track off, a side's wheels dig in: how many times the drag they roll with on it
   };

   /// what the driver does
   struct VehicleControls {
      float throttle = 0;        //-1 to 1: forward is the accelerator, back the brake (moving forward) or reverse
      float steer = 0;           //-1 (left) to 1 (right)
      bool handbrake = false;
   };

   /// a wheel, as it is
   struct WheelState {
      bool touching = false;
      float extension = 0;       //its centre this far down from its mount
      float compression = 0;     //its spring squeezed this far from all the way out
      float load = 0;            //newtons, on the ground
      float spin = 0;            //radians a second, forward
      float angle = 0;           //radians it's turned, forward (in [0, 2 pi))
      float steer = 0;           //radians, to the right
      float slip = 0;            //radians it's sliding sideways
      float skid = 0;            //m/s its tread's sliding over the ground (sideways and along)
      V3 contact, normal;        //where it touches (in the world), and the ground's normal
      uint64_t groundTag = 0;    //what it's on (the collider's tag)
   };

   class Vehicle3D {
   public:
      Vehicle3D(BodyId body, VehicleTuning tuning, std::vector<WheelDef> wheels, std::vector<AntiRollBar> bars = {});
      /// its forces for a step of dt seconds, given to its body before the bodies step; the ground's what the world's
      /// layers in mask are
      void step(RigidBodies3D& bodies, const PhysicsWorld3D& world, const VehicleControls& controls, float dt, uint32_t mask = ALL_LAYERS);

      [[nodiscard]] BodyId body() const {return _body;}
      [[nodiscard]] const VehicleTuning& tuning() const {return _tuning;}
      void setTuning(const VehicleTuning& tuning){_tuning = tuning;}
      [[nodiscard]] const std::vector<WheelDef>& wheelDefs() const {return _defs;}
      [[nodiscard]] const std::vector<WheelState>& wheels() const {return _wheels;}
      /// a wheel's centre, and its axes (right along its axle, up, forward along its tread: steered), in the world
      struct WheelFrame {V3 centre, right, up, forward;};
      [[nodiscard]] WheelFrame wheelFrame(const RigidBody3D& body, size_t wheel) const;
      [[nodiscard]] float rpm() const {return _rpm;}
      /// the gear it's in: 1 up, or -1 reverse
      [[nodiscard]] int gear() const {return _gear;}
      [[nodiscard]] float throttle() const {return _throttle;}   //the accelerator, 0 to 1, as it's used
      [[nodiscard]] float braking() const {return _brake;}       //the brake, 0 to 1
      [[nodiscard]] float steering() const {return _steer;}      //radians, to the right
      /// m/s, forward (backward: less than 0), as it was at the step's start
      [[nodiscard]] float speed() const {return _speed;}
      [[nodiscard]] size_t wheelsTouching() const;
      /// something it does through its parts going wrong (a tyre punctured, an engine shot): these are the game's to set
      void setPowerScale(float scale){_power = scale;}
      void setWheelGrip(size_t wheel, float scale){if (wheel < _gripScale.size()) _gripScale[wheel] = scale;}
      /// how big a wheel is where it meets the ground (a flat tyre's on its rim: smaller, so it sits lower)
      void setWheelRadius(size_t wheel, float radius){if (wheel < _defs.size()) _defs[wheel].radius = radius;}
      /// where a wheel's mounted (in the body's own space, as WheelDef::mount): lower, the body settles onto it (a wheel on
      /// its bare rim, smaller than its spring hangs it, reaching the road)
      void setWheelMount(size_t wheel, const V3& mount){if (wheel < _defs.size()) _defs[wheel].mount = mount;}
      /// its rolling resistance, times the tuning's (a flat tyre's dragged)
      void setWheelDrag(size_t wheel, float scale){if (wheel < _dragScale.size()) _dragScale[wheel] = scale;}
      /// how far a wheel's knocked out of line (radians, to the right, as steering is): turned so always, steering or not
      /// (a bent suspension arm, a crash), so it scrubs and pulls
      void setWheelToe(size_t wheel, float radians){if (wheel < _toe.size()) _toe[wheel] = radians;}
      /// a track off (tracked): that side's wheels roll free, not driven, braked or steered with (left: 0, right: 1)
      void setTrackBroken(size_t side, bool broken){if (side < 2) _trackBroken[side] = broken;}
      [[nodiscard]] bool trackBroken(size_t side) const {return side < 2 && _trackBroken[side];}
      [[nodiscard]] float wheelToe(size_t wheel) const {return wheel < _toe.size() ? _toe[wheel] : 0.f;}
   private:
      BodyId _body;
      VehicleTuning _tuning;
      std::vector<WheelDef> _defs;
      std::vector<AntiRollBar> _bars;
      std::vector<WheelState> _wheels;
      std::vector<float> _gripScale, _dragScale, _toe;
      float _rpm = 0, _steer = 0, _speed = 0, _throttle = 0, _brake = 0, _shifting = 0, _power = 1;
      int _gear = 1;
      bool _trackBroken[2] = {false, false};
      [[nodiscard]] float torqueAt(float rpm) const;
   };
}
