// Skeletal animation without raylib: the maths, skeletons, poses, clips, and the animator's layers, crossfades, blends,
// events and modifiers, and that it all comes out the same twice.
#include <memory>
#include <numbers>
#include "Animator.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "animation must not include raylib"
#endif

using namespace ReyEngine;
using namespace ReyEngine::Animation3D;
using UnitTest::near;

namespace {
   constexpr float PI = std::numbers::pi_v<float>;
   bool nearV(const V3& a, const V3& b, float eps = 1e-4f){return (a - b).magnitude() <= eps;}
   bool nearM(const Mat4& a, const Mat4& b, float eps = 1e-4f){
      for (int i = 0; i < 16; i++) if (std::fabs(a.m[i] - b.m[i]) > eps) return false;
      return true;
   }
   bool sameRotation(const Quat& a, const Quat& b, float eps = 1e-4f){return std::fabs(std::fabs(a.dot(b)) - 1) < eps;}

   /// root, a spine on it, a head on that, and an arm off the spine
   std::shared_ptr<Skeleton> makeSkeleton(){
      auto s = std::make_shared<Skeleton>();
      s->addBone("root", NO_BONE, {});
      s->addBone("spine", 0, {V3(0, 1, 0)});
      s->addBone("head", 1, {V3(0, 0.5f, 0)});
      s->addBone("arm", 1, {V3(0.3f, 0.4f, 0)});
      return s;
   }
   /// a clip turning one bone about y from 0 to radians over its duration, with a key half way
   std::shared_ptr<AnimationClip> turning(const std::string& name, size_t bone, float radians, float duration){
      auto clip = std::make_shared<AnimationClip>();
      clip->name = name;
      clip->duration = duration;
      BoneTrack track{bone};
      track.rotation.times = {0, duration / 2, duration};
      track.rotation.values = {Quat{}, Quat::axisAngle({0, 1, 0}, radians / 2), Quat::axisAngle({0, 1, 0}, radians)};
      clip->tracks.push_back(track);
      return clip;
   }
   /// a clip holding one bone at a translation
   std::shared_ptr<AnimationClip> holding(const std::string& name, size_t bone, V3 at, float duration = 1){
      auto clip = std::make_shared<AnimationClip>();
      clip->name = name;
      clip->duration = duration;
      BoneTrack track{bone};
      track.translation.times = {0};
      track.translation.values = {at};
      clip->tracks.push_back(track);
      return clip;
   }
}

