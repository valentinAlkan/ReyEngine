#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "AnimationClip.h"

namespace ReyEngine::Animation3D {
   /// how a layer plays what it's given
   struct PlayOptions {
      float speed = 1;      //times as fast
      bool loop = true;     //round again at the end; else it holds the last frame
      float fade = 0.2f;    //seconds to crossfade from what was playing
   };

   /// Clips blended by a parameter (speed, say: idle at 0, walk at 2, run at 6). They play in step: each at the same
   /// fraction of the way through, so feet stay in time.
   struct Blend1D {
      struct Entry {
         std::shared_ptr<const AnimationClip> clip;
         float at;          //the parameter at which it's all this clip (entries in increasing order of it)
      };
      std::vector<Entry> entries;
   };

   /// a clip event a layer passed
   struct FiredEvent {
      size_t layer;
      std::string clip;
      std::string name;
   };

   /// Something that changes the pose after the layers have made it: IK (a foot onto a step, a hand onto a gun), a
   /// ragdoll's bodies blended in, a look at. Modifiers run in the order they're added, on the local pose; they can
   /// work in model space by modelFromLocal and localFromModel.
   class PoseModifier {
   public:
      virtual ~PoseModifier() = default;
      virtual void modify(const Skeleton& skeleton, Pose& pose) = 0;
   };

   /// Plays animation on one skeleton: layers of clips (or blends of them), each over the ones under it by its weight
   /// and its mask, crossfading as what they play changes, then pose modifiers. Layer 0 is the whole body; others are
   /// added (an upper body layer, say, masked to the spine and up). Deterministic: time comes only from advance.
   class Animator {
   public:
      explicit Animator(std::shared_ptr<const Skeleton> skeleton);
      [[nodiscard]] const Skeleton& getSkeleton() const {return *_skeleton;}

      /// a layer over the others; its index
      size_t addLayer(std::optional<BoneMask> mask = {}, float weight = 1);
      [[nodiscard]] size_t layerCount() const {return _layers.size();}
      void setWeight(size_t layer, float weight);
      [[nodiscard]] float getWeight(size_t layer) const {return _layers.at(layer).weight;}

      /// play a clip on a layer, crossfading from what it was playing
      void play(size_t layer, std::shared_ptr<const AnimationClip> clip, const PlayOptions& options = {});
      /// play a blend of clips, by the layer's parameter
      void play(size_t layer, Blend1D blend, const PlayOptions& options = {});
      /// fade a layer out to nothing (it then leaves the layers under it as they are)
      void stop(size_t layer, float fade = 0.2f);
      /// the parameter a layer's blend goes by
      void setParameter(size_t layer, float value);
      /// how far through what a layer's playing, 0 to 1
      [[nodiscard]] float getPhase(size_t layer) const;
      /// the clip a layer plays, or that's most of its blend (none if it plays nothing)
      [[nodiscard]] std::shared_ptr<const AnimationClip> getClip(size_t layer) const;

      void addModifier(std::shared_ptr<PoseModifier> modifier);

      /// on by dt seconds; the clip events passed
      std::vector<FiredEvent> advance(float dt);
      /// the pose now (worked out when it's asked for, once after each change)
      [[nodiscard]] const Pose& pose();
      /// and each bone in the model's space
      [[nodiscard]] const std::vector<Mat4>& model();
   private:
      struct Motion {
         std::shared_ptr<const AnimationClip> clip;
         Blend1D blend;
         PlayOptions options;
         float phase = 0;      //0 to 1 through it
         float fadeIn = 1;     //0 to 1 into it, from what played before
         [[nodiscard]] bool empty() const {return !clip && blend.entries.empty();}
      };
      struct Layer {
         std::optional<BoneMask> mask;
         float weight = 1;
         float parameter = 0;
         std::vector<Motion> motions; //oldest first: the last is what it's playing, the rest fading out under it
      };
      void start(size_t layer, Motion motion);
      /// a motion's clips by the layer's parameter, and how much of each: one, or two to blend
      struct Mix {const AnimationClip* a = nullptr; const AnimationClip* b = nullptr; float t = 0;};
      [[nodiscard]] Mix mix(const Motion& motion, float parameter) const;
      [[nodiscard]] float duration(const Motion& motion, float parameter) const;
      /// a motion's pose over base (bones it doesn't move stay as base has them)
      void sample(const Motion& motion, float parameter, const Pose& base, Pose& out);
      void evaluate();

      std::shared_ptr<const Skeleton> _skeleton;
      std::vector<Layer> _layers;
      std::vector<std::shared_ptr<PoseModifier>> _modifiers;
      Pose _pose, _layerPose, _motionPose, _scratch;
      std::vector<Mat4> _model;
      bool _dirty = true, _modelDirty = true;
   };
}
