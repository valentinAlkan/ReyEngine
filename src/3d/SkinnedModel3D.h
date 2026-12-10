#pragma once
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
      };
      /// The most bones a skinned model can have (the skinning shader's limit).
      static constexpr size_t MAX_BONES = 128;
      /// Uploads to the GPU: main thread only, once a window exists. An error if it can't be drawn: too many bones, or a
      /// part of more vertices than 16 bit indices reach.
      static std::expected<std::shared_ptr<SkinnedModel3D>, std::string> upload(const Animation3D::SkinnedModelData& data);
      /// imports a glTF file (see Animation3D::importGltf) and uploads it
      static std::expected<std::shared_ptr<SkinnedModel3D>, std::string> load(const std::filesystem::path& path, const Animation3D::GltfImportOptions& options = {});
      [[nodiscard]] const std::shared_ptr<const Animation3D::Skeleton>& getSkeleton() const {return _skeleton;}
      [[nodiscard]] const std::vector<std::shared_ptr<const Animation3D::AnimationClip>>& getClips() const {return _clips;}
      [[nodiscard]] std::shared_ptr<const Animation3D::AnimationClip> getClip(const std::string& name) const;
      [[nodiscard]] const std::vector<Part>& getParts() const {return _parts;}
      [[nodiscard]] std::optional<size_t> findPart(const std::string& name) const;
      /// around every part, at rest
      [[nodiscard]] Box<float> getBoundingBox() const {return _bounds;}
   private:
      SkinnedModel3D() = default;
      std::shared_ptr<const Animation3D::Skeleton> _skeleton;
      std::vector<std::shared_ptr<const Animation3D::AnimationClip>> _clips;
      std::vector<Part> _parts;
      Box<float> _bounds;
   };

   /// Draws a skinned model in a pose. It doesn't animate: whatever does (an Animator, a ragdoll) gives it the pose to
   /// draw, each bone's transform in the model's space, so what's drawn is what the simulation has. Parts can be hidden
   /// (a limb shot off) or coloured, each instance its own.
   class SkinnedModelInstance3D : public Node3D {
   public:
      REYENGINE_OBJECT(SkinnedModelInstance3D)
      explicit SkinnedModelInstance3D(std::shared_ptr<SkinnedModel3D> model);
      [[nodiscard]] const std::shared_ptr<SkinnedModel3D>& getModel() const {return _model;}
      /// the pose to draw: each bone's transform in the model's space (Animator::model, or modelFromLocal)
      void setPose(const std::vector<Animation3D::Mat4>& model);
      void setRestPose();
      /// each bone's transform in the model's space, as last set
      [[nodiscard]] const std::vector<Animation3D::Mat4>& getPose() const {return _pose;}
      void setPartVisible(size_t part, bool visible){_partVisible.at(part) = visible;}
      [[nodiscard]] bool isPartVisible(size_t part) const {return _partVisible.at(part);}
      /// this instance's colour for a part (the model's own material is left alone)
      void setPartColor(size_t part, const ColorRGBA& color);
      /// back to the model's material
      void resetPartColor(size_t part){_partMaterial.at(part).reset();}
      /// lines from each bone to its parent, over everything: to see what the animation's doing
      void setShowSkeleton(bool show){_showSkeleton = show;}
      [[nodiscard]] bool getShowSkeleton() const {return _showSkeleton;}
      /// at rest (a pose can reach past it)
      [[nodiscard]] std::optional<Box<R_FLOAT>> getLocalBounds() const override {return _model->getBoundingBox();}
   protected:
      void render3D(RenderContext3D&) const override;
   private:
      std::shared_ptr<SkinnedModel3D> _model;
      std::vector<Animation3D::Mat4> _pose;
      std::vector<Matrix> _skinning;
      std::vector<bool> _partVisible;
      std::vector<std::shared_ptr<ReyMaterial>> _partMaterial; //this instance's own, where it has one
      bool _showSkeleton = false;
   };
}
