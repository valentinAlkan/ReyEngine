#pragma once
#include <algorithm>
#include <cmath>
#include "ReyMath3D.h"

// How loud a sound somewhere in a 3D world is to someone listening, and from which side: maths only (nothing of raylib),
// for whatever plays it.
namespace ReyEngine {
   /// who's listening: where, and which way they face (their up, to tell their left from their right)
   struct Listener3D {
      Vec3<float> position;
      Vec3<float> forward{0, 0, -1};
      Vec3<float> up{0, 1, 0};
   };
   /// how a sound fades with distance: at full volume out to near (metres), quieter further out (as near / distance),
   /// silent from far on (it fades to nothing on the way). Spread: how far to one side it can be heard (1: wholly in
   /// one ear; less keeps a little in the other, as a real head does).
   struct Falloff3D {
      float near = 2;
      float far = 50;
      float spread = 0.8f;
   };
   /// how it's heard: volume 0 to 1, pan -1 (left) to 1 (right)
   struct Heard3D {
      float volume = 0;
      float pan = 0;
   };

   [[nodiscard]] inline Heard3D hear(const Listener3D& listener, const Vec3<float>& at, const Falloff3D& falloff = {}){
      Heard3D heard;
      const Vec3<float> to = at - listener.position;
      const float d = to.magnitude();
      if (!(d < falloff.far)) return heard;
      heard.volume = 1;
      if (d > falloff.near) {
         const float t = (d - falloff.near) / std::max(falloff.far - falloff.near, 1e-6f);
         heard.volume = falloff.near / d * (1 - t * t);
      }
      // to the side: along the listener's right; a sound right at them is in both ears
      const auto right = listener.forward.cross(listener.up).normalize();
      if (right && d > 1e-4f) heard.pan = std::clamp(to.dot(*right) / d, -1.f, 1.f) * falloff.spread * std::min(1.f, d / 0.5f);
      return heard;
   }
}
