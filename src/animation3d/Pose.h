#pragma once
#include <vector>
#include "Skeleton.h"

namespace ReyEngine::Animation3D {
   /// A pose: each bone's transform from its parent (local), as animation makes them. Model space (each bone in the
   /// model's space) is worked out from it when it's wanted: for drawing (skinning), and for what hangs off bones (hit
   /// zones). IK and ragdolls work in model space and come back with localFromModel.
   struct Pose {
      std::vector<Trs> local;
      static Pose rest(const Skeleton& skeleton);
   };

   /// each bone's transform in the model's space
   void modelFromLocal(const Skeleton& skeleton, const Pose& pose, std::vector<Mat4>& model);
   /// back from model space to a pose (for a ragdoll's bodies, say, or an IK solve)
   [[nodiscard]] Pose localFromModel(const Skeleton& skeleton, const std::vector<Mat4>& model);
   /// what a skinned mesh needs: each bone's model transform times its inverse bind (identity at rest)
   void skinningFromModel(const Skeleton& skeleton, const std::vector<Mat4>& model, std::vector<Mat4>& skinning);

   /// How much each bone takes part in a blend, 0 to 1: so an upper body layer can aim while the legs run.
   struct BoneMask {
      std::vector<float> weights;
      static BoneMask all(const Skeleton& skeleton, float weight = 1){return {std::vector<float>(skeleton.size(), weight)};}
      /// a bone and everything under it
      static BoneMask subtree(const Skeleton& skeleton, size_t root, float weight = 1);
      [[nodiscard]] float operator[](size_t bone) const {return bone < weights.size() ? weights[bone] : 0;}
   };

   /// out = a blended toward b by t (0: a, 1: b), each bone by t times its mask weight if there's a mask. out may be a.
   void blend(const Pose& a, const Pose& b, float t, Pose& out, const BoneMask* mask = nullptr);
}