int main(){
   {  // the maths: rotations, transforms, matrices
      const Quat q = Quat::axisAngle({0, 1, 0}, PI / 2);
      CHECK(nearV(q.rotate({1, 0, 0}), {0, 0, -1}));                       //a quarter turn left about y takes x to -z
      CHECK(nearV((q * q).rotate({1, 0, 0}), {-1, 0, 0}));
      CHECK(nearV((q * q.conjugate()).rotate({1, 2, 3}), {1, 2, 3}));
      const Quat flipped{-q.x, -q.y, -q.z, -q.w};
      CHECK(sameRotation(Quat::nlerp(q, flipped, 0.5f), q));             //the same turn, not through nothing
      CHECK(sameRotation(Quat::nlerp(Quat{}, q, 0.5f), Quat::axisAngle({0, 1, 0}, PI / 4)));
      const Trs t{V3(1, 2, 3), Quat::axisAngle(V3(1, 1, 0).normalize().value(), 0.7f), V3(1, 2, 3)};
      const Mat4 m = Mat4::fromTrs(t);
      CHECK(nearV(m.point({1, 1, 1}), t.apply({1, 1, 1})));
      CHECK(nearM(m * m.inverse(), Mat4::identity()));
      const Trs back = m.toTrs();
      CHECK(nearV(back.translation, t.translation) && nearV(back.scale, t.scale) && sameRotation(back.rotation, t.rotation));
      for (float a : {0.1f, 1.5f, 3.f, -2.f}) {                           //every branch of the matrix to rotation
         for (const V3 axis : {V3(1, 0, 0), V3(0, 1, 0), V3(0, 0, 1)}) {
            const Quat r = Quat::axisAngle(axis, a);
            CHECK(sameRotation(Mat4::fromTrs({{}, r}).toTrs().rotation, r));
         }
      }
   }
   {  // skeletons: parents first, names unique, finding bones, and the rest pose
      auto s = makeSkeleton();
      CHECK(s->size() == 4 && s->find("head") == 2u && !s->find("tail"));
      CHECK(!s->addBone("bad", 9, {}) && !s->addBone("head", 0, {}));
      CHECK(s->isWithin(2, 1) && s->isWithin(3, 0) && !s->isWithin(3, 2) && s->isWithin(1, 1));
      CHECK(nearV(s->restModel()[2].translation(), {0, 1.5f, 0}) && nearV(s->restModel()[3].translation(), {0.3f, 1.4f, 0}));
      CHECK(nearM(s->restModel()[3] * s->bone(3).inverseBind, Mat4::identity()));
   }
   {  // poses: model space from local, back again, and skinning (identity at rest)
      auto s = makeSkeleton();
      Pose pose = Pose::rest(*s);
      std::vector<Mat4> model, skinning;
      modelFromLocal(*s, pose, model);
      skinningFromModel(*s, model, skinning);
      bool identity = true;
      for (auto& k : skinning) identity &= nearM(k, Mat4::identity());
      CHECK(identity);
      pose.local[0].rotation = Quat::axisAngle({0, 1, 0}, PI / 2);      //the whole body turned a quarter left
      pose.local[1].rotation = Quat::axisAngle({1, 0, 0}, 0.3f);
      modelFromLocal(*s, pose, model);
      CHECK(nearV(model[1].translation(), {0, 1, 0}));
      const Pose back = localFromModel(*s, model);
      bool same = true;
      for (size_t i = 0; i < s->size(); i++) {
         same &= nearV(back.local[i].translation, pose.local[i].translation) && sameRotation(back.local[i].rotation, pose.local[i].rotation);
      }
      CHECK(same);
      skinningFromModel(*s, model, skinning);
      CHECK(nearV(skinning[3].point({0.3f, 1.4f, 0}), model[3].translation())); //a vertex at the arm goes with the arm
   }
   {  // keys: linear between, held before and after, stepped
      Keys<V3> k;
      k.times = {0, 1, 3};
      k.values = {V3(0, 0, 0), V3(2, 0, 0), V3(2, 4, 0)};
      CHECK(nearV(k.sample(0.5f), {1, 0, 0}) && nearV(k.sample(2), {2, 2, 0}));
      CHECK(nearV(k.sample(-1), {0, 0, 0}) && nearV(k.sample(9), {2, 4, 0}));
      k.interpolation = Interpolation::STEP;
      CHECK(nearV(k.sample(0.99f), {0, 0, 0}) && nearV(k.sample(1.5f), {2, 0, 0}));
   }
   {  // a clip sets only the bones it has tracks for
      auto s = makeSkeleton();
      Pose pose = Pose::rest(*s);
      pose.local[3].translation = {9, 9, 9};
      turning("turn", 1, PI, 2)->sample(1, pose);
      CHECK(sameRotation(pose.local[1].rotation, Quat::axisAngle({0, 1, 0}, PI / 2)) && nearV(pose.local[3].translation, {9, 9, 9}));
   }
   {  // the animator plays a clip: through it, round again, or holding at the end
      auto s = makeSkeleton();
      Animator a(s);
      a.play(0, turning("turn", 1, PI, 2), {1, true, 0});
      a.advance(1);
      CHECK(near(a.getPhase(0), 0.5f) && sameRotation(a.pose().local[1].rotation, Quat::axisAngle({0, 1, 0}, PI / 2)));
      a.advance(1.5f);
      CHECK(near(a.getPhase(0), 0.25f));
      a.play(0, turning("once", 1, PI, 2), {1, false, 0});
      a.advance(5);
      CHECK(near(a.getPhase(0), 1) && sameRotation(a.pose().local[1].rotation, Quat::axisAngle({0, 1, 0}, PI)));
      a.play(0, turning("fast", 1, PI, 2), {2, true, 0});
      a.advance(0.5f);
      CHECK(near(a.getPhase(0), 0.5f));
   }
   {  // crossfading: half way through the fade, half way between; after it, only the new clip, the old one gone
      auto s = makeSkeleton();
      Animator a(s);
      a.play(0, holding("here", 0, {0, 0, 0}), {1, true, 0});
      a.play(0, holding("there", 0, {2, 0, 0}), {1, true, 0.2f});
      a.advance(0.1f);
      CHECK(nearV(a.pose().local[0].translation, {1, 0, 0}));
      a.advance(0.2f);
      CHECK(nearV(a.pose().local[0].translation, {2, 0, 0}) && a.getClip(0)->name == "there");
      a.play(0, holding("back", 0, {0, 0, 0}), {1, true, 0.2f});        //a fade from a fade
      a.advance(0.05f);
      a.play(0, holding("again", 0, {4, 0, 0}), {1, true, 0.2f});
      a.advance(0.25f);
      CHECK(nearV(a.pose().local[0].translation, {4, 0, 0}));
   }
   {  // layers: one masked to the spine and under it moves only those, by its weight
      auto s = makeSkeleton();
      Animator a(s);
      a.play(0, holding("stand", 0, {0, 0, 5}), {1, true, 0});
      const size_t upper = a.addLayer(BoneMask::subtree(*s, 1), 1);
      auto aim = std::make_shared<AnimationClip>();
      aim->duration = 1;
      for (size_t bone : {0u, 1u, 3u}) {
         BoneTrack t{bone};
         t.translation.times = {0};
         t.translation.values = {V3(1, 1, 1)};
         aim->tracks.push_back(t);
      }
      a.play(upper, aim, {1, true, 0});
      a.advance(0.1f);
      CHECK(nearV(a.pose().local[0].translation, {0, 0, 5}));             //the root: not in the mask
      CHECK(nearV(a.pose().local[1].translation, {1, 1, 1}) && nearV(a.pose().local[3].translation, {1, 1, 1}));
      CHECK(nearV(a.pose().local[2].translation, {0, 0.5f, 0}));          //the head: in the mask, but not in the clip
      a.setWeight(upper, 0.5f);
      CHECK(nearV(a.pose().local[1].translation, {0.5f, 1, 0.5f}));
      a.stop(upper, 0.2f);
      a.advance(0.3f);
      CHECK(nearV(a.pose().local[1].translation, {0, 1, 0}));             //faded out: as the base layer has it
   }
   {  // a 1D blend: in step, the duration and pose between the two clips either side of the parameter
      auto s = makeSkeleton();
      Animator a(s);
      a.play(0, Blend1D{{{holding("idle", 0, {0, 0, 0}, 1), 0}, {holding("walk", 0, {2, 0, 0}, 0.5f), 2}, {holding("run", 0, {6, 0, 0}, 0.4f), 6}}}, {1, true, 0});
      a.setParameter(0, 1);
      CHECK(nearV(a.pose().local[0].translation, {1, 0, 0}));
      a.advance(0.375f);                                                  //half way through a 0.75 s blend
      CHECK(near(a.getPhase(0), 0.5f));
      a.setParameter(0, 4);
      CHECK(nearV(a.pose().local[0].translation, {4, 0, 0}) && a.getClip(0)->name == "run");
      a.setParameter(0, 10);
      CHECK(nearV(a.pose().local[0].translation, {6, 0, 0}));
   }
   {  // events: once each time round, never twice, and the end of a clip that doesn't loop, once
      auto s = makeSkeleton();
      auto clip = turning("walk", 1, 1, 1);
      clip->events = {{0, "left foot"}, {0.5f, "right foot"}};
      Animator a(s);
      a.play(0, clip, {1, true, 0});
      int left = 0, right = 0;
      for (int i = 0; i < 300; i++) {
         for (auto& e : a.advance(0.01f)) {left += e.name == "left foot"; right += e.name == "right foot";}
      }
      CHECK(left == 3 && right == 3);                                     //left at 0, 1 and 2; right at 0.5, 1.5 and 2.5
      auto once = turning("die", 1, 1, 1);
      once->events = {{1, "dead"}};
      a.play(0, once, {1, false, 0});
      int dead = 0;
      for (int i = 0; i < 300; i++) for (auto& e : a.advance(0.01f)) dead += e.name == "dead";
      CHECK(dead == 1);
   }
   {  // modifiers run after the layers, in order
      struct Nod : PoseModifier {
         void modify(const Skeleton& skeleton, Pose& pose) override {pose.local[*skeleton.find("head")].translation.y += 1;}
      };
      auto s = makeSkeleton();
      Animator a(s);
      a.addModifier(std::make_shared<Nod>());
      a.addModifier(std::make_shared<Nod>());
      CHECK(near(a.pose().local[2].translation.y, 2.5f) && nearV(a.model()[2].translation(), {0, 3.5f, 0}));
   }
   {  // the same animation twice, the same to the last bit
      auto run = [](){
         auto s = makeSkeleton();
         Animator a(s);
         a.play(0, Blend1D{{{turning("a", 1, 1, 1), 0}, {turning("b", 1, -2, 0.7f), 1}}});
         const size_t top = a.addLayer(BoneMask::subtree(*s, 3), 0.7f);
         a.play(top, turning("c", 3, 3, 1.3f));
         for (int i = 0; i < 500; i++) {
            a.setParameter(0, (float)(i % 50) / 50);
            if (i == 200) a.play(0, turning("d", 2, 2, 0.9f), {1.3f, true, 0.3f});
            a.advance(1.f / 120);
         }
         return a.model();
      };
      const auto x = run(), y = run();
      bool same = true;
      for (size_t i = 0; i < x.size(); i++) same &= x[i].m == y[i].m;
      CHECK(same);
   }
   return UnitTest::result();
}
