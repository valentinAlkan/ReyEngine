#pragma once
#include <optional>
#include <string>
#include <vector>
#include "AnimMath3D.h"

namespace ReyEngine::Animation3D {
   constexpr int NO_BONE = -1;

   struct Bone {
      std::string name;
      int parent = NO_BONE;  //an earlier bone, or NO_BONE for a root
      Trs rest;              //its transform from its parent, at rest
      Mat4 inverseBind;      //from the model's space into the bone's, as the mesh was bound to it
   };

   /// A hierarchy of bones. Parents come before their children, so a pose can be worked out in one pass, root first.
   /// Shared between everything posed by it (a skeleton per kind of character, not per character).
   class Skeleton {
   public:
      /// a bone under parent (an earlier bone, or NO_BONE). With no inverse bind, the one its rest pose gives.
      /// Its index, or none if the parent isn't an earlier bone or the name's taken.
      std::optional<size_t> addBone(const std::string& name, int parent, const Trs& rest, std::optional<Mat4> inverseBind = {});
      [[nodiscard]] size_t size() const {return _bones.size();}
      [[nodiscard]] const Bone& bone(size_t i) const {return _bones[i];}
      [[nodiscard]] const std::vector<Bone>& bones() const {return _bones;}
      [[nodiscard]] std::optional<size_t> find(const std::string& name) const;
      /// whether ancestor is bone, or above it
      [[nodiscard]] bool isWithin(size_t bone, size_t ancestor) const;
      /// each bone's transform in the model's space, at rest
      [[nodiscard]] const std::vector<Mat4>& restModel() const {return _restModel;}
   private:
      std::vector<Bone> _bones;
      std::vector<Mat4> _restModel;
   };
}
