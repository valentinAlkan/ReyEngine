#pragma once
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>
#include "Bvh3D.h"

namespace ReyEngine::Physics3D {
   /// which collider a query met: given when it's added, never reused
   using ColliderId = uint32_t;
   constexpr ColliderId NO_COLLIDER = 0;
   /// Colliders are in layers (bits), and queries say which layers they're after (a mask): a collider is met if its
   /// layers and the mask share a bit. So bullets can pass through what only blocks players, say.
   constexpr uint32_t ALL_LAYERS = 0xffffffff;
   constexpr uint32_t DEFAULT_LAYER = 1;
   /// RayHit::triangle when what was hit is a shape, not triangles
   constexpr uint32_t NO_TRIANGLE = 0xffffffff; //(and a moving mesh)

   /// where a ray struck something
   struct RayHit {
      float distance = 0;  //along the ray, in lengths of its direction (metres, for a unit direction)
      V3 point;
      V3 normal;           //of the surface, facing back along the ray
      ColliderId collider = NO_COLLIDER;
      uint64_t tag = 0;    //whatever the game gave the collider
      uint32_t triangle = 0; //which of the world's triangles (NO_TRIANGLE: a shape)
   };

   /// Where a moving mesh is: its own axes (unit vectors at right angles, in the world) and where its origin is. A point of
   /// it is origin + axes[0] * x + axes[1] * y + axes[2] * z.
   struct MeshPose {
      std::array<V3, 3> axes{V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)};
      V3 origin;
      [[nodiscard]] V3 toWorld(const V3& p) const {return origin + turn(p);}
      [[nodiscard]] V3 turn(const V3& v) const {return axes[0] * v.x + axes[1] * v.y + axes[2] * v.z;}
      [[nodiscard]] V3 toLocal(const V3& p) const {return unturn(p - origin);}
      [[nodiscard]] V3 unturn(const V3& v) const {return {axes[0].dot(v), axes[1].dot(v), axes[2].dot(v)};}
   };

   /// where a capsule overlaps something
   struct WorldContact : public Contact {
      ColliderId collider = NO_COLLIDER;
      uint64_t tag = 0;
   };

   /// The physical world: what things collide with, and the questions asked of it (what a ray hits, what a capsule
   /// touches). Maths only: it knows nothing of nodes or drawing, so it can be tested and run headless. The game keeps
   /// it in step with the scene.
   ///
   /// It holds two kinds of collider. Static ones are made of triangles (level geometry, boxes): each has its own tree of
   /// its triangles, made as it's added, under a tree of the colliders; adding, replacing or removing one rebuilds only
   /// that tree of colliders (at the next query), so a level of thousands of triangles changes cheaply. Shapes (capsules, turned boxes) are moved by the game as often as
   /// it likes, cheaply: a body's hit zones, say. For now shapes are met by raycasts only: capsule contacts and overlaps
   /// (a character walking) pass through them. Rigid bodies (RigidBodies3D) collide with its static triangles.
   ///
   /// Moving meshes are a third kind: triangles in their own space, posed by the game as often as it likes (a vehicle's
   /// shape, following its rigid body). They're solid: rays, capsule contacts and overlaps all meet them, after the
   /// static triangles. Posing or changing one doesn't count as a change to the static world (staticRevision), and
   /// rigid bodies don't meet them (a body would meet its own copy).
   class PhysicsWorld3D {
   public:
      /// triangles, in world space, as one collider
      ColliderId addStaticMesh(std::vector<Triangle> triangles, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// an axis aligned box, in world space
      ColliderId addStaticBox(const Aabb& box, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// a box turned by rotation's axes (three unit vectors, its local x, y and z, in world space) about its center
      ColliderId addStaticBox(const V3& center, const V3& halfExtents, const std::array<V3, 3>& axes, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// Give a static collider other triangles (a destructible's, once it's been carved), keeping its id, layers and
      /// tag; false if there's no such static collider. As cheap as adding one: only its own tree's made again.
      bool replaceStaticMesh(ColliderId id, std::vector<Triangle> triangles);
      /// Many at once, all with the same layers and tag: each collider replaced by its triangles, taken away if it has
      /// none, or made, if its id's NO_COLLIDER (the id set, as it comes out). Just as if each were done in turn, but
      /// the world's triangles are gone through once, not once for each.
      struct MeshChange {ColliderId& id; std::vector<Triangle> triangles;};
      void changeStaticMeshes(std::vector<MeshChange> changes, uint32_t layers, uint64_t tag);
      /// a shape, moved with moveShape; met by raycasts only (see above)
      ColliderId addShape(const Capsule& capsule, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      ColliderId addShape(const Obb& box, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// put a shape somewhere else (or make it another shape); false if there's no such shape
      bool moveShape(ColliderId id, const Capsule& capsule);
      bool moveShape(ColliderId id, const Obb& box);
      [[nodiscard]] size_t shapeCount() const {return _shapes.size();}
      /// a moving mesh: triangles in its own space, posed so (see MeshPose)
      ColliderId addMovingMesh(std::vector<Triangle> local, const MeshPose& pose, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// put a moving mesh somewhere else; false if there's no such moving mesh
      bool poseMovingMesh(ColliderId id, const MeshPose& pose);
      /// give a moving mesh other triangles (in its own space), keeping its pose; false if there's no such moving mesh
      bool replaceMovingMesh(ColliderId id, std::vector<Triangle> local);
      [[nodiscard]] size_t movingMeshCount() const {return _moving.size();}
      /// take a collider (static or a shape) out; false if there's no such collider
      bool remove(ColliderId id);
      void clear();
      [[nodiscard]] bool contains(ColliderId id) const;
      [[nodiscard]] size_t colliderCount() const {return _colliders.size();}
      [[nodiscard]] size_t triangleCount() const {return _triangles.size();}
      /// the box around everything
      [[nodiscard]] Aabb bounds() const;

      /// the nearest thing a ray (origin + direction * t) meets, no further than maxDistance (in lengths of direction)
      [[nodiscard]] std::optional<RayHit> raycast(const V3& origin, const V3& direction, float maxDistance, uint32_t mask = ALL_LAYERS) const;
      /// everything a capsule overlaps, a contact for each triangle it's in, in the order of the world's triangles
      [[nodiscard]] std::vector<WorldContact> contacts(const Capsule& capsule, uint32_t mask = ALL_LAYERS) const;
      /// whether a capsule overlaps anything
      [[nodiscard]] bool overlaps(const Capsule& capsule, uint32_t mask = ALL_LAYERS) const;
      /// Whether anything may be in a box: false, and nothing is; true, and a triangle's own box is in it at least (quicker
      /// than overlaps, for ruling places out).
      [[nodiscard]] bool anyNear(const Aabb& box, uint32_t mask = ALL_LAYERS) const;

      /// the static triangles whose boxes overlap this box (indices, in the world's order), of colliders in the mask
      void trianglesIn(const Aabb& box, std::vector<uint32_t>& out, uint32_t mask = ALL_LAYERS) const;
      [[nodiscard]] const Triangle& triangle(uint32_t index) const {return _triangles[index];}
      /// Which of a triangle's edges (bit 0: ab, 1: bc, 2: ca) are real edges of its collider's surface: those no other
      /// of its triangles shares, and those at a convex corner. The others are seams across a flat surface (or the
      /// bottom of a hollow), which something sliding over it mustn't catch on.
      [[nodiscard]] uint8_t activeEdges(uint32_t index) const {return _activeEdges[index];}
      /// the static collider a triangle's part of, and its tag
      [[nodiscard]] ColliderId colliderOf(uint32_t index) const {return ownerOf(index).id;}
      [[nodiscard]] uint64_t tagOf(uint32_t index) const {return ownerOf(index).tag;}
      /// counts changes to the static triangles (adding, replacing, removing): triangle indices are good until it changes
      [[nodiscard]] uint64_t staticRevision() const {return _revision;}
   private:
      struct Collider {
         ColliderId id;
         uint32_t layers;
         uint64_t tag;
         uint32_t firstTriangle, triangleCount;
         Bvh3D tree;   //of its triangles (items: from firstTriangle)
         Aabb bounds;  //of them all
      };
      struct TriangleOwner {uint32_t collider;}; //index into _colliders
      void rebuildIfNeeded() const;
      /// each triangle of a collider's: which of its edges are real edges (see activeEdges), into _activeEdges
      void findActiveEdges(const Collider& collider);
      /// each static triangle whose box overlaps this one, of colliders in the mask (in no order)
      void eachTriangleIn(const Aabb& box, uint32_t mask, const std::function<void(uint32_t triangle)>& each) const;
      ColliderId add(std::vector<Triangle> triangles, uint32_t layers, uint64_t tag, ColliderId id = NO_COLLIDER);
      const Collider& ownerOf(uint32_t triangle) const {return _colliders[_owners[triangle].collider];}

      struct Shape {
         ColliderId id;
         uint32_t layers;
         uint64_t tag;
         std::variant<Capsule, Obb> geometry;
         Aabb bounds;
      };
      ColliderId addShape(std::variant<Capsule, Obb> geometry, uint32_t layers, uint64_t tag);
      bool moveShape(ColliderId id, std::variant<Capsule, Obb> geometry);

      struct MovingMesh {
         ColliderId id;
         uint32_t layers;
         uint64_t tag;
         std::vector<Triangle> local;
         Bvh3D tree;        //of its triangles, in its own space
         MeshPose pose;
         Aabb bounds;       //in the world, as it's posed
      };
      static void place(MovingMesh& mesh);
      MovingMesh* findMoving(ColliderId id);

      std::vector<Collider> _colliders;
      std::vector<Shape> _shapes;
      std::vector<MovingMesh> _moving; //in the order they were added //in the order they were added
      std::vector<Triangle> _triangles;
      std::vector<TriangleOwner> _owners;
      ColliderId _nextId = 1;
      mutable Bvh3D _tree;   //of the static colliders (items: their indices in _colliders)
      std::vector<uint8_t> _activeEdges;
      mutable bool _dirty = false; //the tree of colliders is to be made again
      /// Raycasts while the tree's to be made again look at each collider's box instead, a few times (a blast looks for
      /// shelter between carves: a rebuild each, a few thousand colliders on a shot-up island, was most of its step). The
      /// nearest hit is the same either way (ties go to the lower triangle, whichever is visited first).
      static constexpr int SCANS_BEFORE_REBUILD = 4;
      mutable int _scans = 0; //raycasts that have looked at every collider since the tree was last made or changed
      uint64_t _revision = 0;
   };
}
