// glTF import: the skeleton (joints out of order, nodes above them, a matrix), the meshes (joints remapped to bones,
// weights made to sum to one), animations (linear, stepped, cubic spline, and a node that isn't a bone), scaling,
// .gltf and .glb alike, from memory, base colour textures' images, and errors. The fixtures are made by data/make_fixtures.py.
#include <fstream>
#include <iterator>
#include <numbers>
#include "GltfImport.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "the importer must not include raylib"
#endif

using namespace ReyEngine::Animation3D;
using UnitTest::near;

namespace {
   bool nearV(const V3& a, const V3& b, float eps = 1e-4f){return (a - b).magnitude() <= eps;}
   bool isIdentity(const Mat4& m){
      for (int i = 0; i < 16; i++) if (std::fabs(m.m[i] - Mat4::identity().m[i]) > 1e-5f) return false;
      return true;
   }
   /// where a vertex goes, skinned by a pose's model transforms
   V3 skin(const Skeleton& s, const std::vector<Mat4>& model, const SkinnedMeshData& mesh, size_t v){
      std::vector<Mat4> skinning;
      skinningFromModel(s, model, skinning);
      V3 out;
      for (int k = 0; k < 4; k++) out = out + skinning[mesh.joints[v][k]].point(mesh.positions[v]) * mesh.weights[v][k];
      return out;
   }
}

