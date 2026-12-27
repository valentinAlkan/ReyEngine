#include "MenuBar.h"
#include "Canvas.h"

using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
void Internal::MenuInterface::MenuEntry::setText(const std::string& text) {
   _text = text;
   _interface->_on_change();
}

void Internal::MenuInterface::MenuEntry::setShortcut(const std::string& shortcut) {
   _shortcut = shortcut;
   _interface->_on_change();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Internal::MenuInterface::MenuEntry::setIcon(std::shared_ptr<ReyTexture>& icon) {
   _icon = icon;
   _interface->_on_change();
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
Internal::MenuInterface::MenuEntry* Internal::MenuInterface::push_back(std::unique_ptr<MenuInterface::MenuEntry>&& entry) {
   _entries.push_back(std::move(entry));
   _on_change();
   return _entries.back().get();
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Internal::MenuInterface::MenuEntry*> Internal::MenuInterface::at(const Pos<float>& p) {
   for (const auto& entry : _entries){
      if (entry->_area.contains(p)){return entry.get();}
   }
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::_init() {
   setMinWidth(200);
   _handleAllModalInput = false; //allow input to fall through, in case a menu bar needs it.
}

/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   const auto& metrics = theme->metrics;
   if (theme->drawPart(Style::Part::MenuPopup, {}, getSizeRect())) {
      for (const auto& entry : _entries){
         Style::PartState state;
         state.hot = _activeEntry && _activeEntry.value() == entry.get();
         if (state.hot) theme->drawPart(Style::Part::MenuPopupItem, state, entry->_area.copy().embiggen(-2));
         auto textPos = entry->_area.copy().pushX(metrics.padX).pushY(_rowSpacing / 2).pos();
         drawText(entry->_text, textPos, theme->font, theme->partTextColor(Style::Part::MenuPopupItem, state), theme->font->size, theme->font->spacing);
      }
      return;
   }
   theme->drawBox(getSizeRect(), palette.field, palette.border, theme->metrics.containerRadius);
   if (_activeEntry){
      //a copy: embiggen on the entry's own rect would shrink it in place, a little more each frame
      auto highlight = _activeEntry.value()->_area.copy().embiggen(-2);
      highlight.x += 2; highlight.width -= 4;
      drawRectangleRounded(highlight, Theme::roundness(highlight, metrics.radius), metrics.segments, palette.hoverRow);
   }
   for (const auto& entry : _entries){
      auto textPos = entry->_area.copy().pushX(metrics.padX).pushY(_rowSpacing / 2).pos();
      drawText(entry->_text, textPos, theme->font, palette.text, theme->font->size, theme->font->spacing);
      if (entry->_shortcut.empty()) continue;
      //its shortcut, muted, against the right edge (as native menus have them)
      const float width = measureText(entry->_shortcut, theme->font).x;
      const Pos<float> at = {getWidth() - metrics.padX - width, textPos.y};
      drawText(entry->_shortcut, at, theme->font, palette.textMuted, theme->font->size, theme->font->spacing);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::_on_change() {
   setMinSize(_calculateSize());
}

/////////////////////////////////////////////////////////////////////////////////////////
Size<float> DropDownMenu::_calculateSize() {
   //as wide as its widest entry, with its shortcut (a gap between them), and no narrower than it's been made
   constexpr float GAP = 32;
   float width = getWidth();
   for (auto& entry : _entries){
      float w = measureText(entry->_text, theme->font).x + theme->metrics.padX * 2;
      if (!entry->_shortcut.empty()) w += GAP + measureText(entry->_shortcut, theme->font).x;
      width = std::max(width, w);
   }
   Rect<float> r;
   float yPos = 0;
   for (auto& entry : _entries){
      auto textSize = measureText(entry->_text, theme->font);
      r.width = width;
      r.height = textSize.y + _rowSpacing;
      entry->_area = r;
      r.y = yPos += r.height;
   }
   return {width, r.y};
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled DropDownMenu::_unhandled_input(const ReyEngine::InputEvent& e) {
   switch (e.eventId){
      case InputEventMouseMotion::ID:{
         auto& mmEvent = e.toEvent<InputEventMouseMotion>();
         if (mmEvent.mouse.isInside()) {
            _activeEntry = at(mmEvent.mouse.getLocalPos());
            return this;
         }
         _activeEntry.reset(); //mouse left the menu: nothing is hovered
         //actively offer the input to the parent
         break;}
      case InputEventMouseButton::ID:{
         auto& mbEvent = e.toEvent<InputEventMouseButton>();
         if (!mbEvent.isDown) {
            if (!mbEvent.mouse.isInside()) {
               close();
               return this;
            }
            for (auto &entry: _entries) {
               if (entry->_area.contains(mbEvent.mouse.getLocalPos())) {
                  close();
                  publish(EventItemSelected(this, entry.get()));
               }
            }
         }
         return this;}
   }
   return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::open() {
   //a freshly shown menu has nothing hovered yet. Done here rather than in close(), since
   //hideAllDropDowns() hides menus with setVisible(false) and never runs close(). Cleared
   //before the show hooks so a subscriber can still pre-highlight an entry if it wants to.
   _activeEntry.reset();
   _on_about_to_show();
   publish(EventAboutToShow(this));
   setVisible(true);
   setModal(true);
}

/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::close() {
   _on_about_to_hide();
   publish(EventAboutToHide(this));
   setVisible(false);
   setModal(false);
   if (auto parent = getParentWidget()){
      if (auto menu = parent.value()->as<MenuBar>()){
         menu.value()->hideAllDropDowns();
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void DropDownMenu::addEntry(std::shared_ptr<ReyTexture> icon, const std::string &text) {
   _entries.emplace_back(make_unique<Internal::MenuInterface::MenuEntry>(this, icon, text));
   _on_change();
}

void DropDownMenu::addEntry(const std::string& text, const std::string& shortcut) {
   _entries.emplace_back(make_unique<Internal::MenuInterface::MenuEntry>(this, nullptr, text));
   _entries.back()->_shortcut = shortcut;
   _on_change();
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::_init() {
   setMinHeight(theme->font->size + 14);
}

/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::_on_change() {
   _lastDrop = nullptr;
   _openEntry.reset(); //entries may have been rebuilt or cleared out from under us
   //each entry's pill is inset 3 from its area, with the theme's padding either side of the text
   const float spacing = theme->metrics.padX * 2 + 6;
   Rect<float> r = getSizeRect();
   r.x = 1;
   for (auto& entry : _entries){
      r.width =  measureText(entry->_text, theme->font).x + spacing;
      entry->_area = r;
      r.x += r.width;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled MenuBar::_unhandled_input(const InputEvent& e) {
   switch (e.eventId){
      case InputEventMouseMotion::ID:{
         auto& mmEvent = e.toEvent<InputEventMouseMotion>();
         if (mmEvent.mouse.isInside() && _lastDrop) {
            //check if we should open a new drop down menu from modal input
            if (auto canvas = getCanvas()) {
               if (auto dropDown = getDropDownAt(mmEvent.mouse.getLocalPos())) {
                  hideAllDropDowns();
                  _activeEntry = at(mmEvent.mouse.getLocalPos());
                  setFocused(true);
                  showDropDown(dropDown);
               }
            }
            return this;
         } else if (isFocused() && _lastDrop) {
             if (auto newActive = at(mmEvent.mouse.getLocalPos())){
                _activeEntry = newActive;
             }
            return this;
         }
         break;}
      case InputEventMouseButton::ID:{
         auto& mbEvent = e.toEvent<InputEventMouseButton>();
         if (!mbEvent.isDown) {
            hideAllDropDowns();
            if (mbEvent.mouse.isInside()) {
               showDropDownAt(mbEvent.mouse.getLocalPos());
               return this;
            }
         }
      break;}
   }
   return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::render2D(RenderContext&) const {
   //the entry that opened the current dropdown stays lit for as long as that dropdown is up.
   //Gated on live visibility rather than on a close() callback, because menus are also hidden
   //via setVisible(false) in hideAllDropDowns(), which never runs close().
   const auto& palette = theme->palette;
   const auto& metrics = theme->metrics;
   bool open = _openEntry && _lastDrop && _lastDrop->getVisible();
   if (theme->drawPart(Style::Part::MenuBar, {}, getSizeRect())) {
      for (const auto& entry : _entries){
         Style::PartState state;
         state.pressed = open && _openEntry.value() == entry.get();
         state.hot = _activeEntry && _activeEntry.value() == entry.get();
         if (state.pressed || state.hot) theme->drawPart(Style::Part::MenuBarItem, state, entry->_area);
         auto textSize = measureText(entry->_text, theme->font);
         Pos<float> textPos = {entry->_area.x + (entry->_area.width - textSize.x) / 2, entry->_area.y + (entry->_area.height - textSize.y) / 2};
         drawText(entry->_text, textPos, theme->font, theme->partTextColor(Style::Part::MenuBarItem, state), theme->font->size, theme->font->spacing);
      }
      return;
   }
   theme->drawBox(getSizeRect(), palette.surface, palette.border, theme->metrics.containerRadius);
   //entries are pills inset from the bar's edges
   auto pill = [&](const MenuEntry& entry){return entry._area.embiggen(-3);};
   if (open){
      auto r = pill(*_openEntry.value());
      drawRectangleRounded(r, Theme::roundness(r, metrics.radius), metrics.segments, palette.selection);
   }
   if (_activeEntry && (!open || _activeEntry != _openEntry)){
      auto r = pill(*_activeEntry.value());
      drawRectangleRounded(r, Theme::roundness(r, metrics.radius), metrics.segments, palette.hoverRow);
   }

   for (const auto& entry : _entries){
      auto textSize = measureText(entry->_text, theme->font);
      Pos<float> textPos = {entry->_area.x + metrics.padX + 3, entry->_area.y + (entry->_area.height - textSize.y) / 2};
      drawText(entry->_text, textPos, theme->font, palette.text, theme->font->size, theme->font->spacing);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<DropDownMenu> MenuBar::createDropDown(const std::string& name) {
   push_back(name);
   auto dropDown = make_child<DropDownMenu>(this, DROP_DOWN_PREFIX + name);
   dropDown->setVisible(false);
   return dropDown;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<DropDownMenu*> MenuBar::getDropDown(const std::string& menu) const {
   for (const auto& child : getChildren()){
      if (child->getName() == DROP_DOWN_PREFIX + menu) return child->as<DropDownMenu>().value();
   }
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::showDropDown(const std::string& menu, const Pos<float>& pos) {
   if (auto dropDownOpt = getDropDown(menu)){
      auto dropDown = dropDownOpt.value();
      _lastDrop = dropDown;
      //remember which entry this menu belongs to so we can keep it highlighted while it's open
      _openEntry.reset();
      for (const auto& entry : _entries){
         if (entry->_text == menu){
            _openEntry = entry.get();
            break;
         }
      }
      dropDown->open();
      dropDown->setPosition(pos);
   } else {
      Logger::warn() << "No menu entry for " << menu << endl;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::showDropDown(ReyEngine::DropDownMenu* dropDown) {
   if (dropDown){
      for (const auto& entry : _entries){
         if (DROP_DOWN_PREFIX + entry->_text == dropDown->getName()){
            showDropDown(entry->_text, entry->_area.bottomLeft());
            break;
         }
      }
   } else {
      Logger::warn() << "Null dropdown menu!" << endl;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
DropDownMenu* MenuBar::getDropDownAt(const Pos<float>& pos) {
   for (const auto& entry : _entries) {
      if (entry->_area.contains(pos)){
         if (auto dropDown = getDropDown(entry->_text)) return dropDown.value();
      }
   }
   return nullptr;
}


/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::showDropDownAt(const Pos<float>& pos) {
   if (auto dropDown = getDropDownAt(pos)) showDropDown(dropDown);
}

/////////////////////////////////////////////////////////////////////////////////////////
void MenuBar::hideAllDropDowns() {
   for (auto& child : getChildren()){
      if (auto dropDown = child->as<DropDownMenu>()){
         dropDown.value()->setVisible(false);
      }
   }
   _activeEntry.reset();
   _openEntry.reset();
   _lastDrop = nullptr;
}