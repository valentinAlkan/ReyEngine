#include "Animator.h"
#include <algorithm>

using namespace ReyEngine::Animation3D;

namespace {
   constexpr size_t MAX_FADING = 4; //motions fading out under a layer's current one, at most
}

/////////////////////////////////////////////////////////////////////////////////////////
Animator::Animator(std::shared_ptr<const Skeleton> skeleton)
: _skeleton(std::move(skeleton))
{
   _layers.push_back({});
   _pose = Pose::rest(*_skeleton);
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t Animator::addLayer(std::optional<BoneMask> mask, float weight) {
   _layers.push_back({std::move(mask), weight, 0, {}});
   _dirty = true;
   return _layers.size() - 1;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::setWeight(size_t layer, float weight) {
   _layers.at(layer).weight = std::clamp(weight, 0.f, 1.f);
   _dirty = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::start(size_t layer, Motion motion) {
   Layer& l = _layers.at(layer);
   motion.fadeIn = (l.motions.empty() || motion.options.fade <= 0) ? 1 : 0;
   if (motion.fadeIn >= 1) l.motions.clear();
   l.motions.push_back(std::move(motion));
   if (l.motions.size() > MAX_FADING + 1) l.motions.erase(l.motions.begin(), l.motions.end() - (long)(MAX_FADING + 1));
   _dirty = true;
}

void Animator::play(size_t layer, std::shared_ptr<const AnimationClip> clip, const PlayOptions& options) {start(layer, {std::move(clip), {}, options});}
void Animator::play(size_t layer, Blend1D blend, const PlayOptions& options) {start(layer, {nullptr, std::move(blend), options});}
void Animator::stop(size_t layer, float fade) {start(layer, {nullptr, {}, PlayOptions{1, false, fade}});}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::setParameter(size_t layer, float value) {
   _layers.at(layer).parameter = value;
   _dirty = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
float Animator::getPhase(size_t layer) const {
   const Layer& l = _layers.at(layer);
   return l.motions.empty() ? 0 : l.motions.back().phase;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<const AnimationClip> Animator::getClip(size_t layer) const {
   const Layer& l = _layers.at(layer);
   if (l.motions.empty()) return {};
   const Motion& m = l.motions.back();
   if (m.clip) return m.clip;
   const Mix x = mix(m, l.parameter);
   const AnimationClip* most = x.t < 0.5f || !x.b ? x.a : x.b;
   for (auto& e : m.blend.entries) if (e.clip.get() == most) return e.clip;
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::addModifier(std::shared_ptr<PoseModifier> modifier) {
   _modifiers.push_back(std::move(modifier));
   _dirty = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
Animator::Mix Animator::mix(const Motion& motion, float parameter) const {
   if (motion.clip) return {motion.clip.get(), nullptr, 0};
   const auto& e = motion.blend.entries;
   if (e.empty()) return {};
   if (e.size() == 1 || parameter <= e.front().at) return {e.front().clip.get(), nullptr, 0};
   if (parameter >= e.back().at) return {e.back().clip.get(), nullptr, 0};
   size_t i = 0;
   while (i + 2 < e.size() && parameter >= e[i + 1].at) i++;
   const float span = e[i + 1].at - e[i].at;
   return {e[i].clip.get(), e[i + 1].clip.get(), span > 0 ? (parameter - e[i].at) / span : 0};
}

/////////////////////////////////////////////////////////////////////////////////////////
float Animator::duration(const Motion& motion, float parameter) const {
   const Mix x = mix(motion, parameter);
   if (!x.a) return 0;
   if (!x.b) return x.a->duration;
   return x.a->duration + (x.b->duration - x.a->duration) * x.t;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::sample(const Motion& motion, float parameter, const Pose& base, Pose& out) {
   out = base;
   const Mix x = mix(motion, parameter);
   if (!x.a) return; //nothing: as base has it
   x.a->sample(motion.phase * x.a->duration, out);
   if (x.b) {
      _scratch = base;
      x.b->sample(motion.phase * x.b->duration, _scratch);
      blend(out, _scratch, x.t, out);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<FiredEvent> Animator::advance(float dt) {
   std::vector<FiredEvent> fired;
   if (dt <= 0) return fired;
   for (size_t li = 0; li < _layers.size(); li++) {
      Layer& l = _layers[li];
      for (size_t mi = 0; mi < l.motions.size(); mi++) {
         Motion& m = l.motions[mi];
         const bool current = mi + 1 == l.motions.size();
         if (current && m.fadeIn < 1) m.fadeIn = std::min(1.f, m.fadeIn + dt / m.options.fade);
         const float length = duration(m, l.parameter);
         if (length <= 0) continue;
         const float before = m.phase;
         float after = before + dt * m.options.speed / length;
         bool wrapped = false;
         if (m.options.loop) {
            while (after >= 1) {after -= 1; wrapped = true;}
         } else {
            after = std::min(after, 1.f);
         }
         m.phase = after;
         // events passed, in [before, after) (at the end of a clip that doesn't loop, the end too), current motion only
         if (!current) continue;
         const Mix x = mix(m, l.parameter);
         const AnimationClip* clip = (x.b && x.t >= 0.5f) ? x.b : x.a;
         for (const ClipEvent& e : clip->events) {
            const float at = clip->duration > 0 ? e.time / clip->duration : 0;
            const bool passed = wrapped ? (at >= before || at < after)
                                        : (at >= before && (at < after || (!m.options.loop && after >= 1 && before < 1 && at <= 1)));
            if (passed) fired.push_back({li, clip->name, e.name});
         }
      }
      // faded in: what it faded from is gone
      if (!l.motions.empty() && l.motions.back().fadeIn >= 1 && l.motions.size() > 1) l.motions.erase(l.motions.begin(), l.motions.end() - 1);
   }
   _dirty = true;
   return fired;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Animator::evaluate() {
   _pose = Pose::rest(*_skeleton);
   for (const Layer& l : _layers) {
      if (l.weight <= 0 || l.motions.empty()) continue;
      // the oldest motion still fading out, then each newer one over it by how far it's faded in
      sample(l.motions.front(), l.parameter, _pose, _layerPose);
      for (size_t i = 1; i < l.motions.size(); i++) {
         sample(l.motions[i], l.parameter, _pose, _motionPose);
         blend(_layerPose, _motionPose, l.motions[i].fadeIn, _layerPose);
      }
      blend(_pose, _layerPose, l.weight, _pose, l.mask ? &*l.mask : nullptr);
   }
   for (auto& modifier : _modifiers) modifier->modify(*_skeleton, _pose);
   _dirty = false;
   _modelDirty = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
const Pose& Animator::pose() {
   if (_dirty) evaluate();
   return _pose;
}

/////////////////////////////////////////////////////////////////////////////////////////
const std::vector<Mat4>& Animator::model() {
   if (_dirty) evaluate();
   if (_modelDirty) {
      modelFromLocal(*_skeleton, _pose, _model);
      _modelDirty = false;
   }
   return _model;
}