int main(int argc, char** argv){
   const std::filesystem::path data = argc > 1 ? argv[1] : "test/unit/data";
   for (const char* file : {"skinned.gltf", "skinned.glb"}) {
      auto imported = importGltf(data / file);
      CHECK(imported.has_value());
      if (!imported) {std::printf("%s\n", imported.error().c_str()); continue;}
      const SkinnedModelData& m = *imported;
      const Skeleton& s = *m.skeleton;
      // the skeleton: the armature above the joints, parents first, whatever order the skin lists them in
      CHECK(s.size() == 4 && s.bone(0).name == "Armature" && s.bone(1).name == "hip" && s.bone(2).name == "arm" && s.bone(3).name == "hand");
      CHECK(s.bone(1).parent == 0 && s.bone(2).parent == 1 && s.bone(3).parent == 2);
      CHECK(nearV(s.bone(2).rest.translation, {0, 0.5f, 0}));                     //from its matrix
      CHECK(nearV(s.restModel()[3].translation(), {1, 2, 0}));
      std::vector<Mat4> model;
      modelFromLocal(s, Pose::rest(s), model);
      std::vector<Mat4> skinning;
      skinningFromModel(s, model, skinning);
      bool identity = true;
      for (auto& k : skinning) identity &= isIdentity(k);
      CHECK(identity);                                                            //the inverse binds fit the rest pose
      // the mesh: its material, joints as bones, weights summing to one
      CHECK(m.meshes.size() == 1);
      const SkinnedMeshData& mesh = m.meshes[0];
      CHECK(mesh.name == "body" && mesh.material == "red" && near(mesh.baseColor[0], 1) && near(mesh.baseColor[1], 0));
      CHECK(mesh.vertexCount() == 4 && mesh.normals.size() == 4 && mesh.texcoords.size() == 4 && near(mesh.texcoords[1][1], 0.5f));
      CHECK(mesh.indices == std::vector<uint32_t>({0, 1, 2, 0, 2, 3}));
      CHECK(mesh.joints[0][0] == 1 && near(mesh.weights[0][0], 1));                //hip
      CHECK(mesh.joints[1][0] == 2 && mesh.joints[1][1] == 1 && near(mesh.weights[1][0], 0.5f) && near(mesh.weights[1][1], 0.5f));
      CHECK(mesh.joints[2][0] == 3 && near(mesh.weights[2][0], 1));                //hand, from a weight of 200/255
      CHECK(mesh.joints[3][0] == 3 && mesh.joints[3][1] == 2 && near(mesh.weights[3][0], 0.2f) && near(mesh.weights[3][1], 0.8f));
      // the animations: three in the file, one of them on a node that isn't a bone (so it has no tracks)
      CHECK(m.clips.size() == 3 && m.clip("wave") && m.clip("bounce") && m.clip("slide") && !m.clip("none"));
      CHECK(m.clip("slide")->tracks.empty());
      const auto wave = m.clip("wave");
      CHECK(near(wave->duration, 1) && wave->tracks.size() == 2);
      Pose pose = Pose::rest(s);
      wave->sample(1, pose);
      modelFromLocal(s, pose, model);
      CHECK(nearV(model[3].translation(), {1 - 0.9f, 1.5f, 0}));                   //the arm turned a quarter left; the hand out 0.9
      CHECK(nearV(skin(s, model, mesh, 2), {1 - 0.9f, 1.5f, 0}));                  //and the vertex on it
      wave->sample(0.75f, pose);
      CHECK(nearV(pose.local[3].translation, {0, 0.7f, 0}));                       //stepped: held until the next key
      const auto bounce = m.clip("bounce");
      CHECK(near(bounce->duration, 2));
      bounce->sample(1, pose);
      CHECK(nearV(pose.local[1].translation, {0, 1.5f, 0}));                       //the spline's values, not its tangents
   }
   {  // the same, scaled: bones, motion and vertices, and the binds still fit
      auto imported = importGltf(data / "skinned.glb", {.scale = 2});
      CHECK(imported.has_value());
      if (imported) {
         const Skeleton& s = *imported->skeleton;
         CHECK(nearV(s.restModel()[3].translation(), {2, 4, 0}) && nearV(imported->meshes[0].positions[2], {2, 4, 0}));
         std::vector<Mat4> model, skinning;
         modelFromLocal(s, Pose::rest(s), model);
         skinningFromModel(s, model, skinning);
         bool identity = true;
         for (auto& k : skinning) identity &= isIdentity(k);
         CHECK(identity);
         Pose pose = Pose::rest(s);
         imported->clip("wave")->sample(0.75f, pose);
         CHECK(nearV(pose.local[3].translation, {0, 1.4f, 0}));
      }
   }
   {  // from memory, the same as from the file
      std::ifstream in(data / "skinned.gltf", std::ios::binary);
      std::vector<char> chars((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      auto imported = importGltf(std::as_bytes(std::span(chars)));
      auto fromFile = importGltf(data / "skinned.gltf");
      CHECK(imported && fromFile);
      if (imported && fromFile) {
         bool same = imported->skeleton->size() == fromFile->skeleton->size();
         for (size_t i = 0; same && i < imported->skeleton->size(); i++) same &= imported->skeleton->bone(i).inverseBind.m == fromFile->skeleton->bone(i).inverseBind.m;
         CHECK(same && imported->meshes[0].positions == fromFile->meshes[0].positions);
      }
   }
   {  // base colour textures' images, each once however many materials use it: from a data: URI and from a buffer
      const std::string textured = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":47,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAU0VDT05ESU1BR0U="}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":11}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],"images":[{"uri":"data:image/png;base64,RklSU1Q="},{"bufferView":1,"mimeType":"image/jpeg"}],"textures":[{"source":0},{"source":1}],"materials":[{"name":"a","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}},{"name":"b","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}},{"name":"c","pbrMetallicRoughness":{"baseColorTexture":{"index":1}}},{"name":"d","pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]}}],"meshes":[{"name":"m","primitives":[{"attributes":{"POSITION":0},"material":0},{"attributes":{"POSITION":0},"material":1},{"attributes":{"POSITION":0},"material":2},{"attributes":{"POSITION":0},"material":3}]}],"nodes":[{"name":"root"},{"name":"body","mesh":0,"skin":0}],"skins":[{"joints":[0]}],"scenes":[{"nodes":[0,1]}]})";
      auto imported = importGltf(std::as_bytes(std::span(textured)));
      CHECK(imported.has_value());
      if (imported) {
         const auto& m = *imported;
         CHECK(m.images.size() == 2 && m.meshes.size() == 4);
         if (m.images.size() == 2 && m.meshes.size() == 4) {
            const auto text = [](const SkinnedImage& i){return std::string((const char*)i.bytes.data(), i.bytes.size());};
            CHECK(text(m.images[0]) == "FIRST" && m.images[0].mimeType == "image/png");
            CHECK(text(m.images[1]) == "SECONDIMAGE" && m.images[1].mimeType == "image/jpeg");
            CHECK(m.meshes[0].image == 0 && m.meshes[1].image == 0 && m.meshes[2].image == 1 && m.meshes[3].image == -1);
            CHECK(near(m.meshes[3].baseColor[0], 1) && near(m.meshes[3].baseColor[1], 0));
         }
      }
      // the fixtures have none
      auto plain = importGltf(data / "skinned.glb");
      CHECK(plain && plain->images.empty() && plain->meshes[0].image == -1);
   }
   {  // errors say what's wrong
      auto missing = importGltf(data / "nothing.glb");
      CHECK(!missing && missing.error().find("not found") != std::string::npos);
      const std::string noSkin = R"({"asset":{"version":"2.0"},"nodes":[{"name":"a"}]})";
      auto unskinned = importGltf(std::as_bytes(std::span(noSkin)));
      CHECK(!unskinned && unskinned.error() == "no skin");
      auto named = importGltf(data / "skinned.gltf", {.skin = "other"});
      CHECK(!named && named.error().find("no skin named other") != std::string::npos);
      const std::string junk = "not a model";
      CHECK(!importGltf(std::as_bytes(std::span(junk))));
   }
   return UnitTest::result();
}
