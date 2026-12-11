#include "Splitter.h"
#include <algorithm>

using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
float Splitter::fitSplit(float length, float barWidth, float asked, float leastKept, float leastOther) {
   const float room = std::max(0.f, length - barWidth);
   float split = std::min(asked, room - leastOther); //(the other at least its least)
   split = std::max(split, leastKept);               //(but the kept at least its own, first)
   return std::clamp(split, 0.f, room);
}

float Splitter::length() const {
   return _direction == LayoutDir::VERTICAL ? getHeight() : getWidth();
}

float Splitter::along(const Pos<float>& p) const {
   return _direction == LayoutDir::VERTICAL ? p.y : p.x;
}

Rect<float> Splitter::getBarRect() const {
   // (where the panes were last put)
   auto panes = getChildrenAs<Widget>();
   float at = 0;
   if (!panes.empty()) {
      const Rect<float> first = panes[0]->getRect();
      at = _direction == LayoutDir::VERTICAL ? first.y + first.height : first.x + first.width;
   }
   if (_direction == LayoutDir::VERTICAL) return {0, at, getWidth(), _barWidth};
   return {at, 0, _barWidth, getHeight()};
}

/////////////////////////////////////////////////////////////////////////////////////////
void Splitter::arrangeChildren() {
   auto panes = getChildrenAs<Widget>();
   if (panes.empty()) return;
   const bool vertical = _direction == LayoutDir::VERTICAL;
   const float total = length();
   auto least = [vertical](Widget* w){return vertical ? w->getMinSize().y : w->getMinSize().x;};
   Widget* kept = panes.size() > 1 && _keep == Keep::SECOND ? panes[1] : panes[0];
   Widget* other = panes.size() > 1 ? (kept == panes[0] ? panes[1] : panes[0]) : nullptr;
   const float split = other ? fitSplit(total, _barWidth, _split, least(kept), least(other)) : total;
   const float first = _keep == Keep::FIRST || !other ? split : total - _barWidth - split;
   auto place = [&](Widget* w, float from, float size) {
      Rect<float> r = vertical ? Rect<float>(0, from, getWidth(), size) : Rect<float>(from, 0, size, getHeight());
      w->setVisible(true);
      layoutApplyRect(w, r);
   };
   place(panes[0], 0, first);
   if (panes.size() > 1) place(panes[1], first + _barWidth, std::max(0.f, total - first - _barWidth));
   for (size_t i = 2; i < panes.size(); i++) panes[i]->setVisible(false);
}

void Splitter::_on_child_added_to_tree(TypeNode* node) {
   Layout::_on_child_added_to_tree(node);
   arrangeChildren();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Splitter::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   const Rect<float> bar = getBarRect();
   drawRectangle(bar, _dragging ? palette.accent : _overBar ? palette.borderStrong : palette.window);
   // a grip in its middle
   const bool vertical = _direction == LayoutDir::VERTICAL;
   const Pos<float> mid = bar.center();
   for (int i = -1; i <= 1; i++) {
      const Pos<float> dot = vertical ? Pos<float>(mid.x + (float)i * 5, mid.y) : Pos<float>(mid.x, mid.y + (float)i * 5);
      drawRectangle({dot.x - 1, dot.y - 1, 2, 2}, _dragging ? palette.onAccent : palette.borderStrong);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled Splitter::_unhandled_input(const InputEvent& e) {
   const auto mouse = e.isMouse();
   if (!mouse) return nullptr;
   const Pos<float> p = mouse.value()->getLocalPos();
   const auto cursor = _direction == LayoutDir::VERTICAL ? InputInterface::MouseCursor::RESIZE_NS : InputInterface::MouseCursor::RESIZE_EW;
   if (e.isEvent<InputEventMouseMotion>()) {
      if (_dragging) {
         // the bar where the mouse is (as it was taken hold of), the kept pane as big as that makes it
         const float barAt = along(p) - _grab;
         _split = _keep == Keep::FIRST ? barAt : length() - _barWidth - barAt;
         arrangeChildren();
         _split = _keep == Keep::FIRST ? along(Pos<float>(getBarRect().x, getBarRect().y)) : length() - _barWidth - along(Pos<float>(getBarRect().x, getBarRect().y)); //(as it fitted)
         publish(EventSplitMoved(this, _split));
         return this;
      }
      const bool over = mouse.value()->isInside() && getBarRect().contains(p);
      if (over != _overBar) {
         _overBar = over;
         InputInterface::setCursor(over ? cursor : InputInterface::MouseCursor::DEFAULT);
      }
      return over ? Handled(this) : nullptr;
   }
   if (auto button = e.isEvent<InputEventMouseButton>()) {
      const auto& b = *button.value();
      if (b.button != InputInterface::MouseButton::LEFT) return nullptr;
      if (b.isDown && mouse.value()->isInside() && getBarRect().contains(p)) {
         _dragging = true;
         _grab = along(p) - along(Pos<float>(getBarRect().x, getBarRect().y));
         setFocused(true); //(the drag's, wherever the mouse goes)
         return this;
      }
      if (!b.isDown && _dragging) {
         _dragging = false;
         setFocused(false);
         if (!getBarRect().contains(p)) {
            _overBar = false;
            InputInterface::setCursor(InputInterface::MouseCursor::DEFAULT);
         }
         return this;
      }
   }
   return nullptr;
}

void Splitter::_on_mouse_exit() {
   if (_overBar && !_dragging) {
      _overBar = false;
      InputInterface::setCursor(InputInterface::MouseCursor::DEFAULT);
   }
}
