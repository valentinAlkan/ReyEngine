#include "PhysicsWorld3D.h"
#include <algorithm>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::add(std::vector<Triangle> triangles, uint32_t layers, uint64_t tag, ColliderId id) {
   if (id == NO_COLLIDER) id = _nextId++;
   const auto colliderIndex = (uint32_t)_colliders.size();
   Collider made{id, layers, tag, (uint32_t)_triangles.size(), (uint32_t)triangles.size(), {}, {}};
   std::vector<Aabb> boxes;
   boxes.reserve(triangles.size());
   for (auto& t : triangles) {
      _triangles.push_back(t);
      _owners.push_back({colliderIndex});
      boxes.push_back(t.bounds());
      made.bounds.add(boxes.back());
   }
   made.tree.build(boxes);
   _colliders.push_back(std::move(made));
   _activeEdges.resize(_triangles.size(), 7);
   findActiveEdges(_colliders.back());
   _dirty = true;
   _scans = 0;
   _revision++;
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
bool PhysicsWorld3D::replaceStaticMesh(ColliderId id, std::vector<Triangle> triangles) {
   auto it = std::find_if(_colliders.begin(), _colliders.end(), [id](const Collider& c){return c.id == id;});
   if (it == _colliders.end()) return false;
   const uint32_t layers = it->layers;
   const uint64_t tag = it->tag;
   remove(id);
   add(std::move(triangles), layers, tag, id); //(last now, in the world's order)
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::changeStaticMeshes(std::vector<MeshChange> changes, uint32_t layers, uint64_t tag) {
   // those there already go, the rest moving down over them in their order, triangles and all
   std::vector<char> going(_colliders.size(), 0);
   bool any = false;
   for (const MeshChange& c : changes) {
      if (c.id == NO_COLLIDER) continue;
      for (size_t i = 0; i < _colliders.size(); i++) if (_colliders[i].id == c.id) {going[i] = 1; any = true; break;}
   }
   if (any) {
      uint32_t kept = 0, to = 0;
      for (size_t i = 0; i < _colliders.size(); i++) {
         if (going[i]) continue;
         Collider& c = _colliders[i];
         const uint32_t from = c.firstTriangle, count = c.triangleCount;
         if (from != to) {
            std::copy(_triangles.begin() + from, _triangles.begin() + from + count, _triangles.begin() + to);
            std::copy(_activeEdges.begin() + from, _activeEdges.begin() + from + count, _activeEdges.begin() + to);
         }
         std::fill(_owners.begin() + to, _owners.begin() + to + count, TriangleOwner{kept});
         c.firstTriangle = to;
         to += count;
         if (kept != i) _colliders[kept] = std::move(c);
         kept++;
      }
      _colliders.erase(_colliders.begin() + kept, _colliders.end());
      _triangles.erase(_triangles.begin() + to, _triangles.end());
      _owners.erase(_owners.begin() + to, _owners.end());
      _activeEdges.erase(_activeEdges.begin() + to, _activeEdges.end());
      _dirty = true;
      _scans = 0;
      _revision++;
   }
   for (MeshChange& c : changes) c.id = c.triangles.empty() ? NO_COLLIDER : add(std::move(c.triangles), layers, tag, c.id);
}

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   Aabb boundsOf(const std::variant<Capsule, Obb>& geometry) {
      return std::visit([](const auto& g){return g.bounds();}, geometry);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::addShape(std::variant<Capsule, Obb> geometry, uint32_t layers, uint64_t tag) {
   const ColliderId id = _nextId++;
   const Aabb bounds = boundsOf(geometry);
   _shapes.push_back({id, layers, tag, std::move(geometry), bounds});
   return id;
}
ColliderId PhysicsWorld3D::addShape(const Capsule& capsule, uint32_t layers, uint64_t tag) {return addShape(std::variant<Capsule, Obb>(capsule), layers, tag);}
ColliderId PhysicsWorld3D::addShape(const Obb& box, uint32_t layers, uint64_t tag) {return addShape(std::variant<Capsule, Obb>(box), layers, tag);}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::moveShape(ColliderId id, std::variant<Capsule, Obb> geometry) {
   auto it = std::find_if(_shapes.begin(), _shapes.end(), [id](const Shape& s){return s.id == id;});
   if (it == _shapes.end()) return false;
   it->bounds = boundsOf(geometry);
   it->geometry = std::move(geometry);
   return true;
}
bool PhysicsWorld3D::moveShape(ColliderId id, const Capsule& capsule) {return moveShape(id, std::variant<Capsule, Obb>(capsule));}
bool PhysicsWorld3D::moveShape(ColliderId id, const Obb& box) {return moveShape(id, std::variant<Capsule, Obb>(box));}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::place(MovingMesh& mesh) {
   // the world's box about its own: its corners turned
   mesh.bounds = Aabb();
   const Aabb own = mesh.tree.bounds();
   if (own.empty()) return;
   for (int i = 0; i < 8; i++) mesh.bounds.add(mesh.pose.toWorld({i & 1 ? own.hi.x : own.lo.x, i & 2 ? own.hi.y : own.lo.y, i & 4 ? own.hi.z : own.lo.z}));
}

/////////////////////////////////////////////////////////////////////////////////////////
PhysicsWorld3D::MovingMesh* PhysicsWorld3D::findMoving(ColliderId id) {
   auto it = std::find_if(_moving.begin(), _moving.end(), [id](const MovingMesh& m){return m.id == id;});
   return it == _moving.end() ? nullptr : &*it;
}

/////////////////////////////////////////////////////////////////////////////////////////
ColliderId PhysicsWorld3D::addMovingMesh(std::vector<Triangle> local, const MeshPose& pose, uint32_t layers, uint64_t tag) {
   const ColliderId id = _nextId++;
   _moving.push_back({id, layers, tag, {}, {}, pose, {}});
   replaceMovingMesh(id, std::move(local));
   return id;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::poseMovingMesh(ColliderId id, const MeshPose& pose) {
   MovingMesh* mesh = findMoving(id);
   if (!mesh) return false;
   mesh->pose = pose;
   place(*mesh);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::replaceMovingMesh(ColliderId id, std::vector<Triangle> local) {
   MovingMesh* mesh = findMoving(id);
   if (!mesh) return false;
   mesh->local = std::move(local);
   std::vector<Aabb> boxes;
   boxes.reserve(mesh->local.size());
   for (const Triangle& t : mesh->local) boxes.push_back(t.bounds());
   mesh->tree.build(boxes);
   place(*mesh);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::remove(ColliderId id) {
   if (auto mesh = std::find_if(_moving.begin(), _moving.end(), [id](const MovingMesh& m){return m.id == id;}); mesh != _moving.end()) {
      _moving.erase(mesh);
      return true;
   }
   if (auto shape = std::find_if(_shapes.begin(), _shapes.end(), [id](const Shape& s){return s.id == id;}); shape != _shapes.end()) {
      _shapes.erase(shape);
      return true;
   }
   auto it = std::find_if(_colliders.begin(), _colliders.end(), [id](const Collider& c){return c.id == id;});
   if (it == _colliders.end()) return false;
   const uint32_t first = it->firstTriangle, count = it->triangleCount;
   _triangles.erase(_triangles.begin() + first, _triangles.begin() + first + count);
   _owners.erase(_owners.begin() + first, _owners.begin() + first + count);
   _activeEdges.erase(_activeEdges.begin() + first, _activeEdges.begin() + first + count);
   const auto removedIndex = (uint32_t)(it - _colliders.begin());
   _colliders.erase(it);
   // those after it move down, triangles and all
   for (size_t i = removedIndex; i < _colliders.size(); i++) _colliders[i].firstTriangle -= count;
   for (auto& owner : _owners) if (owner.collider > removedIndex) owner.collider--;
   _dirty = true;
   _scans = 0;
   _revision++;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::clear() {
   _colliders.clear();
   _shapes.clear();
   _moving.clear();
   _triangles.clear();
   _owners.clear();
   _tree.clear();
   _activeEdges.clear();
   _dirty = false;
   _revision++;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::contains(ColliderId id) const {
   return std::any_of(_colliders.begin(), _colliders.end(), [id](const Collider& c){return c.id == id;})
       || std::any_of(_shapes.begin(), _shapes.end(), [id](const Shape& s){return s.id == id;})
       || std::any_of(_moving.begin(), _moving.end(), [id](const MovingMesh& m){return m.id == id;});
}

/////////////////////////////////////////////////////////////////////////////////////////
Aabb PhysicsWorld3D::bounds() const {
   rebuildIfNeeded();
   return _tree.bounds();
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::rebuildIfNeeded() const {
   if (!_dirty) return;
   std::vector<Aabb> boxes(_colliders.size());
   for (size_t i = 0; i < _colliders.size(); i++) boxes[i] = _colliders[i].bounds;
   _tree.build(boxes);
   _dirty = false;
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::findActiveEdges(const Collider& collider) {
   // Each collider's edges: those its triangles share at a flat or hollow fold are seams; the rest are real edges. An
   // edge's ends must be the same points in both triangles (as a mesh of shared vertices has them).
   struct Side {V3 lo, hi; uint32_t triangle; uint8_t edge;};
   auto before = [](const V3& a, const V3& b){return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z;};
   auto far = [](const Triangle& t, uint8_t edge){return edge == 0 ? t.c : edge == 1 ? t.a : t.b;}; //the corner off it
   std::vector<Side> sides;
   {
      const Collider& c = collider;
      for (uint32_t t = c.firstTriangle; t < c.firstTriangle + c.triangleCount; t++) {
         const std::array<V3, 3> v{_triangles[t].a, _triangles[t].b, _triangles[t].c};
         for (uint8_t e = 0; e < 3; e++) {
            const V3& p = v[e];
            const V3& q = v[(e + 1) % 3];
            sides.push_back(before(p, q) ? Side{p, q, t, e} : Side{q, p, t, e});
         }
      }
      std::sort(sides.begin(), sides.end(), [&](const Side& a, const Side& b){
         if (a.lo != b.lo) return before(a.lo, b.lo);
         if (a.hi != b.hi) return before(a.hi, b.hi);
         return a.triangle != b.triangle ? a.triangle < b.triangle : a.edge < b.edge;
      });
      for (size_t i = 0; i < sides.size();) {
         size_t j = i;
         while (j < sides.size() && sides[j].lo == sides[i].lo && sides[j].hi == sides[i].hi) j++;
         if (j - i == 2) { //(one triangle alone, or three or more: left as edges)
            const Side& s = sides[i];
            const Side& o = sides[i + 1];
            const Triangle& a = _triangles[s.triangle];
            const Triangle& b = _triangles[o.triangle];
            const V3 na = a.normal(), nb = b.normal();
            const bool flat = na.dot(nb) > 0.9995f; //(within about 2 degrees)
            const bool hollow = na.dot(far(b, o.edge) - a.a) > 0 && nb.dot(far(a, s.edge) - b.a) > 0;
            if (flat || hollow) {
               _activeEdges[s.triangle] &= (uint8_t)~(1u << s.edge);
               _activeEdges[o.triangle] &= (uint8_t)~(1u << o.edge);
            }
         }
         i = j;
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::eachTriangleIn(const Aabb& box, uint32_t mask, const std::function<void(uint32_t)>& each) const {
   rebuildIfNeeded();
   _tree.query(box, [&](uint32_t c){
      const Collider& collider = _colliders[c];
      if (!(collider.layers & mask)) return;
      collider.tree.query(box, [&](uint32_t local){each(collider.firstTriangle + local);});
   });
}

/////////////////////////////////////////////////////////////////////////////////////////
void PhysicsWorld3D::trianglesIn(const Aabb& box, std::vector<uint32_t>& out, uint32_t mask) const {
   rebuildIfNeeded();
   out.clear();
   eachTriangleIn(box, mask, [&](uint32_t t){out.push_back(t);});
   std::sort(out.begin(), out.end());
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<RayHit> PhysicsWorld3D::raycast(const V3& origin, const V3& direction, float maxDistance, uint32_t mask) const {
   uint32_t hitTriangle = 0;
   std::optional<float> best;
   const auto inCollider = [&](uint32_t c, float reach) -> std::optional<float> {
      const Collider& collider = _colliders[c];
      if (!(collider.layers & mask)) return {};
      return collider.tree.raycast(origin, direction, reach, [&](uint32_t local, float maxT) -> std::optional<float> {
         const uint32_t triangle = collider.firstTriangle + local;
         auto t = rayTriangle(origin, direction, _triangles[triangle], maxT);
         // the same distance as one already hit (an edge two triangles share): keep the first in the world's order
         if (t && (!best || *t < *best || (*t == *best && triangle < hitTriangle))) {
            best = t;
            hitTriangle = triangle;
         }
         return t;
      });
   };
   std::optional<float> nearest;
   if (_dirty && _scans < SCANS_BEFORE_REBUILD) {
      // each collider's box, as the tree's leaves have them (see SCANS_BEFORE_REBUILD)
      _scans++;
      float reach = maxDistance;
      for (uint32_t c = 0; c < (uint32_t)_colliders.size(); c++) {
         if (!_colliders[c].bounds.rayRange(origin, direction, reach)) continue;
         if (auto t = inCollider(c, reach); t && *t <= reach) {
            reach = *t;
            nearest = t;
         }
      }
   } else {
      rebuildIfNeeded();
      nearest = _tree.raycast(origin, direction, maxDistance, inCollider);
   }
   std::optional<RayHit> hit;
   if (nearest) {
      const Triangle& t = _triangles[hitTriangle];
      V3 normal = t.normal();
      if (normal.dot(direction) > 0) normal = -normal;
      const Collider& owner = ownerOf(hitTriangle);
      hit = RayHit{*nearest, origin + direction * *nearest, normal, owner.id, owner.tag, hitTriangle};
   }
   // then the moving meshes, nearer than that: the ray in each one's own space (its length the same: it's only turned)
   float reach = hit ? hit->distance : maxDistance;
   for (const MovingMesh& mesh : _moving) {
      if (!(mesh.layers & mask) || !mesh.bounds.rayRange(origin, direction, reach)) continue;
      const V3 from = mesh.pose.toLocal(origin), along = mesh.pose.unturn(direction);
      uint32_t which = 0;
      std::optional<float> nearest;
      (void)mesh.tree.raycast(from, along, reach, [&](uint32_t t, float maxT) -> std::optional<float> {
         auto met = rayTriangle(from, along, mesh.local[t], maxT);
         if (met && (!nearest || *met < *nearest || (*met == *nearest && t < which))) {
            nearest = met;
            which = t;
         }
         return met;
      });
      if (!nearest || *nearest >= reach) continue;
      reach = *nearest;
      V3 normal = mesh.pose.turn(mesh.local[which].normal());
      if (normal.dot(direction) > 0) normal = -normal;
      hit = RayHit{*nearest, origin + direction * *nearest, normal, mesh.id, mesh.tag, NO_TRIANGLE};
   }
   // then the shapes, nearer than that: one by one, in the order they were added (the first wins a tie)
   for (const Shape& shape : _shapes) {
      if (!(shape.layers & mask) || !shape.bounds.rayRange(origin, direction, reach)) continue;
      auto met = std::visit([&](const auto& g){
         if constexpr (std::is_same_v<std::decay_t<decltype(g)>, Capsule>) return rayCapsule(origin, direction, g, reach);
         else return rayObb(origin, direction, g, reach);
      }, shape.geometry);
      if (!met || (hit && met->t >= reach)) continue;
      reach = met->t;
      hit = RayHit{met->t, origin + direction * met->t, met->normal, shape.id, shape.tag, NO_TRIANGLE};
   }
   return hit;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<WorldContact> PhysicsWorld3D::contacts(const Capsule& capsule, uint32_t mask) const {
   std::vector<uint32_t> near;
   eachTriangleIn(capsule.bounds(), mask, [&near](uint32_t triangle){near.push_back(triangle);});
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
   // then the moving meshes': the capsule in each one's own space, what it meets turned back into the world
   const Aabb box = capsule.bounds();
   for (const MovingMesh& mesh : _moving) {
      if (!(mesh.layers & mask) || !mesh.bounds.overlaps(box)) continue;
      const Capsule local{mesh.pose.toLocal(capsule.a), mesh.pose.toLocal(capsule.b), capsule.radius};
      std::vector<uint32_t> in;
      mesh.tree.query(local.bounds(), [&in](uint32_t t){in.push_back(t);});
      std::sort(in.begin(), in.end());
      for (uint32_t t : in) {
         if (auto contact = capsuleTriangleContact(local, mesh.local[t])) {
            WorldContact c;
            c.normal = mesh.pose.turn(contact->normal);
            c.depth = contact->depth;
            c.point = mesh.pose.toWorld(contact->point);
            c.faceNormal = mesh.pose.turn(contact->faceNormal);
            c.collider = mesh.id;
            c.tag = mesh.tag;
            found.push_back(c);
         }
      }
   }
   return found;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::anyNear(const Aabb& box, uint32_t mask) const {
   rebuildIfNeeded();
   for (const MovingMesh& mesh : _moving) if ((mesh.layers & mask) && mesh.bounds.overlaps(box)) return true;
   return _tree.any(box, [&](uint32_t c){return (_colliders[c].layers & mask) && _colliders[c].tree.any(box, [](uint32_t){return true;});});
}

/////////////////////////////////////////////////////////////////////////////////////////
bool PhysicsWorld3D::overlaps(const Capsule& capsule, uint32_t mask) const {
   // (as contacts would find any, but only whether, so no further than the first)
   rebuildIfNeeded();
   const Aabb box = capsule.bounds();
   for (const MovingMesh& mesh : _moving) {
      if (!(mesh.layers & mask) || !mesh.bounds.overlaps(box)) continue;
      const V3 a = mesh.pose.toLocal(capsule.a), b = mesh.pose.toLocal(capsule.b);
      Aabb local;
      local.add(a);
      local.add(b);
      if (mesh.tree.any(local.grown(capsule.radius), [&](uint32_t t){
         return closestPointsSegmentTriangle(a, b, mesh.local[t]).distanceSquared < capsule.radius * capsule.radius;
      })) return true;
   }
   return _tree.any(box, [&](uint32_t c){
      const Collider& collider = _colliders[c];
      if (!(collider.layers & mask)) return false;
      return collider.tree.any(box, [&](uint32_t local){
         return closestPointsSegmentTriangle(capsule.a, capsule.b, _triangles[collider.firstTriangle + local]).distanceSquared < capsule.radius * capsule.radius;
      });
   });
}
