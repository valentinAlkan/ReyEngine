#include "Pose.h"
#include <algorithm>

using namespace ReyEngine::Animation3D;

/////////////////////////////////////////////////////////////////////////////////////////
Pose Pose::rest(const Skeleton& skeleton) {
   Pose pose;
   pose.local.reserve(skeleton.size());
   for (const Bone& b : skeleton.bones()) pose.local.push_back(b.rest);
   return pose;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::Animation3D::modelFromLocal(const Skeleton& skeleton, const Pose& pose, std::vector<Mat4>& model) {
   model.resize(skeleton.size());
   for (size_t i = 0; i < skeleton.size(); i++) {
      const Mat4 local = Mat4::fromTrs(i < pose.local.size() ? pose.local[i] : skeleton.bone(i).rest);
      const int parent = skeleton.bone(i).parent;
      model[i] = parent == NO_BONE ? local : model[(size_t)parent] * local;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Pose ReyEngine::Animation3D::localFromModel(const Skeleton& skeleton, const std::vector<Mat4>& model) {
   Pose pose;
   pose.local.resize(skeleton.size());
   for (size_t i = 0; i < skeleton.size() && i < model.size(); i++) {
      const int parent = skeleton.bone(i).parent;
      pose.local[i] = (parent == NO_BONE ? model[i] : model[(size_t)parent].inverse() * model[i]).toTrs();
   }
   return pose;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::Animation3D::skinningFromModel(const Skeleton& skeleton, const std::vector<Mat4>& model, std::vector<Mat4>& skinning) {
   skinning.resize(skeleton.size());
   for (size_t i = 0; i < skeleton.size(); i++) skinning[i] = model[i] * skeleton.bone(i).inverseBind;
}

/////////////////////////////////////////////////////////////////////////////////////////
BoneMask BoneMask::subtree(const Skeleton& skeleton, size_t root, float weight) {
   BoneMask mask{std::vector<float>(skeleton.size(), 0)};
   for (size_t i = 0; i < skeleton.size(); i++) if (skeleton.isWithin(i, root)) mask.weights[i] = weight;
   return mask;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ReyEngine::Animation3D::blend(const Pose& a, const Pose& b, float t, Pose& out, const BoneMask* mask) {
   const size_t n = std::min(a.local.size(), b.local.size());
   out.local.resize(n);
   for (size_t i = 0; i < n; i++) {
      const float w = mask ? t * (*mask)[i] : t;
      if (w <= 0) out.local[i] = a.local[i];
      else if (w >= 1) out.local[i] = b.local[i];
      else out.local[i] = Trs::lerp(a.local[i], b.local[i], w);
   }
}
