#include "CharacterController3D.h"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

namespace {
   constexpr int MAX_PIECES = 2048;      //a move is cut into at most this many pieces (410 m of it at radius 0.4)
   constexpr int MAX_PUSHES = 8;         //pushes out of overlaps, after each piece
   constexpr float CEILING_Y = -0.3f;    //a surface facing further down than this is a ceiling
   V3 flat(const V3& v){return {v.x, 0, v.z};}
}

/////////////////////////////////////////////////////////////////////////////////////////
CharacterController3D::CharacterController3D(const PhysicsWorld3D* world, const CharacterSettings& settings)
: _world(world)
, _settings(settings)
, _walkableY(std::cos(settings.maxSlopeDegrees * std::numbers::pi_v<float> / 180))
, _height(std::max(settings.height, settings.radius * 2))
{}

/////////////////////////////////////////////////////////////////////////////////////////
Capsule CharacterController3D::capsuleAt(const V3& feet, float height) const {
   const float r = _settings.radius;
   return {feet + V3(0, r, 0), feet + V3(0, std::max(height - r, r), 0), r};
}

/////////////////////////////////////////////////////////////////////////////////////////
void CharacterController3D::setFeet(const V3& feet) {
   _feet = feet;
   const auto ground = groundUnder(_feet);
   _onGround = ground.has_value();
   _groundNormal = ground.value_or(V3(0, 1, 0));
}

