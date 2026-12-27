#pragma once
#include <algorithm>
#include "PhysicsWorld3D.h"

namespace ReyEngine::Physics3D {
   /// how a character's body meets the world
   struct CharacterSettings {
      float radius = 0.4f;
      float height = 1.8f;           //feet to the top of the head: the capsule's full length
      float stepHeight = 0.45f;      //ledges up to this high are stepped up onto without jumping, and down without falling
      float perchRadius = 0.15f;     //stands on an edge up to this far from its middle; further out, only if there's
                                     //ground within a step under its middle too (stairs), else it slides off (a crate)
      float maxSlopeDegrees = 46;    //steeper than this is a wall: it can't be stood on, and is slid down
      float skin = 0.005f;           //kept this far off what it touches, so a resting character isn't overlapping
      float groundProbe = 0.06f;     //on the ground if it's within this of walkable ground
      uint32_t mask = ALL_LAYERS;    //which layers block it
   };

   /// what happened in a move
   struct MoveResult {
      V3 velocity;              //what's left of the velocity, after what it hit took away
      bool onGround = false;
      V3 groundNormal{0, 1, 0};
      bool hitWall = false;     //something too steep to stand on stopped some of the move
      bool hitCeiling = false;
      bool stepped = false;     //it stepped up or down
      float stepRise = 0;       //how far stepping moved it, up (+) or down (-), all at once: for easing the view over
   };

   /// Moves a capsule shaped body (a player, an NPC) through a PhysicsWorld3D the way a person moves: sliding along
   /// walls and round corners rather than stopping dead, walking up steps and slopes and staying on them going down,
   /// and standing on what's flat enough. It's kinematic: it goes where it's told unless something's in the way, and
   /// never bounces or tumbles (those are for rigid bodies).
   ///
   /// A move is broken into pieces no longer than half the radius, and after each the body's pushed out of whatever it
   /// overlaps: at a physics step of 1/120 s that's anything slower than 24 m/s (radius 0.4) in one piece, and faster
   /// moves take more pieces, so it can't pass through walls. Walkable ground pushes it straight up, never along the
   /// slope, so it doesn't creep downhill when standing.
   ///
   /// Steps are as in Quake: an edge no more than stepHeight above the feet, with a top flat enough to stand on, is
   /// stepped up onto at once, the moment the body meets it (and stepped down from at once, walking off it); anything
   /// higher is a wall. The body stands on an edge as if flat-bottomed, its feet level with it, not sagging round it.
   /// Since that's a sudden jump, MoveResult::stepRise says how far, for whatever draws the view to ease it.
   class CharacterController3D {
   public:
      explicit CharacterController3D(const PhysicsWorld3D* world = nullptr, const CharacterSettings& settings = {});
      void setWorld(const PhysicsWorld3D* world){_world = world;}
      [[nodiscard]] const CharacterSettings& getSettings() const {return _settings;}

      /// put it somewhere, at once, without colliding on the way (it's then on the ground if there's ground under it)
      void setFeet(const V3& feet);
      [[nodiscard]] const V3& getFeet() const {return _feet;}
      [[nodiscard]] bool isOnGround() const {return _onGround;}
      [[nodiscard]] const V3& getGroundNormal() const {return _groundNormal;}

      /// How tall it is (to crouch, say): shrinking always works; growing only if there's room, and false if not.
      bool setHeight(float height);
      [[nodiscard]] float getHeight() const {return _height;}
      /// Its radius and height at once (lying down, say: thinner as well as lower). Shrinking always works. Growing needs
      /// room: a bigger body overlapping what's beside it is pushed out sideways, as a wall pushes it, no further than
      /// it grew; if that doesn't clear it (something over it, walls closer than its width), false, and it's unchanged.
      bool setShape(float radius, float height);
      /// Its radius and height at once, whatever it then overlaps (for a body that isn't moving itself: one riding in
      /// something, say, put where it's carried each step).
      void forceShape(float radius, float height){_settings.radius = radius; _height = std::max(height, radius * 2);}

      /// move at a velocity for dt seconds, colliding
      MoveResult move(const V3& velocity, float dt);

      /// the capsule it is at some feet, at its height
      [[nodiscard]] Capsule capsuleAt(const V3& feet) const {return capsuleAt(feet, _height);}
      [[nodiscard]] Capsule capsuleAt(const V3& feet, float height) const;
      [[nodiscard]] bool isWalkable(const V3& normal) const {return normal.y >= _walkableY;}
   private:
      struct Slide {
         V3 feet, velocity;
         bool hitWall = false, hitCeiling = false;
         float stepped = 0;
      };
      /// move by velocity * dt in pieces, pushing out and sliding along what's met
      [[nodiscard]] Slide slide(V3 feet, V3 velocity, float dt, bool grounded) const;
      /// Push the capsule at feet out of what it overlaps; the normals pushed off, added to planes; how far it stepped
      /// up onto edges, added to stepped. Grounded, what's too steep to stand on (or too high to step onto) is treated
      /// as upright: walking into it mustn't lift the body up it.
      void depenetrate(V3& feet, std::vector<V3>* planes, bool& hitWall, bool& hitCeiling, bool grounded, float* stepped = nullptr, bool farEdges = true) const;
      /// lower feet by up to distance onto walkable ground: where it lands, if it does
      [[nodiscard]] std::optional<V3> dropOnto(const V3& feet, float distance) const;
      /// the walkable ground no more than probe under feet (groundProbe, unless said), if any: its normal
      [[nodiscard]] std::optional<V3> groundUnder(const V3& feet, std::optional<float> probe = {}) const;
      /// take out of velocity whatever goes into a surface
      void clip(V3& velocity, const std::vector<V3>& planes) const;
      /// Whether a contact is ground the capsule at feet stands on: walkable by its face (so a step's top edge is ground,
      /// though the rounded bottom meets it at a slant), no higher than a step, and (an edge) within the perch radius
      /// or with ground a step under the body's middle (unless farEdges is false: stepping down, the edge it's walked
      /// off is beyond the perch radius, and mustn't hold it up).
      [[nodiscard]] bool isGround(const Contact& contact, const V3& feet, bool farEdges = true) const;
      /// whether there's walkable ground within the perch radius of the middle, no more than a step under feet
      [[nodiscard]] bool middleSupported(const V3& feet) const;
      /// whether a contact is with a triangle's face, rather than an edge or corner of it
      [[nodiscard]] static bool onFace(const Contact& contact){return contact.normal.dot(contact.faceNormal) > 0.999f;}
      /// how far straight up the capsule at feet must go to be clear of ground it's in
      [[nodiscard]] float groundPush(const Contact& contact, const V3& feet) const;

      const PhysicsWorld3D* _world;
      CharacterSettings _settings;
      float _walkableY;
      float _maxSlopeTangent; //how far down the steepest walkable slope goes, for each metre across
      float _height;
      V3 _feet;
      bool _onGround = false;
      V3 _groundNormal{0, 1, 0};
   };
}
