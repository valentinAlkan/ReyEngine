#pragma once
#include <string>
#include <vector>
#include "Pose.h"

namespace ReyEngine::Animation3D {
   enum class Interpolation {STEP, LINEAR};

   /// a value over time: keyframes, at increasing times, and how to go between them
   template <typename T>
   struct Keys {
      std::vector<float> times;
      std::vector<T> values;
      Interpolation interpolation = Interpolation::LINEAR;
      [[nodiscard]] bool empty() const {return times.empty();}
      /// at a time: before the first key, the first; after the last, the last
      [[nodiscard]] T sample(float time) const;
   };

   /// what a clip does to one bone (any of these may be empty: that part stays as it is)
   struct BoneTrack {
      size_t bone;
      Keys<V3> translation;
      Keys<Quat> rotation;
      Keys<V3> scale;
   };

   /// something to happen at a moment in a clip: a footstep, a weapon firing, where a limb can come off
   struct ClipEvent {
      float time;
      std::string name;
   };

   /// A clip of animation, for one skeleton: tracks for some of its bones, and events.
   struct AnimationClip {
      std::string name;
      float duration = 0;            //seconds
      std::vector<BoneTrack> tracks;
      std::vector<ClipEvent> events; //by time
      /// set the tracked bones of pose to how they are at time (seconds, within the duration); the others aren't touched
      void sample(float time, Pose& pose) const;
   };

   /////////////////////////////////////////////////////////////////////////////////////////
   template <typename T>
   T Keys<T>::sample(float time) const {
      if (times.size() == 1 || time <= times.front()) return values.front();
      if (time >= times.back()) return values.back();
      // the key at or before time, and the one after
      size_t lo = 0, hi = times.size() - 1;
      while (hi - lo > 1) {
         const size_t mid = (lo + hi) / 2;
         if (times[mid] <= time) lo = mid; else hi = mid;
      }
      if (interpolation == Interpolation::STEP) return values[lo];
      const float t = (time - times[lo]) / (times[hi] - times[lo]);
      if constexpr (std::is_same_v<T, Quat>) return Quat::nlerp(values[lo], values[hi], t);
      else return values[lo] + (values[hi] - values[lo]) * t;
   }
}
