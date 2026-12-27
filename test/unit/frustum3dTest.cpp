// What a camera can see, and the boxes culled to it: a frustum from a camera's matrices calls in what's in front of
// it and out what's behind, beside, past the far plane, a box moved, turned or stretched as it lies; never out what
// any of shows (boxes all over, against points of them projected as raylib would). And a skinned model's box in a
// pose: around every vertex as skinned, however its bones are turned (a body lying down, limbs flung).
#include <cmath>
#include <cstdint>
#include "UnitTest.h"
#include "Frustum3D.h"
#include "SkinnedModel3D.h"
#include "Pose.h"

using namespace ReyEngine;
using namespace ReyEngine::Animation3D;

namespace {
   /// numbers from a seed, the same each run
   struct Numbers {
      uint64_t state;
      float next(){state = state * 6364136223846793005ull + 1442695040888963407ull; return (float)((state >> 40) & 0xFFFFFF) / (float)0xFFFFFF;}
      float range(float lo, float hi){return lo + (hi - lo) * next();}
   };
   /// whether a point in the scene lands inside clip space
   bool projectsInside(const Matrix& clip, const Vector3& p, bool zeroToOne = false) {
      const float x = clip.m0 * p.x + clip.m4 * p.y + clip.m8 * p.z + clip.m12;
      const float y = clip.m1 * p.x + clip.m5 * p.y + clip.m9 * p.z + clip.m13;
      const float z = clip.m2 * p.x + clip.m6 * p.y + clip.m10 * p.z + clip.m14;
      const float w = clip.m3 * p.x + clip.m7 * p.y + clip.m11 * p.z + clip.m15;
      return w > 0 && std::abs(x) <= w && std::abs(y) <= w && (zeroToOne ? (z >= 0 && z <= w) : std::abs(z) <= w);
   }
   float projectedDepth(const Matrix& proj, float eyeZ) {
      const float z = proj.m10 * eyeZ + proj.m14;
      const float w = proj.m11 * eyeZ + proj.m15;
      return z / w;
   }
}

