#include "Skeleton.h"
#include <algorithm>

using namespace ReyEngine::Animation3D;

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<size_t> Skeleton::addBone(const std::string& name, int parent, const Trs& rest, std::optional<Mat4> inverseBind) {
   if (parent != NO_BONE && (parent < 0 || (size_t)parent >= _bones.size())) return {};
   if (find(name)) return {};
   const Mat4 model = parent == NO_BONE ? Mat4::fromTrs(rest) : _restModel[(size_t)parent] * Mat4::fromTrs(rest);
   _bones.push_back({name, parent, rest, inverseBind.value_or(model.inverse())});
   _restModel.push_back(model);
   return _bones.size() - 1;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<size_t> Skeleton::find(const std::string& name) const {
   auto it = std::find_if(_bones.begin(), _bones.end(), [&name](const Bone& b){return b.name == name;});
   if (it == _bones.end()) return {};
   return (size_t)(it - _bones.begin());
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Skeleton::isWithin(size_t bone, size_t ancestor) const {
   for (int b = (int)bone; b != NO_BONE; b = _bones[(size_t)b].parent) {
      if ((size_t)b == ancestor) return true;
   }
   return false;
}
