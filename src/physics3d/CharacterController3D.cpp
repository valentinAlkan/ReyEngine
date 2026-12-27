#include "CharacterController3D.h"
#include "DMath.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

namespace {
   constexpr int MAX_PIECES = 2048;      //a move is cut into at most this many pieces (410 m of it at radius 0.4)
   constexpr int MAX_PUSHES = 8;         //pushes out of overlaps, after each piece
   constexpr float CEILING_Y = -0.3f;    //a surface facing further down than this is a ceiling
}

/////////////////////////////////////////////////////////////////////////////////////////
CharacterController3D::CharacterController3D(const PhysicsWorld3D* world, const CharacterSettings& settings)
: _world(world)
, _settings(settings)
, _walkableY(DMath::cos(settings.maxSlopeDegrees * std::numbers::pi_v<float> / 180))
, _maxSlopeTangent(DMath::sin(settings.maxSlopeDegrees * std::numbers::pi_v<float> / 180) / _walkableY)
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
bool CharacterController3D::setShape(float radius, float height) {
   height = std::max(height, radius * 2);
   const float wasRadius = _settings.radius, wasHeight = _height;
   _settings.radius = radius;
   _height = height;
   if ((radius <= wasRadius && height <= wasHeight) || !_world || !_world->overlaps(capsuleAt(_feet), _settings.mask)) return true;
   // grown into something: pushed out sideways (from the ground, walls push straight out), as far as it grew at most,
   // and not up or down
   V3 feet = _feet;
   bool wall = false, ceiling = false;
   depenetrate(feet, nullptr, wall, ceiling, true);
   const V3 moved = feet - _feet;
   const float grew = std::max(0.f, radius - wasRadius) + _settings.skin * 4;
   if (!ceiling && std::fabs(moved.y) <= _settings.skin * 4 && V3(moved.x, 0, moved.z).magnitude() <= grew && !_world->overlaps(capsuleAt(feet), _settings.mask)) {
      _feet = feet;
      return true;
   }
   _settings.radius = wasRadius;
   _height = wasHeight;
   return false;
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
bool CharacterController3D::isGround(const Contact& contact, const V3& feet, bool farEdges) const {
   if (!isWalkable(contact.faceNormal) || contact.point.y > feet.y + _settings.stepHeight) return false;
   if (onFace(contact)) return true;
   // an edge or corner: stood on near the middle, fine
   const float dx = contact.point.x - feet.x, dz = contact.point.z - feet.z;
   if (dx * dx + dz * dz <= _settings.perchRadius * _settings.perchRadius) return true;
   if (!farEdges) return false;
   // further out, only if there's ground under the middle (on stairs, the step it's on or the one below; off the edge
   // of a crate, nothing)
   return middleSupported(feet);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool CharacterController3D::middleSupported(const V3& feet) const {
   // straight down from the middle, and from round it at the perch radius, as far as a step
   constexpr int RAYS = 8;
   constexpr float ABOVE = 0.01f;
   static const auto ring = []{
      std::array<V3, RAYS + 1> dirs{};
      for (int i = 0; i < RAYS; i++) {
         const float a = 2 * std::numbers::pi_v<float> * i / RAYS;
         dirs[i + 1] = {DMath::cos(a), 0, DMath::sin(a)};
      }
      return dirs;
   }();
   for (auto& dir : ring) {
      const V3 from = feet + dir * _settings.perchRadius + V3(0, ABOVE, 0);
      const auto hit = _world->raycast(from, {0, -1, 0}, _settings.stepHeight + ABOVE * 2, _settings.mask);
      if (hit && isWalkable(hit->normal)) return true;
   }
   return false;
}

/////////////////////////////////////////////////////////////////////////////////////////
float CharacterController3D::groundPush(const Contact& contact, const V3& feet) const {
   // on the face: up until clear of its plane
   if (onFace(contact)) return contact.depth / contact.faceNormal.y;
   // on an edge or corner: up level with it, as if flat-bottomed (and the round bottom's then clear of it)
   return std::max(0.f, contact.point.y - feet.y);
}

/////////////////////////////////////////////////////////////////////////////////////////
void CharacterController3D::depenetrate(V3& feet, std::vector<V3>* planes, bool& hitWall, bool& hitCeiling, bool grounded, float* stepped, bool farEdges) const {
   std::vector<char> ground;
   for (int push = 0; push < MAX_PUSHES; push++) {
      const auto contacts = _world->contacts(capsuleAt(feet), _settings.mask);
      if (contacts.empty()) return;
      ground.resize(contacts.size());
      for (size_t i = 0; i < contacts.size(); i++) ground[i] = isGround(contacts[i], feet, farEdges);
      // the deepest first: pushing out of it often frees the others. Ground first when as deep (a step's edge is both
      // its top and its riser: stepping onto it beats being pushed back off it)
      size_t deepest = 0;
      for (size_t i = 1; i < contacts.size(); i++) {
         constexpr float TIE = 1e-5f;
         const float a = contacts[i].depth, b = contacts[deepest].depth;
         if (a > b + TIE || (std::fabs(a - b) <= TIE && ground[i] && !ground[deepest])) deepest = i;
      }
      const WorldContact& c = contacts[deepest];
      V3 n = c.normal;
      bool asGround = ground[deepest];
      if (asGround && !onFace(c)) {
         // stepping up onto an edge: only if there's headroom up there
         const float rise = groundPush(c, feet);
         if (rise > _settings.skin * 2) {
            const V3 up = feet + V3(0, rise + _settings.skin, 0);
            for (auto& above : _world->contacts(capsuleAt(up), _settings.mask)) {
               if (above.normal.y <= CEILING_Y) {asGround = false; break;}
            }
         }
      }
      if (asGround) {
         const float rise = groundPush(c, feet);
         feet.y += rise + _settings.skin; //straight up, so it never creeps down slopes
         if (stepped && !onFace(c)) *stepped += rise;
         n = c.faceNormal;
      } else if (const auto level = V3(n.x, 0, n.z).normalize(); grounded && n.y > CEILING_Y && level) {
         // met from the ground, anything not stood on (too steep, too high to step onto, an edge too far out) is a
         // wall: pushed straight out from, never up
         feet += *level * (c.depth / V3(n.x, 0, n.z).magnitude() + _settings.skin);
         n = *level;
         hitWall = true;
      } else {
         // in the air: pushed out the way it faces, so it slides off edges and down slopes
         feet += n * (c.depth + _settings.skin);
         if (n.y <= CEILING_Y) hitCeiling = true;
         else if (!isWalkable(n)) hitWall = true;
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
      depenetrate(result.feet, &planes, result.hitWall, result.hitCeiling, grounded, &result.stepped);
      clip(result.velocity, planes);
   }
   return result;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<V3> CharacterController3D::groundUnder(const V3& feet, std::optional<float> probe) const {
   if (!_world) return {};
   const V3 probed = feet - V3(0, probe.value_or(_settings.groundProbe), 0);
   std::optional<V3> ground;
   for (auto& c : _world->contacts(capsuleAt(probed), _settings.mask)) {
      if (isGround(c, probed) && (!ground || c.faceNormal.y > ground->y)) ground = c.faceNormal; //the flattest
   }
   if (ground) return ground;
   // Nothing under the round bottom, but it stands as if flat-bottomed: on an edge anywhere under its rim (just walked
   // up onto it, or about to walk off it). Look straight down round the rim, a hair outside it so an edge it touches
   // can't fall between two rays. Out there is past the perch radius, so it needs ground under its middle too.
   constexpr int RAYS = 32;
   constexpr float ABOVE = 0.01f;
   static const auto ring = []{
      std::array<V3, RAYS> dirs;
      for (int i = 0; i < RAYS; i++) {
         const float a = 2 * std::numbers::pi_v<float> * i / RAYS;
         dirs[i] = {DMath::cos(a), 0, DMath::sin(a)};
      }
      return dirs;
   }();
   const float rim = _settings.radius + _settings.skin * 2;
   const float reach = probe.value_or(_settings.groundProbe) + ABOVE;
   std::optional<bool> middle;
   for (auto& dir : ring) {
      const V3 from = feet + dir * rim + V3(0, ABOVE, 0);
      const auto hit = _world->raycast(from, {0, -1, 0}, reach, _settings.mask);
      if (!hit || !isWalkable(hit->normal) || (ground && hit->normal.y <= ground->y)) continue;
      // only the top of something whose edge is under the rim: not a slope rising under it (the round bottom's on that,
      // or not, by the probe above, and the rim mustn't hold it up off it)
      const V3 center = feet + V3(0, _settings.radius, 0);
      if ((center - hit->point).dot(hit->normal) - _settings.radius > reach) continue;
      if (!middle) middle = middleSupported(feet);
      if (!*middle) return {};
      ground = hit->normal;
   }
   return ground;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<V3> CharacterController3D::dropOnto(const V3& feet, float distance) const {
   // down in pieces no longer than half the radius, so it can't drop through a thin floor
   const int pieces = std::max(1, (int)std::ceil(distance / (_settings.radius * 0.5f)));
   for (int i = 1; i <= pieces; i++) {
      V3 at = feet - V3(0, distance * i / pieces, 0);
      const auto contacts = _world->contacts(capsuleAt(at), _settings.mask);
      if (contacts.empty()) continue;
      // It's met something: if there's ground in it, stand on that; if not (a wall, a steep slope), it doesn't drop.
      // Edges out past the perch radius aren't ground here: they're what it's walked off, and are walls to be kept
      // clear of on the way down.
      if (std::none_of(contacts.begin(), contacts.end(), [&](const WorldContact& c){return isGround(c, at, false);})) {
         bool wall = false, ceiling = false;
         depenetrate(at, nullptr, wall, ceiling, true, nullptr, false);
         if (ceiling || _world->overlaps(capsuleAt(at), _settings.mask)) return {};
         continue;
      }
      bool wall = false, ceiling = false;
      depenetrate(at, nullptr, wall, ceiling, true, nullptr, false);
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

   const Slide moved = slide(_feet, velocity, dt, wasOnGround);
   result.velocity = moved.velocity;
   result.hitWall = moved.hitWall;
   result.hitCeiling = moved.hitCeiling;
   result.stepRise = moved.stepped;

   // Still on the ground? As far below as the steepest walkable slope could have fallen away, over how far it went:
   // going down a slope, however fast, it keeps to it (and is settled onto it, below), not stepping down it.
   const V3 across = moved.feet - V3(0, moved.feet.y, 0) - (_feet - V3(0, _feet.y, 0));
   const float probe = _settings.groundProbe + (wasOnGround ? across.magnitude() * _maxSlopeTangent : 0);
   _feet = moved.feet;
   // walked off a step: down onto the one below at once, if it's within a step, rather than flying off it
   auto ground = groundUnder(_feet, probe);
   if (!ground && wasOnGround && velocity.y <= 0) {
      if (auto landed = dropOnto(_feet, _settings.stepHeight)) {
         result.stepRise += landed->y - _feet.y;
         _feet = *landed;
         ground = groundUnder(_feet);
      }
   }
   if (result.velocity.y > 0) ground.reset(); //going up (just jumped, say): not on the ground, however near it still is
   // on the ground, but maybe a hair above it (it came within the probe while falling, or walking down a slope): settle
   // onto it, so it doesn't hover there
   if (ground) {
      if (auto settled = dropOnto(_feet, probe / std::max(ground->y, 0.1f) + _settings.skin * 2)) {
         // (a step up that settles back, as when the round bottom's pushed up by an edge it brushes and is then clear
         // of: the feet didn't really jump, so what it settled undoes it, as far as it goes and no further)
         const float settledBy = settled->y - _feet.y;
         // And settled down from flat ground onto flat ground, it's come off a ledge (a low one, within the probe): a
         // step down, eased over as any is. (Settled down a slope, or off its foot, it's only kept to the ground.)
         constexpr float FLAT = 0.999f;
         if (result.stepRise > 0 && settledBy < 0) result.stepRise = std::max(0.f, result.stepRise + settledBy);
         else if (wasOnGround && _groundNormal.y > FLAT && ground->y > FLAT && settledBy < -_settings.skin * 4) result.stepRise += settledBy;
         _feet = *settled; //(straight down to a slope is further than the probe; and a hair more, to be sure to touch it)
      }
   }
   _onGround = ground.has_value();
   _groundNormal = ground.value_or(V3(0, 1, 0));
   if (_onGround && result.velocity.y < 0) result.velocity.y = 0;
   result.onGround = _onGround;
   result.groundNormal = _groundNormal;
   result.stepped = std::fabs(result.stepRise) > _settings.skin * 4;
   return result;
}