/////////////////////////////////////////////////////////////////////////////////////////
bool CharacterController3D::setHeight(float height) {
   height = std::max(height, _settings.radius * 2);
   if (height > _height && _world && _world->overlaps(capsuleAt(_feet, height), _settings.mask)) return false;
   _height = height;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void CharacterController3D::clip(V3& velocity, const std::vector<V3>& planes) const {
   for (size_t i = 0; i < planes.size(); i++) {
      const V3& n = planes[i];
      if (isWalkable(n)) {
         // ground: stop falling into it, but keep going across it (rather than sliding down it)
         velocity.y = std::max(velocity.y, 0.f);
         continue;
      }
      const float into = velocity.dot(n);
      if (into >= 0) continue;
      velocity -= n * into;
      // into a crease between two walls: go along the crease, not back into the first
      for (size_t j = 0; j < i; j++) {
         if (isWalkable(planes[j]) || velocity.dot(planes[j]) >= 0) continue;
         if (auto crease = n.cross(planes[j]).normalize()) velocity = *crease * velocity.dot(*crease);
         else velocity = {};
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
bool CharacterController3D::isGround(const Contact& contact, const V3& feet) const {
   return isWalkable(contact.faceNormal)
       && contact.point.y <= feet.y + _settings.radius + 1e-4f   //under the middle of the bottom
       && contact.point.y <= feet.y + _settings.stepHeight;
}

/////////////////////////////////////////////////////////////////////////////////////////
float CharacterController3D::groundPush(const Contact& contact, const V3& feet) const {
   // on the face: up until clear of its plane
   if (contact.normal.dot(contact.faceNormal) > 0.999f) return contact.depth / contact.faceNormal.y;
   // on an edge or corner: up until the bottom's sphere is clear of the point
   const float r = _settings.radius;
   const V3 center = feet + V3(0, r, 0);
   const float dx = center.x - contact.point.x, dz = center.z - contact.point.z;
   const float h2 = r * r - dx * dx - dz * dz;
   if (h2 <= 0) return 0;
   return std::max(0.f, contact.point.y + std::sqrt(h2) - center.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
void CharacterController3D::depenetrate(V3& feet, std::vector<V3>* planes, bool& hitWall, bool& hitCeiling, bool grounded) const {
   for (int push = 0; push < MAX_PUSHES; push++) {
      const auto contacts = _world->contacts(capsuleAt(feet), _settings.mask);
      if (contacts.empty()) return;
      // the deepest first: pushing out of it often frees the others. Ground first when as deep (a step's edge is both
      // its top and its riser, and climbing onto it beats being pushed back off it)
      const auto deepest = std::max_element(contacts.begin(), contacts.end(), [&](const WorldContact& a, const WorldContact& b){
         constexpr float TIE = 1e-5f;
         if (std::fabs(a.depth - b.depth) > TIE) return a.depth < b.depth;
         return !isGround(a, feet) && isGround(b, feet);
      });
      V3 n = deepest->normal;
      if (isGround(*deepest, feet)) {
         feet.y += groundPush(*deepest, feet) + _settings.skin; //straight up, so it never creeps down slopes
         n = deepest->faceNormal;
      } else if (isWalkable(n)) {
         feet.y += deepest->depth / n.y + _settings.skin; //straight up, so it never creeps down slopes
      } else if (const auto level = V3(n.x, 0, n.z).normalize(); grounded && n.y > 0 && level) {
         // too steep to stand on, met from the ground: a wall, pushing straight out, not up it
         feet += *level * (deepest->depth / V3(n.x, 0, n.z).magnitude() + _settings.skin);
         n = *level;
         hitWall = true;
      } else {
         feet += n * (deepest->depth + _settings.skin);
         if (n.y <= CEILING_Y) hitCeiling = true;
         else hitWall = true;
      }
      if (planes && std::none_of(planes->begin(), planes->end(), [&n](const V3& p){return p.dot(n) > 0.999f;})) planes->push_back(n);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
CharacterController3D::Slide CharacterController3D::slide(V3 feet, V3 velocity, float dt, bool grounded) const {
   Slide result{feet, velocity};
   const float length = (velocity * dt).magnitude();
   const int pieces = std::clamp((int)std::ceil(length / (_settings.radius * 0.5f)), 1, MAX_PIECES);
   const float pieceTime = dt / pieces;
   std::vector<V3> planes;
   for (int i = 0; i < pieces; i++) {
      result.feet += result.velocity * pieceTime;
      planes.clear();
      depenetrate(result.feet, &planes, result.hitWall, result.hitCeiling, grounded);
      clip(result.velocity, planes);
   }
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<V3> CharacterController3D::groundUnder(const V3& feet) const {
   if (!_world) return {};
   const auto contacts = _world->contacts(capsuleAt(feet - V3(0, _settings.groundProbe, 0)), _settings.mask);
   std::optional<V3> ground;
   const V3 probed = feet - V3(0, _settings.groundProbe, 0);
   for (auto& c : contacts) {
      if (isGround(c, probed) && (!ground || c.faceNormal.y > ground->y)) ground = c.faceNormal; //the flattest
   }
   return ground;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<float> CharacterController3D::groundHeightUnder(const V3& feet) const {
   if (!_world) return {};
   const V3 probed = feet - V3(0, _settings.groundProbe, 0);
   std::optional<float> highest;
   for (auto& c : _world->contacts(capsuleAt(probed), _settings.mask)) {
      if (isGround(c, probed)) highest = std::max(highest.value_or(c.point.y), c.point.y);
   }
   return highest;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<V3> CharacterController3D::dropOnto(const V3& feet, float distance) const {
   // down in pieces no longer than half the radius, so it can't drop through a thin floor
   const int pieces = std::max(1, (int)std::ceil(distance / (_settings.radius * 0.5f)));
   for (int i = 1; i <= pieces; i++) {
      V3 at = feet - V3(0, distance * i / pieces, 0);
      const auto contacts = _world->contacts(capsuleAt(at), _settings.mask);
      if (contacts.empty()) continue;
      // it's met something: if there's ground in it, stand on that; if not (a wall, a steep slope), it doesn't drop
      if (std::none_of(contacts.begin(), contacts.end(), [&](const WorldContact& c){return isGround(c, at);})) return {};
      bool wall = false, ceiling = false;
      depenetrate(at, nullptr, wall, ceiling, true);
      if (ceiling || !groundUnder(at)) return {};
      return at;
   }
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
MoveResult CharacterController3D::move(const V3& velocity, float dt) {
   MoveResult result;
   result.velocity = velocity;
   if (!_world || dt <= 0) {
      _feet += velocity * std::max(dt, 0.f);
      result.onGround = _onGround = false;
      return result;
   }
   const bool wasOnGround = _onGround;
   const V3 start = _feet;

   Slide moved = slide(start, velocity, dt, wasOnGround);

   // Walked into something it could step up onto? Try going up a step's height, across, and back down onto it, and
   // take that if it gets further.
   if (wasOnGround && moved.hitWall && velocity.y <= 0 && flat(velocity).magnitude() > 0) {
      V3 raised = start;
      const float stepUp = _settings.stepHeight;
      // up as far as there's room for (in pieces, so a low ceiling stops it)
      bool blocked = false;
      const int pieces = std::max(1, (int)std::ceil(stepUp / (_settings.radius * 0.5f)));
      for (int i = 0; i < pieces && !blocked; i++) {
         V3 next = raised + V3(0, stepUp / pieces, 0);
         if (_world->overlaps(capsuleAt(next), _settings.mask)) blocked = true;
         else raised = next;
      }
      const float climbed = raised.y - start.y;
      if (climbed > _settings.skin) {
         Slide across = slide(raised, flat(velocity), dt, true);
         if (auto landed = dropOnto(across.feet, climbed + _settings.groundProbe)) {
            const float before = flat(moved.feet - start).magnitude(), after = flat(*landed - start).magnitude();
            // what it's standing on must be no more than a step up (not just its feet: perched on the edge of
            // something higher, it would ride up onto it after)
            const float rise = landed->y - start.y;
            const float groundRise = groundHeightUnder(*landed).value_or(landed->y) - start.y;
            if (after > before + 1e-4f && rise > _settings.skin * 2 && groundRise <= _settings.stepHeight + _settings.skin * 2) {
               moved.feet = *landed;
               moved.velocity = V3(across.velocity.x, std::max(0.f, velocity.y), across.velocity.z);
               moved.hitWall = across.hitWall;
               result.stepped = true;
            }
         }
      }
   }
   _feet = moved.feet;
   result.velocity = moved.velocity;
   result.hitWall = moved.hitWall;
   result.hitCeiling = moved.hitCeiling;

   // Walking off a step or down a slope: keep to the ground, if it's within a step, rather than flying off it.
   auto ground = groundUnder(_feet);
   if (!ground && wasOnGround && velocity.y <= 0) {
      if (auto landed = dropOnto(_feet, _settings.stepHeight)) {
         _feet = *landed;
         ground = groundUnder(_feet);
      }
   }
   if (result.velocity.y > 0) ground.reset(); //going up (just jumped, say): not on the ground, however near it still is
   // on the ground, but maybe a hair above it (it came within the probe while falling): settle onto it, so it doesn't
   // hover there
   if (ground) {
      if (auto settled = dropOnto(_feet, _settings.groundProbe)) _feet = *settled;
   }
   _onGround = ground.has_value();
   _groundNormal = ground.value_or(V3(0, 1, 0));
   if (_onGround && result.velocity.y < 0) result.velocity.y = 0;
   result.onGround = _onGround;
   result.groundNormal = _groundNormal;
   return result;
}
