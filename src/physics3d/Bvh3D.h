#pragma once
#include <cstdint>
#include <functional>
#include <vector>
#include "Geometry3D.h"

namespace ReyEngine::Physics3D {
   /// A bounding volume hierarchy over items with boxes (triangles, colliders): finds the few items a box overlaps, or a
   /// ray passes through, without looking at all of them. Built once, from the items' boxes; rebuild it if they move.
   ///
   /// Built the same way from the same boxes every time (ties broken by item index), so queries visit items in the
   /// same order: a replay runs the same.
   class Bvh3D {
   public:
      static constexpr int LEAF_SIZE = 4; //items in a leaf, at most
      Bvh3D() = default;
      explicit Bvh3D(const std::vector<Aabb>& itemBounds){build(itemBounds);}
      void build(const std::vector<Aabb>& itemBounds);
      void clear(){_nodes.clear(); _items.clear(); _itemBounds.clear();}
      [[nodiscard]] bool empty() const {return _nodes.empty();}
      [[nodiscard]] Aabb bounds() const {return _nodes.empty() ? Aabb() : _nodes[0].bounds;}
      [[nodiscard]] size_t nodeCount() const {return _nodes.size();}

      /// each item whose box overlaps this one
      void query(const Aabb& box, const std::function<void(uint32_t item)>& each) const;
      /// whether is(item) for any item whose box overlaps this one: it looks no further once one is
      [[nodiscard]] bool any(const Aabb& box, const std::function<bool(uint32_t item)>& is) const;
      /// Each item whose box a ray (origin + direction * t, for t from 0 to maxT) passes through, nearer boxes first. The
      /// visitor returns the t at which it hit the item, if it did, which then cuts the ray short: so it finds the nearest
      /// hit without testing much past it. Returns the nearest t any item returned.
      [[nodiscard]] std::optional<float> raycast(const V3& origin, const V3& direction, float maxT,
                                                 const std::function<std::optional<float>(uint32_t item, float maxT)>& visit) const;
   private:
      struct Node {
         Aabb bounds;
         uint32_t first = 0; //a leaf: where its items start in _items. Otherwise: its second child (the first follows it)
         uint32_t count = 0; //items in a leaf; 0 for a node with children
      };
      uint32_t buildNode(const std::vector<Aabb>& itemBounds, const std::vector<V3>& centers, uint32_t begin, uint32_t end);
      std::vector<Node> _nodes;
      std::vector<uint32_t> _items;
      std::vector<Aabb> _itemBounds; //each item's box, by item
   };
}
