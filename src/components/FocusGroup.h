#pragma once
#include "Widget.h"
#include <algorithm>

namespace ReyEngine {
   /// Non-owning tab order. The container decides which key events request a move.
   class FocusGroup {
   public:
      void addToGroup(const std::shared_ptr<Widget>& widget){
         std::erase_if(_widgets, [](const auto& w){return w.expired();});
         if (widget && std::ranges::none_of(_widgets, [&](const auto& w){return w.lock() == widget;}))
            _widgets.push_back(widget);
      }
      void removeFromGroup(const std::shared_ptr<Widget>& widget){
         std::erase_if(_widgets, [&](const auto& w){return w.expired() || w.lock() == widget;});
      }
      [[nodiscard]] std::optional<Widget*> getCurrentInFocus() const {
         for (const auto& ref : _widgets)
            if (auto w = ref.lock(); w && w->isFocused()) return w.get();
         return {};
      }
      [[nodiscard]] bool groupHasFocus() const {return getCurrentInFocus().has_value();}
      [[nodiscard]] std::optional<Widget*> getNextInFocus() const {return step(1, true);}
      [[nodiscard]] std::optional<Widget*> getPreviousInFocus() const {return step(-1, true);}
      void setNextInFocus(){focus(getNextInFocus());}
      void setPreviousInFocus(){focus(getPreviousInFocus());}
      void focusFirst(){focus(step(1, false));}
      void focusLast(){focus(step(-1, false));}
      void setFocus(Widget* widget){
         for (const auto& ref : _widgets)
            if (auto w = ref.lock(); w && w.get() == widget && eligible(*w)) {w->setFocused(true); return;}
      }
   private:
      static bool eligible(const Widget& widget){return widget.getIsEnabled() && widget.getIsRendering();}
      static void focus(std::optional<Widget*> item){if (item) (*item)->setFocused(true);}
      std::optional<Widget*> step(int direction, bool relative) const {
         const int count = (int)_widgets.size();
         int i = direction > 0 ? -1 : 0;
         if (relative) {
            for (int j = 0; j < count; ++j)
               if (auto w = _widgets[j].lock(); w && w->isFocused()) {i = j; break;}
         }
         for (int j = 0; j < count; ++j) {
            i = (i + count + direction) % count;
            if (auto w = _widgets[i].lock(); w && eligible(*w)) return w.get();
         }
         return {};
      }
      std::vector<std::weak_ptr<Widget>> _widgets;
   };
}
