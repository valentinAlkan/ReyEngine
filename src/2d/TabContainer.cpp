#include "TabContainer.h"

using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   const auto& metrics = theme->metrics;
   auto& font = theme->font;

   //the tab strip, then the content's box under it
   drawRectangle(getSizeRect(), palette.surface);
   if (theme->drawPart(Style::Part::TabPane, {}, _childBoundingRect)) {
      if (!currentTab) return;
      //the current tab last: it stands a little taller and wider than the others, over the pane's edge
      const TabData* current = nullptr;
      auto drawTab = [&](const TabData& tab, bool selected){
         auto rect = tab.tabRect;
         Style::PartState state;
         state.selected = selected;
         state.hot = isHovered() && rect.contains(getLocalMousePos());
         if (selected) rect = {rect.x - 2, rect.y, rect.width + 4, rect.height + 1};
         else rect = {rect.x, rect.y + 2, rect.width, rect.height - 2};
         theme->drawPart(Style::Part::TabItem, state, rect);
         Pos<R_FLOAT> textPos = {tab.tabRect.x + metrics.padX, rect.y + (rect.height - font->size) / 2};
         drawText(tab.widget->getName(), textPos, font, theme->partTextColor(Style::Part::TabItem, state), font->size, font->spacing);
      };
      for (auto& tab : _tabs){
         if (currentTab.value() == tab.widget) current = &tab;
         else drawTab(tab, false);
      }
      if (current) drawTab(*current, true);
      return;
   }
   theme->drawBox(_childBoundingRect, palette.field, palette.border);

   //render the tabs
   if (!currentTab) return;
   for (auto& tab : _tabs){
      auto& rect = tab.tabRect;
      bool current = currentTab.value() == tab.widget;
      Pos<R_FLOAT> textPos = {rect.x + metrics.padX, rect.y + (rect.height - font->size) / 2};
      if (current) {
         //the current tab joins the content: no line under it, an accent bar along its bottom
         Rect<R_FLOAT> joined = {rect.x, rect.y, rect.width, rect.height + metrics.radius};
         theme->drawBox(joined, palette.field, palette.border);
         drawRectangle({rect.x + 1, rect.y + rect.height - 1, rect.width - 2, metrics.radius + 1}, palette.field);
         drawRectangle({rect.x + 1, rect.y + rect.height - 2, rect.width - 2, 2}, palette.accent);
      }
      drawText(tab.widget->getName(), textPos, font, current ? palette.text : palette.textMuted, font->size, font->spacing);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::_on_child_added_to_tree(TypeNode* node) {
   auto isWidget = node->as<Widget>();
   if (!isWidget) return;

   // if we already have a tab widget, immediately hide any subsequent children
   auto& child = isWidget.value();
   publish(EventTabCreated(this, child));
   //keep the tab strip in sync when the child is renamed (e.g. via setName or an inspector)
   subscribe<Widget::EventNameChanged>(child, [this](const Widget::EventNameChanged&){ updateTabExtents(); });
   if (currentTab){
      child->setVisible(false);
   } else {
      setCurrentTab(child);
   }
   arrangeChildren();
}

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::_on_child_removed_from_tree(ReyEngine::TypeNode* node) {
   auto isWidget = node->as<Widget>();
   if (!isWidget) return;

   auto& removedChild = isWidget.value();
   publish(EventTabRemoved(this, removedChild));
   if (currentTab == removedChild){
      //see if we're the only one
      if (getChildren().size() == 1) {
         setCurrentTab(nullptr);
      } else {
         //try to set another child as current tab
         bool isAfter = false;
         Widget *newCurrentCandidate = nullptr;
         for (const auto &otherChild: getChildrenAs<Widget>()) {
            if (otherChild != removedChild){
               newCurrentCandidate = otherChild;
               if (isAfter) break;
            } else {
               isAfter = true;
            }
         }
         if (newCurrentCandidate){
            setCurrentTab(newCurrentCandidate);
         }
      }
   }
   cancelSubscription(removedChild);
   arrangeChildren();
}

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::setCurrentTab(Widget* w) {
   if (currentTab) publish(EventTabHidden(this, w));

   currentTab = w;
   //if current tab is null
   if (!w){
      currentTab = {};
      return;
   }

   auto children = getChildrenAs<Widget>();
   for (auto child : children){
      child->setVisible(child == currentTab.value());
   }
   if (currentTab) publish(EventTabShown(this, w));
}

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::setCurrentTabIndex(size_t index) {
   auto count = getChildren().size();
   if (getChildren().empty()) return;
   if (index < count) {
      setCurrentTab(getChildrenAs<Widget>()[index]);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void TabContainer::arrangeChildren() {
   //make each child the same size as the tab rect
   _childBoundingRect= getRect().toSizeRect();
   //make it shorter, allow room for tabs
   _childBoundingRect.y += tabHeight;
   _childBoundingRect.height -= tabHeight;

   _tabs.clear();
   for (auto child : getChildrenAs<Widget>()){
      layoutApplyRect(child, _childBoundingRect);
      //create a tab rect for the child
      _tabs.emplace_back(child, Rect<R_FLOAT>(0, 0, tabWidthMinimum, tabHeight));
   }
   updateTabExtents();
}

////////////////////////////////////////////////////////////////////////////////========/
void TabContainer::updateTabExtents() {
   R_FLOAT x = 0;
   for (auto& tab : _tabs){
      auto width = measureText(tab.widget->getName(), getTheme().font).x + tabPadding;
      tab.tabRect = Rect<R_FLOAT>(x, 0, width, tabHeight);
      x += width;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled TabContainer::_unhandled_input(const InputEvent& event){
   if (auto isMouse = event.isMouse()) {
      switch (event.eventId) {
         case InputEventMouseButton::ID: {
            auto& mouseEvent = event.toEvent<InputEventMouseButton>();
            if (mouseEvent.isDown) return nullptr; //only want uppies
            auto localPos = isMouse.value()->getLocalPos();
            for (auto& tabData : _tabs){
               if (tabData.tabRect.contains(localPos)) {
                  //clicked on the tab - set current index
                  setCurrentTab(tabData.widget);
                  return this;
               }
            }
         }
            break;
         default:
            return nullptr;
      }
   }
   return nullptr;
}