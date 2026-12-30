#pragma once
#include <cstdint>
#include <vector>
#include "RigidMath3D.h"

// A body that crumples (a vehicle's frame and panels): a lattice of point masses (nodes) joined by beams, each stiff
// till it's loaded past its yield, then giving way for good (its rest length changes: plastic), torn stretched past so
// far, and crushed solid squeezed past so far (yielding no more, so the load goes on to what's behind it). Maths only,
// and deterministic (only +, -, *, / and sqrt), like the rest of the physics.
//
// It's worked out only through a crash, in the body's own space: the rigid body it belongs to does the moving, and this
// says what shape it's left in. A crash (strike): what it meets comes at it along one way at a closing speed (the
// change in speed the crash made), as a surface stopping each node so far along that way (the game finds it: where a
// ray from the node meets the obstacle). Its nodes run into that, each with its mass, the beams giving way, till the
// lattice as a whole no longer closes on it; the rigid motion it picked up meanwhile (moving on, turning) is taken out,
// so what's left is only how it's bent. The energy its beams took giving way is absorbed(). Stepped by XPBD (positions,
// with compliance) in small substeps, so it's stable however stiff its beams; a crash can be stepped a little at a
// time (its shape so far shown meanwhile), about as fast as it happens.
namespace ReyEngine::Physics3D {
   struct CrumpleBeam {
      uint32_t a = 0, b = 0;
      float stiffness = 1e7f;    //newtons a metre stretched or squeezed (elastic)
      float yield = 1e4f;        //newtons it carries before it gives way
   };

   struct CrumpleDef {
      std::vector<V3> nodes;      //where each is, as made (its own space)
      std::vector<float> masses;  //kg each (more than 0)
      std::vector<CrumpleBeam> beams;
      float tear = 0.5f;          //a beam stretched for good past this much more than its length as made tears
      float solid = 0.3f;         //squeezed for good to this much of its length as made, it's crushed solid
      float substep = 1.f / 4000; //seconds
      float friction = 0.5f;      //how much of a node's sliding along what it's against is held back, each substep
      float longest = 0.4f;       //seconds a crash is followed at most
   };

   /// A lattice on a grid (the usual way to make one): grid points inside any of some boxes are nodes, each joined to
   /// its 26 neighbours that are. It also says how any point of the body (as made) is moved by the lattice's bending,
   /// for drawing a model bent as it is and finding where its parts have been pushed: trilinearly between the moves of
   /// the grid points about it, a grid point without a node taking its nearest node's move, a point off the grid its
   /// nearest grid cell's.
   struct CrumpleGrid {
      V3 origin;                  //grid point (0, 0, 0)
      float spacing = 0.3f;      //(as asked for)
      V3 step;                   //between grid points along each axis (as near spacing as spreads them evenly)
      int nx = 0, ny = 0, nz = 0;
      std::vector<int32_t> node;  //each grid point's node (-1: none), x fastest, then y, then z
      std::vector<uint32_t> near; //each grid point's nearest node (its own, if it has one)
      std::vector<V3> places;     //each node's place, as made
      std::vector<std::pair<uint32_t, uint32_t>> joins; //neighbouring nodes, each pair once
      /// the grid over boxes (grown by half its spacing, so what's in them is between grid points)
      [[nodiscard]] static CrumpleGrid over(const std::vector<Aabb>& boxes, float spacing);
      [[nodiscard]] size_t points() const {return node.size();}
      [[nodiscard]] size_t at(int x, int y, int z) const {return (size_t)x + (size_t)nx * ((size_t)y + (size_t)ny * (size_t)z);}
      /// where a point (as made) is now, the nodes bent to bent (as places)
      [[nodiscard]] V3 moved(const std::vector<V3>& bent, const V3& p) const;
   };

   class Crumple3D {
   public:
      explicit Crumple3D(CrumpleDef def);
      /// A crash: struck by something coming at it along into (a unit vector in its own space: the way it's pushed) at
      /// speed (m/s, closing). stops: for each node, how far along -into (its place's dot product with -into, as it's
      /// bent now) it can go before it meets what struck it (FLT_MAX: nothing in its way). One under way is finished first.
      void strike(const V3& into, float speed, std::vector<float> stops);
      /// carries on with the crash under way for so many seconds (of the crash's own time); whether it still is
      bool step(float seconds);
      /// follows the crash under way to its end
      void finish();
      [[nodiscard]] bool crushing() const {return _crushing;}

      [[nodiscard]] const CrumpleDef& def() const {return _def;}
      /// each node where it is as it's bent (rigid motion taken out), in its own space
      [[nodiscard]] const std::vector<V3>& nodes() const {return _shape;}
      [[nodiscard]] const std::vector<V3>& made() const {return _def.nodes;}
      /// joules its crashes have taken, all told (what each came in with less what it went back off with: what bending
      /// it took, and sliding along what struck it)
      [[nodiscard]] float absorbed() const {return _absorbed;}
      [[nodiscard]] bool torn(size_t beam) const {return beam < _torn.size() && _torn[beam];}
      [[nodiscard]] size_t tornBeams() const {return _tornCount;}
      /// whether a node's been torn off the lattice's biggest piece (it's left where it was torn off: unheld, it would
      /// fly on for good, and the crash with it, as it'd never stop closing)
      [[nodiscard]] bool loose(size_t node) const {return node < _loose.size() && _loose[node];}
      [[nodiscard]] size_t looseNodes() const {return _looseCount;}
      /// a beam's length for good now, of its length as made (1 as made; less, crushed; more, stretched)
      [[nodiscard]] float set(size_t beam) const {return _rest[beam] / _made[beam];}
      /// how many times its shape has changed (a step of a crash, or its end)
      [[nodiscard]] uint32_t revision() const {return _revision;}
      /// how far a node that isn't loose is from where it was made, at most (metres)
      [[nodiscard]] float deepest() const;
   private:
      CrumpleDef _def;
      std::vector<V3> _shape;           //as it's bent, rigid motion out
      std::vector<float> _rest, _made;  //each beam's length for good, and as made
      std::vector<V3> _way;             //each beam's way from its first end to its second, as made
      std::vector<float> _inverse;      //each node's inverse mass
      std::vector<bool> _torn;
      size_t _tornCount = 0;
      std::vector<std::vector<uint32_t>> _beamsAt; //each node's beams
      std::vector<bool> _loose;
      size_t _looseCount = 0, _tornLooked = 0;   //(how many torn when loose nodes were last looked for)
      float _absorbed = 0, _totalMass = 0;
      uint32_t _revision = 0;
      // the crash under way, in the frame of what struck it (it's still, the lattice came at it)
      bool _crushing = false;
      V3 _toward;                       //(-into)
      std::vector<float> _stops;
      std::vector<V3> _before, _p, _v, _prev; //(its shape as the crash began; each node's place, velocity, place a substep ago)
      float _elapsed = 0, _owed = 0, _energy = 0;
      void substep(float dt);
      /// marks what tearing has cut off its biggest piece as loose
      void findLoose();
      void settle();
      void fit();
   };
}
