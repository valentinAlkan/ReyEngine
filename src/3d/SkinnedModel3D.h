#pragma once
#include <array>
#include <expected>
#include "GltfImport.h"
#include "Node3D.h"

namespace ReyEngine {
   /// A skinned model on the GPU: each part's mesh and material, and the skeleton and clips it was made with (shared with
   /// whatever animates it: the simulation, say, which needs no GPU). Shared by every instance of it.
   class SkinnedModel3D {
   public:
      struct Part {
         std::string name;
         std::shared_ptr<ReyMesh> mesh;
         std::shared_ptr<ReyMaterial> material;
         /// its colour over its surface, as drawn: its material's, times its texture's texels averaged by the area they
         /// cover (each triangle's at its middle); and its surface's area, at rest (to average parts by)
         ColorRGBA meanColor;
         float area = 0;
      };
      /// The most bones a skinned model can have (the skinning shader's limit).
      static constexpr size_t MAX_BONES = 128;
      /// How a model's texture is sampled: smooth (trilinear, anisotropic), or nearest (each texel a sharp square close
      /// up, for pixel art; mipmapped further off, so it doesn't shimmer).
      enum class TextureFilter {SMOOTH, NEAREST};
      /// The texture's rows of white under the images (where the parts without a texture of their own sample it).
      static constexpr int ATLAS_WHITE_ROWS = 32;
      /// Uploads to the GPU: main thread only, once a window exists. An error if it can't be drawn: too many bones, a
      /// part of more vertices than 16 bit indices reach, or an image that can't be read. The parts' textures are put in
      /// one (the model's texture: its images one under another, white under them), the parts' texture coordinates
      /// moved to where theirs went (and those of parts without one to the white), so the model still draws in one go.
      /// A part's texture coordinates are taken within its image (clamped: a texture isn't repeated).
      static std::expected<std::shared_ptr<SkinnedModel3D>, std::string> upload(const Animation3D::SkinnedModelData& data, TextureFilter filter = TextureFilter::SMOOTH);
      /// imports a glTF file (see Animation3D::importGltf) and uploads it
      static std::expected<std::shared_ptr<SkinnedModel3D>, std::string> load(const std::filesystem::path& path, const Animation3D::GltfImportOptions& options = {}, TextureFilter filter = TextureFilter::SMOOTH);
      /// Where a texture coordinate in a model's image lands in the model's texture (as upload moves them): the images
      /// one under another, each as many texels as it has, then the white. images: each image's size, in texels.
      [[nodiscard]] static std::array<float, 2> atlasCoordinate(const std::vector<std::array<int, 2>>& images, int image, std::array<float, 2> uv);
      [[nodiscard]] const std::shared_ptr<const Animation3D::Skeleton>& getSkeleton() const {return _skeleton;}
      [[nodiscard]] const std::vector<std::shared_ptr<const Animation3D::AnimationClip>>& getClips() const {return _clips;}
      [[nodiscard]] std::shared_ptr<const Animation3D::AnimationClip> getClip(const std::string& name) const;
      [[nodiscard]] const std::vector<Part>& getParts() const {return _parts;}
      /// its texture (every textured part's material has it), or none
      [[nodiscard]] const std::shared_ptr<ReyTexture>& getTexture() const {return _texture;}
      /// where a texture coordinate in one of its images (SkinnedMeshData::image; none: the white) is in its texture
      [[nodiscard]] std::array<float, 2> textureCoordinate(int image, std::array<float, 2> uv) const {return atlasCoordinate(_atlasImages, image, uv);}
      /// Every part in one mesh, in order, each vertex's part its colour's red channel, to be drawn in one go
      /// (RenderContext3D::drawSkinnedParts); null if there are too many parts or vertices for that, or parts without normals.
      [[nodiscard]] const std::shared_ptr<ReyMesh>& getMergedMesh() const {return _merged;}
      [[nodiscard]] std::optional<size_t> findPart(const std::string& name) const;
      /// around every part, at rest
      [[nodiscard]] Box<float> getBoundingBox() const {return _bounds;}
      /// For each bone, around the vertices it moves (any weight), in the bone's own space as the mesh was bound to it;
      /// none for a bone that moves none. A skinned vertex is its bones' moves of it, weighted (summing to 1), so it
      /// lies within these boxes as its bones are posed: their union is around the model in any pose (boundsInPose).
      [[nodiscard]] const std::vector<std::optional<Box<float>>>& getBoneBounds() const {return _boneBounds;}
      /// around every part, posed: each bone's transform in the model's space (as SkinnedModelInstance3D::setPose)
      [[nodiscard]] Box<float> boundsInPose(const std::vector<Animation3D::Mat4>& model) const {
         return boundsInPose(_boneBounds, model).value_or(_bounds);
      }
      /// (what those are made with, without a GPU: the bones' boxes from a model's data, and their union posed)
      [[nodiscard]] static std::vector<std::optional<Box<float>>> boneBounds(const Animation3D::SkinnedModelData& data);
      [[nodiscard]] static std::optional<Box<float>> boundsInPose(const std::vector<std::optional<Box<float>>>& boneBounds, const std::vector<Animation3D::Mat4>& model);
   private:
      SkinnedModel3D() = default;
      std::shared_ptr<const Animation3D::Skeleton> _skeleton;
      std::vector<std::shared_ptr<const Animation3D::AnimationClip>> _clips;
      std::vector<Part> _parts;
      std::shared_ptr<ReyMesh> _merged;
      std::vector<std::array<int, 2>> _mergedRuns; //each part's run of the merged mesh's indices: first, how many
      std::shared_ptr<ReyTexture> _texture;
      std::vector<std::array<int, 2>> _atlasImages; //(each image's size, as they're put in the texture)
      std::shared_ptr<ReyMaterial> _mergedMaterial; //(white, with the texture: what the merged mesh is drawn with)
      Box<float> _bounds;
      friend class SkinnedModelInstance3D;
      std::vector<std::optional<Box<float>>> _boneBounds;
   };

