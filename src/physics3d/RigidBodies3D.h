#pragma once
#include <cstdint>
#include <optional>
#include <vector>
#include "ConvexHull3D.h"
#include "PhysicsWorld3D.h"

namespace ReyEngine::Physics3D {
   /// which body: given when it's added, never reused
   using BodyId = uint32_t;
   constexpr BodyId NO_BODY = 0;

   /// what a body's made of, and how it starts
   struct BodyDef {
      std::vector<ConvexHull3D> parts; //where they are in the world as it starts; together they're one rigid thing
      float density = 1000;            //kilograms a cubic metre (water; concrete is about 2400)
      float friction = 0.6f;           //against another, the two's geometric mean is used; against the level, this
      float restitution = 0.1f;        //how much of a hit's speed it bounces back with (the larger of the two's)
      /// metres: how much it resists rolling (and spinning on the spot) where it touches: the push there times this is the
      /// most torque it's slowed by. 0: a ball rolls on for ever; its radius or so: it hardly rolls. (Of two, the larger.)
      float rolling = 0;
      V3 velocity;                     //metres a second
      V3 angularVelocity;              //radians a second, about a world axis through its centre of mass
      uint64_t tag = 0;                //anything the game likes
      bool turns = true;               //false: it never turns, however it's pushed (it only falls and slides)
      /// Moved by the game (moveKinematic), not by what it meets: it pushes the bodies it touches, as hard as need be,
      /// and nothing pushes it. It doesn't fall, or meet the static world or other kinematic bodies.
      bool kinematic = false;
      uint32_t group = 0;              //bodies of the same group (not 0) pass through each other
      /// (not 0) its mass, whatever its parts' volume and density (a vehicle: its parts are its shape, not its weight)
      float mass = 0;
      /// its centre of mass here (in the world, as it starts), not its parts' middle (a vehicle's is low: its frame,
      /// engine and axles are heavy, its cab and bed hollow); its inertia's then about this point
      std::optional<V3> centreOfMass;
      /// its inertia scaled about each of the world's axes as it starts (a vehicle made harder to roll than its shape is)
      V3 inertiaScale{1, 1, 1};
      /// (not 0) metres: it rides over low lips of the static world (a vehicle scraping its belly over a kerb, or the
      /// edge of a slab laid on the ground). A steep side whose top is no higher than this over its own underside there
      /// doesn't stop it; what's on top still lifts it.
      float ridesOver = 0;
   };

   /// which joint: given when it's added, never reused
   using JointId = uint32_t;
   constexpr JointId NO_JOINT = 0;
   /// BALL: turns any way about its point, within a cone (swing) and a twist about its axis; HINGE: about its axis only,
   /// within a range
   enum class JointKind {BALL, HINGE};

   /// Two bodies held together at a point (and not meeting each other). Each has the joint's axes on it (x: the twist or hinge axis); where those
   /// line up is the joint at rest, and its angles are measured from there: swing, how far the two x axes are apart,
   /// and twist, how far the rest is turned about x. So a joint can be made with its bodies posed any way.
   struct JointDef {
      BodyId a = NO_BODY, b = NO_BODY;
      JointKind kind = JointKind::BALL;
      V3 anchorA, anchorB;          //the point, on each, in the world as they are now (one point, if they're together)
      Mat3 frameA, frameB;          //the axes, on each (as columns), in the world as they are now
      float swing = 3.2f;           //BALL: radians the x axes may be apart, at most (π or more: as far as they like)
      float twistLow = -3.2f;       //BALL: the twist's range; HINGE: the turn about the axis's (radians)
      float twistHigh = 3.2f;
   };
   /// A motor in a joint: it turns b against a, towards a pose, pushing no harder than maxTorque (so what it moves can
   /// still be knocked about, held back, or fall: a body braced, not set in stone).
   struct JointDrive {
      Quat target;                  //b's joint axes in a's, aimed for (as they are when the joint's made: none)
      float rate = 8;               //radians a second it turns, for each radian it's off (how briskly it gets there)
      float maxTorque = 0;          //newton metres, at most (0: no motor, limp)
   };
   /// a joint, as it is
   struct Joint3D {
      JointId id = NO_JOINT;
      BodyId a = NO_BODY, b = NO_BODY;
      JointKind kind = JointKind::BALL;
      V3 anchorA, anchorB;          //in each body's own space (about its centre of mass, unturned)
      Mat3 frameA, frameB;          //in each body's own space
      float swing = 0, twistLow = 0, twistHigh = 0;
      JointDrive drive;
      V3 pointImpulse;              //(kept from step to step: each starts from the last's)
      std::array<float, 8> impulses{}; //its turning rows': the hinge's two, swing, twist above, twist below; its motor's three
   };
   /// how a joint's bent: its swing and twist (radians), and how far its point's come apart (metres)
   struct JointAngles {float swing = 0, twist = 0, apart = 0;};