int main(int argc, char** argv){
   // a camera at the origin looking down -z, 60 degrees high, 16:9, seeing from 5 cm to 1000 m
   const Matrix view = MatrixLookAt({0, 0, 0}, {0, 0, -1}, {0, 1, 0});
   const Matrix projection = MatrixPerspective(60 * DEG2RAD, 16.0 / 9.0, 0.05, 1000);
   const Frustum3D frustum = Frustum3D::fromCamera(view, projection);
   const Matrix clip = MatrixMultiply(view, projection);
   const Matrix none = MatrixIdentity();
   const Box<float> unit = Box<float>::fromCenter({0, 0, 0}, Size3<float>(1));
   {  // where a box is
      CHECK(frustum.mayShow(unit, MatrixTranslate(0, 0, -10)));     //ahead
      CHECK(!frustum.mayShow(unit, MatrixTranslate(0, 0, 10)));     //behind
      CHECK(!frustum.mayShow(unit, MatrixTranslate(100, 0, -10)));  //off to the right
      CHECK(!frustum.mayShow(unit, MatrixTranslate(-100, 0, -10))); //the left
      CHECK(!frustum.mayShow(unit, MatrixTranslate(0, 50, -10)));   //above
      CHECK(!frustum.mayShow(unit, MatrixTranslate(0, -50, -10)));  //below
      CHECK(!frustum.mayShow(unit, MatrixTranslate(0, 0, -1002)));  //past the far plane
      CHECK(frustum.mayShow(unit, MatrixTranslate(0, 0, -999)));    //just before it
      CHECK(frustum.mayShow(unit, MatrixTranslate(0, 0, 0.3f)));    //around the eye (reaching past the near plane)
      // half of the view's width at 10 m is 10 tan 30 16/9 = 10.26: a box straddling the right edge is seen
      CHECK(frustum.mayShow(unit, MatrixTranslate(10.6f, 0, -10)));
      CHECK(!frustum.mayShow(unit, MatrixTranslate(11.4f, 0, -10)));
      // its own place in the box: one off to the side, moved back
      CHECK(frustum.mayShow(Box<float>::fromCenter({-100, 0, 0}, Size3<float>(1)), MatrixTranslate(100, 0, -10)));
   }
   {  // a box as it lies: a pole along z, 100 m to the side and 10 ahead, reaches back into sight at its far end; turned
      // along y (standing up) it doesn't, and turned along x it reaches across
      const Box<float> pole = Box<float>::fromCenter({0, 0, 0}, Size3<float>(0.1f, 0.1f, 400));
      const Matrix there = MatrixTranslate(100, 0, -10);
      CHECK(frustum.mayShow(pole, there));
      CHECK(!frustum.mayShow(pole, MatrixMultiply(MatrixRotateX(90 * DEG2RAD), there)));
      CHECK(frustum.mayShow(pole, MatrixMultiply(MatrixRotateY(90 * DEG2RAD), there)));
      // stretched: a unit box at 15 m to the side, ten times as wide, reaches in
      CHECK(!frustum.mayShow(unit, MatrixTranslate(15, 0, -10)));
      CHECK(frustum.mayShow(unit, MatrixMultiply(MatrixScale(20, 1, 1), MatrixTranslate(15, 0, -10))));
   }
   {  // balls: ahead, behind, one big enough to reach in; and how much a transform grows them
      CHECK(frustum.mayShow(Vec3<float>(0, 0, -10), 0.5f));
      CHECK(!frustum.mayShow(Vec3<float>(0, 0, 10), 0.5f));
      CHECK(!frustum.mayShow(Vec3<float>(15, 0, -10), 1));
      CHECK(frustum.mayShow(Vec3<float>(15, 0, -10), 5));
      CHECK(UnitTest::near(Frustum3D::largestScale(MatrixMultiply(MatrixScale(1, 3, 2), MatrixRotateY(0.7f))), 3, 1e-5));
      CHECK(UnitTest::near(Frustum3D::largestScale(none), 1, 1e-6));
   }
   {  // never culls what shows: boxes all over, of all shapes, turned and stretched; any of their points projected
      // inside means the box must be called in
      Numbers n{12345};
      int shown = 0, culled = 0, wrong = 0;
      for (int k = 0; k < 4000; k++) {
         const Vec3<float> size(n.range(0.05f, 8), n.range(0.05f, 8), n.range(0.05f, 8));
         const Box<float> box = Box<float>::fromCenter({n.range(-2, 2), n.range(-2, 2), n.range(-2, 2)}, Size3<float>(size));
         Matrix t = MatrixScale(n.range(0.3f, 3), n.range(0.3f, 3), n.range(0.3f, 3));
         t = MatrixMultiply(t, MatrixRotate({n.range(-1, 1), n.range(-1, 1), n.range(0.1f, 1)}, n.range(0, 6.3f)));
         t = MatrixMultiply(t, MatrixTranslate(n.range(-60, 60), n.range(-40, 40), n.range(-80, 30)));
         bool anyInside = false;
         for (int i = 0; i <= 4 && !anyInside; i++) for (int j = 0; j <= 4 && !anyInside; j++) for (int l = 0; l <= 4 && !anyInside; l++) {
            const Vector3 local{box.x + box.width * i / 4, box.y + box.height * j / 4, box.z + box.depth * l / 4};
            anyInside = projectsInside(clip, Vector3Transform(local, t));
         }
         const bool may = frustum.mayShow(box, t);
         if (anyInside && !may) wrong++;
         if (may) shown++; else culled++;
      }
      std::printf("boxes all over: %d may show, %d culled, %d culled that show\n", shown, culled, wrong);
      CHECK(wrong == 0);
      CHECK(culled > 1000 && shown > 500); //(the test reaches both)
   }
   {  // Reversed-Z projections ([0, 1] clip depth: near -> 1, far -> 0) and frustum culling
      const Matrix revFinite = projectionWithClipPlanes(projection, 0.2f, 1000.f, true);
      CHECK(UnitTest::near(projectedDepth(revFinite, -0.2f), 1.f, 1e-6));
      CHECK(UnitTest::near(projectedDepth(revFinite, -1000.f), 0.f, 1e-6));
      CHECK(projectedDepth(revFinite, -10.f) > projectedDepth(revFinite, -50.f));
      CHECK(projectedDepth(revFinite, -50.f) > 0.f);
      // inverse projection round-trips eye-space Z (used by screen-space AO)
      const Matrix invRev = MatrixInvert(revFinite);
      for (float d : {0.5f, 5.f, 45.f, 200.f}) {
         const float ndcZ = projectedDepth(revFinite, -d);
         const float z = invRev.m10 * ndcZ + invRev.m14;
         const float w = invRev.m11 * ndcZ + invRev.m15;
         CHECK(UnitTest::near(z / w, -d, 1e-4));
      }
      // infinite far Reversed-Z
      const Matrix revInf = projectionWithClipPlanes(projection, 0.2f, 0.f, true);
      CHECK(UnitTest::near(projectedDepth(revInf, -0.2f), 1.f, 1e-6));
      CHECK(UnitTest::near(projectedDepth(revInf, -10000.f), 0.2f / 10000.f, 1e-7));
      // orthographic Reversed-Z
      const Matrix ortho = MatrixOrtho(-10, 10, -10, 10, 0.1, 100);
      const Matrix revOrtho = projectionWithClipPlanes(ortho, 0.5f, 50.f, true);
      CHECK(UnitTest::near(projectedDepth(revOrtho, -0.5f), 1.f, 1e-6));
      CHECK(UnitTest::near(projectedDepth(revOrtho, -50.f), 0.f, 1e-6));

      // finite Reversed-Z frustum matches [0, w] clip volume
      const Frustum3D revFrustum = Frustum3D::fromCamera(view, revFinite, true);
      const Matrix revClip = MatrixMultiply(view, revFinite);
      CHECK(revFrustum.mayShow(unit, MatrixTranslate(0, 0, -10)));
      CHECK(!revFrustum.mayShow(unit, MatrixTranslate(0, 0, 10)));
      CHECK(!revFrustum.mayShow(unit, MatrixTranslate(0, 0, -1002)));
      CHECK(revFrustum.mayShow(unit, MatrixTranslate(0, 0, -999)));
      // infinite Reversed-Z frustum never culls by far plane, still culls behind near
      const Frustum3D infFrustum = Frustum3D::fromCamera(view, revInf, true);
      CHECK(infFrustum.mayShow(unit, MatrixTranslate(0, 0, -50000)));
      CHECK(!infFrustum.mayShow(unit, MatrixTranslate(0, 0, 10)));

      Numbers n{54321};
      int shown = 0, culled = 0, wrong = 0;
      for (int k = 0; k < 4000; k++) {
         const Vec3<float> size(n.range(0.05f, 8), n.range(0.05f, 8), n.range(0.05f, 8));
         const Box<float> box = Box<float>::fromCenter({n.range(-2, 2), n.range(-2, 2), n.range(-2, 2)}, Size3<float>(size));
         Matrix t = MatrixScale(n.range(0.3f, 3), n.range(0.3f, 3), n.range(0.3f, 3));
         t = MatrixMultiply(t, MatrixRotate({n.range(-1, 1), n.range(-1, 1), n.range(0.1f, 1)}, n.range(0, 6.3f)));
         t = MatrixMultiply(t, MatrixTranslate(n.range(-60, 60), n.range(-40, 40), n.range(-80, 30)));
         bool anyInside = false;
         for (int i = 0; i <= 4 && !anyInside; i++) for (int j = 0; j <= 4 && !anyInside; j++) for (int l = 0; l <= 4 && !anyInside; l++) {
            const Vector3 local{box.x + box.width * i / 4, box.y + box.height * j / 4, box.z + box.depth * l / 4};
            anyInside = projectsInside(revClip, Vector3Transform(local, t), true);
         }
         const bool may = revFrustum.mayShow(box, t);
         if (anyInside && !may) wrong++;
         if (may) shown++; else culled++;
      }
      CHECK(wrong == 0);
      CHECK(culled > 1000 && shown > 500);
   }

   // a skinned model posed every which way: every vertex, skinned, in its pose's box
   const std::filesystem::path data = argc > 1 ? argv[1] : "test/unit/data";
   auto imported = importGltf(data / "skinned.gltf");
   CHECK(imported.has_value());
   if (imported) {
      const SkinnedModelData& model = *imported;
      const Skeleton& skeleton = *model.skeleton;
      const auto boxes = SkinnedModel3D::boneBounds(model);
      CHECK(boxes.size() == skeleton.size());
      Numbers n{777};
      int vertices = 0, outside = 0;
      float roomiest = 0; //how much bigger than the vertices' own box the pose's is, at most (along an axis)
      for (int k = 0; k < 300; k++) {
         Pose pose = Pose::rest(skeleton);
         if (k > 0) {
            for (Trs& t : pose.local) {
               const V3 axis(n.range(-1, 1), n.range(-1, 1), n.range(-1, 1));
               t.rotation = Quat::axisAngle(axis.normalize().value_or(V3(0, 1, 0)), n.range(-3.1f, 3.1f)) * t.rotation;
            }
            pose.local[0].translation = pose.local[0].translation + V3(n.range(-5, 5), n.range(-5, 5), n.range(-5, 5));
         }
         if (k == 1) pose.local[0].rotation = Quat::axisAngle({1, 0, 0}, 1.5708f); //(lying flat)
         std::vector<Mat4> posed;
         modelFromLocal(skeleton, pose, posed);
         const auto bounds = SkinnedModel3D::boundsInPose(boxes, posed);
         CHECK(bounds.has_value());
         if (!bounds) break;
         const Box<float> grown = Box<float>(bounds->x - 1e-4f, bounds->y - 1e-4f, bounds->z - 1e-4f, bounds->width + 2e-4f, bounds->height + 2e-4f, bounds->depth + 2e-4f);
         V3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
         for (const SkinnedMeshData& part : model.meshes) {
            for (size_t v = 0; v < part.vertexCount(); v++) {
               V3 at;
               for (int j = 0; j < 4; j++) {
                  const float w = part.weights[v][j];
                  if (w <= 0) continue;
                  const size_t bone = part.joints[v][j];
                  at = at + (posed[bone] * skeleton.bone(bone).inverseBind).point(part.positions[v]) * w;
               }
               vertices++;
               if (!grown.contains(at)) outside++;
               low = low.min(at);
               high = high.max(at);
            }
         }
         const V3 tight = high - low;
         roomiest = std::max({roomiest, bounds->width / std::max(tight.x, 1e-3f), bounds->height / std::max(tight.y, 1e-3f), bounds->depth / std::max(tight.z, 1e-3f)});
      }
      std::printf("posed: %d vertices skinned, %d outside their pose's box; the box at most %.2f times the vertices' own\n", vertices, outside, roomiest);
      CHECK(vertices > 0 && outside == 0);
   }
   return UnitTest::result();
}