   /// Draws a skinned model in a pose. It doesn't animate: whatever does (an Animator, a ragdoll) gives it the pose to
   /// draw, each bone's transform in the model's space, so what's drawn is what the simulation has. Parts can be hidden
   /// (a limb shot off) or coloured, each instance its own.
   class SkinnedModelInstance3D : public Node3D {
   public:
      REYENGINE_OBJECT(SkinnedModelInstance3D)
      explicit SkinnedModelInstance3D(std::shared_ptr<SkinnedModel3D> model);
      ~SkinnedModelInstance3D();
      SkinnedModelInstance3D(const SkinnedModelInstance3D&) = delete;
      SkinnedModelInstance3D& operator=(const SkinnedModelInstance3D&) = delete;
      [[nodiscard]] const std::shared_ptr<SkinnedModel3D>& getModel() const {return _model;}
      /// the pose to draw: each bone's transform in the model's space (Animator::model, or modelFromLocal)
      void setPose(const std::vector<Animation3D::Mat4>& model);
      void setRestPose();
      /// each bone's transform in the model's space, as last set
      [[nodiscard]] const std::vector<Animation3D::Mat4>& getPose() const {return _pose;}
      void setPartVisible(size_t part, bool visible){_partVisible.at(part) = visible;}
      [[nodiscard]] bool isPartVisible(size_t part) const {return _partVisible.at(part);}
      /// this instance's colour for a part, on the part's texture if it has one (the model's own material is left alone)
      void setPartColor(size_t part, const ColorRGBA& color);
      /// back to the model's material
      void resetPartColor(size_t part){_partMaterial.at(part).reset();}
      /// Bent by a lattice (as a crash leaves a car: RenderContext3D::SkinLattice), in the model's space as bound: grid
      /// points step apart from origin, nx by ny by nz of them, each moved by its move (x fastest, then y, then z).
      /// Uploaded as it's next drawn.
      void setLattice(const Vec3<float>& origin, const Vec3<float>& step, int nx, int ny, int nz, const std::vector<Vec3<float>>& moves);
      void clearLattice();
      [[nodiscard]] bool hasLattice() const {return !_latticeMoves.empty();}
      /// Whether models are drawn in one go where they can be (see SkinnedModel3D::getMergedMesh), or part by part: for
      /// checking the two look the same, and timing them. On by default, for all instances.
      static void setMerging(bool merging){_merging = merging;}
      [[nodiscard]] static bool getMerging(){return _merging;}
      /// lines from each bone to its parent, over everything: to see what the animation's doing
      void setShowSkeleton(bool show){_showSkeleton = show;}
      [[nodiscard]] bool getShowSkeleton() const {return _showSkeleton;}
      /// around the model as posed (as last set): what's drawn, for the camera's culling, and what the mouse hits
      [[nodiscard]] std::optional<Box<R_FLOAT>> getLocalBounds() const override {return _bounds;}
   protected:
      void render3D(RenderContext3D&) const override;
   private:
      std::shared_ptr<SkinnedModel3D> _model;
      std::vector<Animation3D::Mat4> _pose;
      std::vector<Matrix> _skinning;
      Box<float> _bounds; //posed
      std::vector<bool> _partVisible;
      std::vector<std::shared_ptr<ReyMaterial>> _partMaterial; //this instance's own, where it has one
      mutable std::vector<Vector4> _partColors; //(drawing the merged mesh: each part's colour, or hidden)
      mutable std::vector<std::array<int, 2>> _runs; //(and the runs of its indices shown)
      bool _showSkeleton = false;
      mutable RenderContext3D::SkinLattice _lattice; //(its texture, once uploaded)
      std::vector<float> _latticeMoves; //(each grid point's move: x, y, z)
      mutable bool _latticeChanged = false;
      mutable int _latticeSize[2] = {0, 0}; //(its texture's, as uploaded)
      static inline bool _merging = true;
   };
}