   /// a body, as it is
   struct RigidBody3D {
      BodyId id = NO_BODY;
      uint64_t tag = 0;
      std::vector<ConvexHull3D> parts; //about its centre of mass, as it is unturned
      float mass = 0, invMass = 0;
      Mat3 invInertia;                 //unturned (about its centre of mass)
      V3 position;                     //its centre of mass
      Quat orientation;
      V3 velocity, angularVelocity;
      float friction = 0.6f, restitution = 0.1f, rolling = 0;
      bool asleep = false;             //(a kinematic one: not moved this step)
      float stillFor = 0;              //seconds it's been nearly still
      bool kinematic = false;
      uint32_t group = 0;
      float ridesOver = 0;             //(see BodyDef)
      V3 addedAt;                      //its centre of mass, as it was added
      V3 targetPosition;               //kinematic: where it's to be after this step
      Quat targetOrientation;
      // from the above, kept up to date by the world
      Mat3 rotation;
      Mat3 invInertiaWorld = Mat3::zero();
      std::vector<ConvexHull3D> worldParts;
      std::vector<Aabb> partBounds;    //each world part's
      Aabb bounds;
      /// the velocity of a point of it (in the world)
      [[nodiscard]] V3 velocityAt(const V3& point) const {return velocity + angularVelocity.cross(point - position);}
      /// a point of it, from its own space (about its centre of mass, unturned) to the world's
      [[nodiscard]] V3 toWorld(const V3& local) const {return rotation * local + position;}
   };

   /// how the world of bodies behaves
   struct RigidSettings {
      V3 gravity{0, -9.81f, 0};
      int iterations = 12;               //of the velocity solver, a step
      int pushIterations = 6;            //of pushing overlaps apart, a step
      float contactMargin = 0.02f;       //contacts are made this far apart already (more for fast bodies), so they meet smoothly
      float allowedPenetration = 0.005f; //overlap left alone, so resting contacts don't chatter
      float correction = 0.2f;           //of the rest of an overlap pushed apart each step (moved apart, not set going)
      float jointCorrection = 0.4f;      //of a joint's coming apart, or past its limits, put back each step (moved, not set going)
      float bounceThreshold = 1.0f;      //metres a second: slower hits don't bounce
      float sleepSpeed = 0.08f;          //metres (and radians) a second: slower than this, a body's still
      float sleepTime = 0.5f;            //seconds still, every body touching it too, before they sleep
      float linearDamping = 0.02f;       //of its speed lost a second (air)
      float angularDamping = 0.1f;
      float maxAngularSpeed = 60;        //radians a second
      uint32_t staticMask = ALL_LAYERS;  //which of the static world's layers bodies collide with
   };

   /// where a ray struck a body
   struct BodyRayHit {
      BodyId body = NO_BODY;
      uint64_t tag = 0;
      float distance = 0; //along the ray, in lengths of its direction
      V3 point, normal;
   };

   /// a pair touching, as the last step found them (for tests, and the curious)
   struct BodyContact {
      BodyId a = NO_BODY;      //NO_BODY: the static world (a triangle of it)
      BodyId b = NO_BODY;
      uint32_t triangle = 0;   //of the static world, if a is NO_BODY
      ContactManifold manifold; //normal from a to b
      std::array<float, 4> impulses{}; //each point's push (newton seconds), along the normal
   };

