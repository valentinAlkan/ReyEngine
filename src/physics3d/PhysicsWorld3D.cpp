#include "PhysicsWorld3D.h"
#include <algorithm>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::add(std::vector<Triangle> triangles, uint32_t layers, uint64_t tag) {
   const ColliderId id = _nextId++;
   const auto colliderIndex = (uint32_t)_colliders.size();
   _colliders.push_back({id, layers, tag, (uint32_t)_triangles.size(), (uint32_t)triangles.size()});
   for (auto& t : triangles) {
      _triangles.push_back(t);
      _owners.push_back({colliderIndex});
   }
   _dirty = true;
   return id;
}

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::addStaticMesh(std::vector<Triangle> triangles, uint32_t layers, uint64_t tag) {
   return add(std::move(triangles), layers, tag);
}

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::addStaticBox(const Aabb& box, uint32_t layers, uint64_t tag) {
   auto triangles = boxTriangles(box.lo, box.hi);
   return add({triangles.begin(), triangles.end()}, layers, tag);
}

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::addStaticBox(const V3& center, const V3& halfExtents, const std::array<V3, 3>& axes, uint32_t layers, uint64_t tag) {
   auto triangles = boxTriangles(-halfExtents, halfExtents);
   auto place = [&](const V3& local){return center + axes[0] * local.x + axes[1] * local.y + axes[2] * local.z;};
   for (auto& t : triangles) {
      t = {place(t.a), place(t.b), place(t.c)};
   }
   return add({triangles.begin(), triangles.end()}, layers, tag);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::remove(ColliderId id) {
   auto it = std::find_if(_colliders.begin(), _colliders.end(), [id](const Collider& c){return c.id == id;});
   if (it == _colliders.end()) return false;
   const uint32_t first = it->firstTriangle, count = it->triangleCount;
   _triangles.erase(_triangles.begin() + first, _triangles.begin() + first + count);
   _owners.erase(_owners.begin() + first, _owners.begin() + first + count);
   const auto removedIndex = (uint32_t)(it - _colliders.begin());
   _colliders.erase(it);
   // those after it move down, triangles and all
   for (size_t i = removedIndex; i < _colliders.size(); i++) _colliders[i].firstTriangle -= count;
   for (auto& owner : _owners) if (owner.collider > removedIndex) owner.collider--;
   _dirty = true;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::clear() {
   _colliders.clear();
   _triangles.clear();
   _owners.clear();
   _tree.clear();
   _dirty = false;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::contains(ColliderId id) const {
   return std::any_of(_colliders.begin(), _colliders.end(), [id](const Collider& c){return c.id == id;});
}

/////////////////////////////////////////////////////////////////////////////////////////
Aabb PhysicsWorld3D::bounds() const {
   rebuildIfNeeded();
   return _tree.bounds();
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::rebuildIfNeeded() const {
   if (!_dirty) return;
   std::vector<Aabb> boxes(_triangles.size());
   for (size_t i = 0; i < _triangles.size(); i++) boxes[i] = _triangles[i].bounds();
   _tree.build(boxes);
   _dirty = false;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<RayHit> PhysicsWorld3D::raycast(const V3& origin, const V3& direction, float maxDistance, uint32_t mask) const {
   rebuildIfNeeded();
   uint32_t hitTriangle = 0;
   std::optional<float> best;
   auto nearest = _tree.raycast(origin, direction, maxDistance, [&](uint32_t triangle, float maxT) -> std::optional<float> {
      if (!(ownerOf(triangle).layers & mask)) return {};
      auto t = rayTriangle(origin, direction, _triangles[triangle], maxT);
      // the same distance as one already hit (an edge two triangles share): keep the first in the world's order
      if (t && (!best || *t < *best || (*t == *best && triangle < hitTriangle))) {
         best = t;
         hitTriangle = triangle;
      }
      return t;
   });
   if (!nearest) return {};
   const Triangle& t = _triangles[hitTriangle];
   V3 normal = t.normal();
   if (normal.dot(direction) > 0) normal = -normal;
   const Collider& owner = ownerOf(hitTriangle);
   return RayHit{*nearest, origin + direction * *nearest, normal, owner.id, owner.tag, hitTriangle};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<WorldContact> PhysicsWorld3D::contacts(const Capsule& capsule, uint32_t mask) const {
   rebuildIfNeeded();
   std::vector<uint32_t> near;
   _tree.query(capsule.bounds(), [&near](uint32_t triangle){near.push_back(triangle);});
   std::sort(near.begin(), near.end()); //in the world's order, whatever order the tree found them in
   std::vector<WorldContact> found;
   for (uint32_t triangle : near) {
      const Collider& owner = ownerOf(triangle);
      if (!(owner.layers & mask)) continue;
      if (auto contact = capsuleTriangleContact(capsule, _triangles[triangle])) {
         WorldContact c;
         static_cast<Contact&>(c) = *contact;
         c.collider = owner.id;
         c.tag = owner.tag;
         found.push_back(c);
      }
   }
   return found;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::overlaps(const Capsule& capsule, uint32_t mask) const {
   return !contacts(capsule, mask).empty();
}
