#include "Bvh3D.h"
#include <algorithm>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
void Bvh3D::build(const std::vector<Aabb>& itemBounds) {
   clear();
   if (itemBounds.empty()) return;
   _itemBounds = itemBounds;
   _items.resize(itemBounds.size());
   std::vector<V3> centers(itemBounds.size());
   for (uint32_t i = 0; i < itemBounds.size(); i++) {
      _items[i] = i;
      centers[i] = itemBounds[i].center();
   }
   _nodes.reserve(itemBounds.size() * 2 / LEAF_SIZE + 1);
   buildNode(itemBounds, centers, 0, (uint32_t)itemBounds.size());
}

/////////////////////////////////////////////////////////////////////////////////////////
uint32_t Bvh3D::buildNode(const std::vector<Aabb>& itemBounds, const std::vector<V3>& centers, uint32_t begin, uint32_t end) {
   const auto index = (uint32_t)_nodes.size();
   _nodes.emplace_back();
   Aabb bounds, centerBounds;
   for (uint32_t i = begin; i < end; i++) {
      bounds.add(itemBounds[_items[i]]);
      centerBounds.add(centers[_items[i]]);
   }
   _nodes[index].bounds = bounds;
   if (end - begin <= LEAF_SIZE) {
      _nodes[index].first = begin;
      _nodes[index].count = end - begin;
      return index;
   }
   // split at the median along the widest spread of centers
   const V3 spread = centerBounds.size();
   const int axis = spread.x >= spread.y && spread.x >= spread.z ? 0 : spread.y >= spread.z ? 1 : 2;
   auto key = [&](uint32_t item){return axis == 0 ? centers[item].x : axis == 1 ? centers[item].y : centers[item].z;};
   const uint32_t middle = begin + (end - begin) / 2;
   std::nth_element(_items.begin() + begin, _items.begin() + middle, _items.begin() + end, [&](uint32_t a, uint32_t b){
      const float ka = key(a), kb = key(b);
      return ka < kb || (ka == kb && a < b); //ties by index: built the same every time
   });
   buildNode(itemBounds, centers, begin, middle); //the first child, just after this node
   const uint32_t second = buildNode(itemBounds, centers, middle, end);
   _nodes[index].first = second;
   _nodes[index].count = 0;
   return index;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Bvh3D::query(const Aabb& box, const std::function<void(uint32_t)>& each) const {
   (void)any(box, [&each](uint32_t item){each(item); return false;});
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Bvh3D::any(const Aabb& box, const std::function<bool(uint32_t)>& is) const {
   if (_nodes.empty()) return false;
   uint32_t stack[64];
   int top = 0;
   stack[top++] = 0;
   while (top) {
      const uint32_t n = stack[--top];
      const Node& node = _nodes[n];
      if (!node.bounds.overlaps(box)) continue;
      if (node.count) {
         for (uint32_t i = node.first; i < node.first + node.count; i++) {
            if (_itemBounds[_items[i]].overlaps(box) && is(_items[i])) return true;
         }
      } else {
         stack[top++] = node.first; //second child, after the first
         stack[top++] = n + 1;      //first child
      }
   }
   return false;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<float> Bvh3D::raycast(const V3& origin, const V3& direction, float maxT,
                                    const std::function<std::optional<float>(uint32_t, float)>& visit) const {
   if (_nodes.empty()) return {};
   std::optional<float> nearest;
   struct Entry {uint32_t node; float enter;};
   Entry stack[64];
   int top = 0;
   auto root = _nodes[0].bounds.rayRange(origin, direction, maxT);
   if (!root) return {};
   stack[top++] = {0, root->first};
   while (top) {
      const Entry entry = stack[--top];
      if (entry.enter > maxT) continue; //something nearer's been hit since this was pushed
      const Node& node = _nodes[entry.node];
      if (node.count) {
         for (uint32_t i = node.first; i < node.first + node.count; i++) {
            if (!_itemBounds[_items[i]].rayRange(origin, direction, maxT)) continue;
            if (auto t = visit(_items[i], maxT); t && *t <= maxT) {
               maxT = *t;
               nearest = t;
            }
         }
         continue;
      }
      // both children, the nearer visited first (pushed last)
      const uint32_t first = entry.node + 1, second = node.first;
      auto r1 = _nodes[first].bounds.rayRange(origin, direction, maxT);
      auto r2 = _nodes[second].bounds.rayRange(origin, direction, maxT);
      if (r1 && r2) {
         if (r1->first <= r2->first) {stack[top++] = {second, r2->first}; stack[top++] = {first, r1->first};}
         else {stack[top++] = {first, r1->first}; stack[top++] = {second, r2->first};}
      } else if (r1) {
         stack[top++] = {first, r1->first};
      } else if (r2) {
         stack[top++] = {second, r2->first};
      }
   }
   return nearest;
}