   /// Rigid bodies, made of convex solids, falling, tumbling, sliding and coming to rest, on the static world's
   /// triangles and on each other. Deterministic: the same steps from the same start give the same bits, everywhere.
   ///
   /// Each step: gravity, contacts found (separating axes, faces clipped; a margin ahead of time, so fast bodies don't go
   /// through), solved by sequential impulses (friction, bounce, overlap pushed out a little at a time) starting from
   /// the last step's (warm starting), then moved. Bodies touching each other that have all been still a while sleep
   /// until something touches them, or the game wakes them (wake, when the static world changes under them).
   class RigidBodies3D {
   public:
      explicit RigidBodies3D(const PhysicsWorld3D* statics = nullptr, const RigidSettings& settings = {});
      void setStatics(const PhysicsWorld3D* statics){_statics = statics; _cache.clear();}
      [[nodiscard]] const RigidSettings& getSettings() const {return _settings;}
      void setSettings(const RigidSettings& settings){_settings = settings;}

      /// a body (awake); NO_BODY if its parts have no volume between them
      BodyId add(const BodyDef& def);
      bool remove(BodyId id);
      void clear();
      [[nodiscard]] const RigidBody3D* find(BodyId id) const;
      /// all of them, in the order they were added
      [[nodiscard]] const std::vector<RigidBody3D>& bodies() const {return _bodies;}
      [[nodiscard]] size_t awakeCount() const;

      /// set going (it wakes)
      /// what it's like to touch, from now on (BodyDef's): what it's on or about to land on may matter as much as it
      bool setContact(BodyId id, float friction, float restitution, float rolling);
      bool setVelocity(BodyId id, const V3& velocity, const V3& angularVelocity);
      /// An impulse (newton seconds) at a point of it, in the world: it wakes. Unless wake is false: then it's given only
      /// to a body that's awake, and doesn't keep it awake (a vehicle's springs, holding it up, mustn't stop it sleeping).
      bool applyImpulse(BodyId id, const V3& impulse, const V3& at, bool wake = true);
      void wake(BodyId id);
      /// put in another group (0: none): from now it meets what it passed through, and passes through the rest of that group
      bool setGroup(BodyId id, uint32_t group);
      /// A kinematic body moved: its parts, as they were added, turned by rotation and then moved by translation, by the
      /// end of the next step, dt seconds on (its velocity on the way is what the bodies it meets feel). dt 0: put there
      /// at once, still. Not moved before a step, it stays put, still.
      bool moveKinematic(BodyId id, const Mat3& rotation, const V3& translation, float dt);
      /// A body put somewhere at once (its parts, as they were added, turned by rotation and then moved by translation),
      /// moving so, awake: a vehicle set back on its wheels, say. False if there's no such body.
      bool place(BodyId id, const Mat3& rotation, const V3& translation, const V3& velocity = {}, const V3& angularVelocity = {});
      /// A body's shape changed (a vehicle crumpled): its parts, in its own space (about its centre of mass, unturned,
      /// as RigidBody3D::parts are). Its mass, centre of mass and inertia are kept; where it touched is forgotten, and it
      /// wakes. False if there's no such body, or no parts.
      bool reshape(BodyId id, std::vector<ConvexHull3D> parts);
      /// One of a body's parts put elsewhere on it (a tank's turret turned), as reshape has them: what it touches is kept,
      /// and it wakes if it's asleep. The bodies don't feel it move, only where it is: turn it a little at a time. False
      /// if there's no such body or part.
      bool movePart(BodyId id, size_t part, ConvexHull3D to);
      /// every body in or touching a box: as when the static world's changed there
      void wake(const Aabb& region);

      /// two bodies joined (both must be there; one may be kinematic, a fixed point to hang from); NO_JOINT if not. They wake.
      JointId addJoint(const JointDef& def);
      bool removeJoint(JointId id);
      [[nodiscard]] const Joint3D* findJoint(JointId id) const;
      [[nodiscard]] const std::vector<Joint3D>& joints() const {return _joints;}
      [[nodiscard]] JointAngles angles(JointId id) const;
      /// a joint's motor set (maxTorque 0: none); its bodies wake
      bool setDrive(JointId id, const JointDrive& drive);
      /// b's joint axes in a's, now (what a drive's target is measured as)
      [[nodiscard]] Quat relative(JointId id) const;

      /// on by dt seconds
      void step(float dt);

