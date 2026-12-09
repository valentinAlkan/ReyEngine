#pragma once
#include <cstdint>
#include <optional>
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

   /// where a ray struck something
   struct RayHit {
      float distance = 0;  //along the ray, in lengths of its direction (metres, for a unit direction)
      V3 point;
      V3 normal;           //of the surface, facing back along the ray
      ColliderId collider = NO_COLLIDER;
      uint64_t tag = 0;    //whatever the game gave the collider
      uint32_t triangle = 0; //which of the world's triangles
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
   /// For now it holds static colliders only, made of triangles (level geometry, boxes): moving bodies come later.
   /// Adding or removing colliders rebuilds its tree of triangles at the next query.
   class PhysicsWorld3D {
   public:
      /// triangles, in world space, as one collider
      ColliderId addStaticMesh(std::vector<Triangle> triangles, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// an axis aligned box, in world space
      ColliderId addStaticBox(const Aabb& box, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// a box turned by rotation's axes (three unit vectors, its local x, y and z, in world space) about its center
      ColliderId addStaticBox(const V3& center, const V3& halfExtents, const std::array<V3, 3>& axes, uint32_t layers = DEFAULT_LAYER, uint64_t tag = 0);
      /// take a collider out; false if there's no such collider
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
   private:
      struct Collider {
         ColliderId id;
         uint32_t layers;
         uint64_t tag;
         uint32_t firstTriangle, triangleCount;
      };
      struct TriangleOwner {uint32_t collider;}; //index into _colliders
      void rebuildIfNeeded() const;
      ColliderId add(std::vector<Triangle> triangles, uint32_t layers, uint64_t tag);
      const Collider& ownerOf(uint32_t triangle) const {return _colliders[_owners[triangle].collider];}

      std::vector<Collider> _colliders;
      std::vector<Triangle> _triangles;
      std::vector<TriangleOwner> _owners;
      ColliderId _nextId = 1;
      mutable Bvh3D _tree;
      mutable bool _dirty = false;
   };
}
