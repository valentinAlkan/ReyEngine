#include "AnimationClip.h"

using namespace ReyEngine::Animation3D;

/////////////////////////////////////////////////////////////////////////////////////////
void AnimationClip::sample(float time, Pose& pose) const {
   for (const BoneTrack& track : tracks) {
      if (track.bone >= pose.local.size()) continue;
      Trs& t = pose.local[track.bone];
      if (!track.translation.empty()) t.translation = track.translation.sample(time);
      if (!track.rotation.empty()) t.rotation = track.rotation.sample(time);
      if (!track.scale.empty()) t.scale = track.scale.sample(time);
   }
}