      /// the nearest body a ray (origin + direction * t) meets, no further than maxT (passing through those whose tag has
      /// any of ignoreTags' bits)
      [[nodiscard]] std::optional<BodyRayHit> raycast(const V3& origin, const V3& direction, float maxT, uint64_t ignoreTags = 0) const;
      /// what touched what, last step
      [[nodiscard]] const std::vector<BodyContact>& contacts() const {return _contacts;}

   private:
      struct Key {
         BodyId a, b;
         uint32_t partA, partB, triangle;
         bool operator<(const Key& o) const {
            if (a != o.a) return a < o.a;
            if (b != o.b) return b < o.b;
            if (partA != o.partA) return partA < o.partA;
            if (partB != o.partB) return partB < o.partB;
            return triangle < o.triangle;
         }
         bool operator==(const Key& o) const {return a == o.a && b == o.b && partA == o.partA && partB == o.partB && triangle == o.triangle;}
      };
      struct Point {
         V3 rA, rB;              //from each body's centre of mass to the point
         V3 tangent1, tangent2;
         float normalMass = 0, tangentMass1 = 0, tangentMass2 = 0;
         float minSpeed = 0;     //along the normal, the slowest they may separate (negative: may still close)
         float pushSpeed = 0;    //how fast an overlap's pushed out (moving them, not setting them going)
         float normalImpulse = 0, tangentImpulse1 = 0, tangentImpulse2 = 0, pushImpulse = 0;
         V3 anchor;              //on b, in its own space, to match it with next step's
      };
      struct Manifold {
         Key key;
         int a = -1, b = -1;     //indices into _bodies (-1: the static world)
         V3 normal;
         float friction = 0, restitution = 0, rolling = 0;
         V3 rollingImpulse;      //turning b (and a the other way)
         uint32_t first = 0, count = 0;
         ContactManifold found;
      };
      struct Cached {
         Key key;
         std::array<V3, 4> anchors;
         std::array<std::array<float, 3>, 4> impulses;
         uint32_t count = 0;
      };

      /// a joint's turning row, this step: about an axis, its effective mass, and what its speed about it's held to
      struct JointRow {
         V3 axis;
         float mass = 0;
         float speed = 0;         //the target: for an equal row, it; for an upper, the most; for a lower, the least
         float pushSpeed = 0;     //the same, pushing back past limits or out of line
         int bound = 0;           //0: equal; 1: at most (impulse ≤ 0); -1: at least (impulse ≥ 0)
         int slot = 0;            //which of the joint's impulses it keeps
         float most = 0;          //a motor's: its impulse no more than this, either way (0: not a motor)
         float pushImpulse = 0;
      };
      struct JointStep {
         size_t joint;
         int a, b;
         V3 rA, rB;
         Mat3 pointMass;          //the inverse of the point's 3x3 effective mass
         V3 pointPush;            //the relative velocity that would put the point together again this step
         V3 pointPushImpulse;
         uint32_t first = 0, count = 0; //its rows, in _jointRows
      };
      void prepareJoints(float dt);
      void solveJoints();
      void pushJoints();
      /// where a joint is now: its two points, axes, and angles
      void measure(const Joint3D& j, V3& pA, V3& pB, Mat3& fA, Mat3& fB, float& swing, float& twist) const;

      void refresh(RigidBody3D& body) const;
      int indexOf(BodyId id) const;
      void wakeAt(size_t index);
      void findContacts(float dt);
      void addManifold(const Key& key, int a, int b, const ContactManifold& found, float dt);
      void solve();
      void push();
      void sleep(float dt);

      const PhysicsWorld3D* _statics;
      RigidSettings _settings;
      std::vector<RigidBody3D> _bodies; //by id (they're added in order)
      BodyId _nextId = 1;
      uint64_t _staticRevision = 0;
      std::vector<Manifold> _manifolds;
      std::vector<Point> _points;
      std::vector<Cached> _cache;       //by key
      std::vector<BodyContact> _contacts;
      std::vector<uint32_t> _triangles; //(scratch)
      std::vector<V3> _pushVelocity, _pushSpin; //(scratch: each body's, pushing out of overlaps this step)
      std::vector<Joint3D> _joints;     //by id (added in order)
      JointId _nextJoint = 1;
      std::vector<JointStep> _jointSteps;
      std::vector<JointRow> _jointRows;
   };
}
