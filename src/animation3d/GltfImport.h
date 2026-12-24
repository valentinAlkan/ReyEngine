#pragma once
// Skinned models from glTF (.gltf or .glb): the skeleton of a skin, the animations that move it, and the meshes bound to
// it, as plain data, without raylib. The simulation takes the skeleton and clips (hit zones on bones); the view takes
// those and the meshes, to draw.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <expected>
#include "AnimationClip.h"

namespace ReyEngine::Animation3D {
   /// one part of a skinned mesh, in the skeleton's model space at rest (each vertex moves by its bones' skinning matrices)
   struct SkinnedMeshData {
      std::string name;                             //the mesh's, and the primitive's index if it has more than one: "body.1"
      std::string material;
      std::array<float, 4> baseColor{1, 1, 1, 1};   //the material's, as linear RGBA
      int image = -1;                               //its base colour texture's image (SkinnedModelData::images), or none
      std::vector<V3> positions;
      std::vector<V3> normals;                      //empty if the file has none
      std::vector<std::array<float, 2>> texcoords;  //empty if the file has none
      std::vector<std::array<uint16_t, 4>> joints;  //bones of the skeleton (not the skin's joint indices)
      std::vector<std::array<float, 4>> weights;    //summing to 1
      std::vector<uint32_t> indices;                //triangles
      [[nodiscard]] size_t vertexCount() const {return positions.size();}
   };

   /// an image a model's materials use, as the file holds it (encoded: a PNG, a JPEG...), for whatever draws it to decode
   struct SkinnedImage {
      std::string mimeType;          //as the file says, if it does ("image/png")
      std::vector<std::byte> bytes;
   };

   struct SkinnedModelData {
      std::shared_ptr<Skeleton> skeleton;
      std::vector<std::shared_ptr<AnimationClip>> clips;
      std::vector<SkinnedMeshData> meshes;
      std::vector<SkinnedImage> images; //the meshes' base colour textures' (SkinnedMeshData::image)
      [[nodiscard]] std::shared_ptr<const AnimationClip> clip(const std::string& name) const;
   };

   struct GltfImportOptions {
      /// the skin to take, by name; empty takes the first
      std::string skin;
      /// scale everything (positions, bones and their motion) by this: a model made in centimetres, say, by 0.01
      float scale = 1;
   };

   /// The skin's skeleton: its joints, and the nodes above them (an armature's transform, say), parents before
   /// children, so the model's space is the scene's. Its animations, on those bones (cubic splines are taken as linear
   /// through their keys). The meshes bound to the skin, triangles only. An error says what's wrong with the file.
   std::expected<SkinnedModelData, std::string> importGltf(const std::filesystem::path& path, const GltfImportOptions& options = {});
   /// from a file in memory (a .glb, or a .gltf with its buffers in data: URIs)
   std::expected<SkinnedModelData, std::string> importGltf(std::span<const std::byte> file, const GltfImportOptions& options = {});
}
