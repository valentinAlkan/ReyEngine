#pragma once
#include "Widget.h"

namespace ReyEngine {

   struct ComboBoxData{};

   template <typename T>
   struct ComboBoxDataField {
      ComboBoxDataField(const std::string& text, const T& data)
      : text(text)
      , checkable(true)
      , checked(true)
      , data(data)
      {}
      std::string text;
      bool checkable;
      bool checked;
      bool highlighted = false;
      const T data;
   };

   template <typename T=int>
   class ComboBox : public Widget {
   public:
      enum class MenuDir {UP, DOWN};
      EVENT_ARGS(EventComboBoxItemSelected, 654654654, size_t itemIndex, const ComboBoxDataField<T>* field)
         , itemIndex(itemIndex)
         , field(field)
         {}
         const size_t itemIndex;
         const ComboBoxDataField<T>* field;
      };

      EVENT_ARGS(EventComboBoxItemHovered, 654654655, size_t itemIndex, const ComboBoxDataField<T>* field)
         , itemIndex(itemIndex)
         , field(field)
         {}
         const size_t itemIndex;
         const ComboBoxDataField<T>* field;
      };
      EVENT(EventComboBoxMenuClosed, 654654656){}};
      EVENT(EventComboBoxMenuOpened, 654654657){}};

      REYENGINE_OBJECT(ComboBox)
      ComboBox() {

      }
      ComboBox(const auto& items)
      : ComboBox()
      {
         setItems(items);
      }
      template <typename I>
      void setItems(const I& items, size_t _currentIndex=0) {
         for (auto& s : items){
            addItem(s);
         }
         setCurrentIndex(_currentIndex);
      }
      void setMenuDir(MenuDir m){_menuDir = m;}
      [[nodiscard]] MenuDir getMenuDir() const {return _menuDir;}
      void clear() {
         fields.clear();
         currentIndex.reset();
         _highlight = 0;
         _selectionMenuRect = Rect<float>(getSelectionMenuPos(), {getWidth(), 5});
         _selectionMenuItemRects.clear();
      }
      void eraseItem(size_t index) {
         if (index < fields.size()) {
            fields.erase(fields.begin() + (int64_t) index);
         }
      }
      void setCurrentIndex(size_t index) {
         if (index < fields.size()) {
            currentIndex = index;
         }
      }
      inline ComboBoxDataField<T>* addItem(const std::string& item) {
         static_assert(std::is_arithmetic_v<T>, "When using default addItem, T must be arithmetic in nature (int/uint/size_t, etc). "
                                                "Otherwise you must explicitly specify the stored value using one of the "
                                                "other addItem functions, since we cannot meaningfully infer what value T "
                                                "should map to in the default case");
         //guess what the next data value should be. Increment last field's value.
         if (auto hasField = getLastField()) {
            return addItem(item, hasField.value()->data + 1);
         }
         //try setting a zero value if there are no fields.
         return addItem(item, 0);
      }
      inline ComboBoxDataField<T>* addItem(const std::pair<std::string, T>& item) {return addItem(item.first, item.second);}
      inline ComboBoxDataField<T>* addItem(const std::string& s, const T& data){
         auto added = fields.emplace_back(std::make_unique<ComboBoxDataField<T>>(s, data)).get();
         if (!currentIndex) currentIndex = 0;
         return added;
      }
      inline void addItems(const std::vector<std::string> v) {
         for (const auto& item : v) {
            addItem(item);
         }
      }
      inline void addItems(const auto& kvp_iterable) {
         for (const auto& [key, value]: kvp_iterable) {
            addItem(key, value);
         }
      }
      [[nodiscard]] inline std::optional<size_t> getCurrentIndex() const {return currentIndex;}
      [[nodiscard]] inline size_t getItemCount() const {return fields.size();}
      [[nodiscard]] std::optional<std::string> text() const {
         if (!currentIndex) return {};
         return fields.at(currentIndex.value())->text;
      }
      [[nodiscard]] std::optional<ComboBoxDataField<T>*> getLastField() const {
         if (fields.empty()) return {};
         return fields.back().get();
      }
      [[nodiscard]] std::optional<ComboBoxDataField<T>*> getCurrentField() const {
         if (!currentIndex) return {};
         return fields.at(currentIndex.value()).get();
      }
      [[nodiscard]] std::optional<ComboBoxDataField<T>*> getField(size_t index) const{
         if (index >= fields.size()) return {};
         return fields.at(index).get();
      }
      void render2D(RenderContext&) const override{
         const auto& palette = theme->palette;
         const auto& metrics = theme->metrics;
         auto dropRect = getSizeRect().splitAtHPos(getWidth() - metrics.dropButtonWidth).second;
         Style::PartState state;
         state.disabled = !getIsEnabled();
         state.hot = isHovered();
         state.pressed = _isOpen;
         state.focused = isFocused();
         if (theme->drawPart(Style::Part::ComboField, state, getSizeRect())) {
            theme->drawPart(Style::Part::ComboDropButton, state, dropRect);
         } else {
            //draw the background
            theme->drawBox(getSizeRect(), getIsEnabled() ? palette.field : palette.disabledFill, palette.border);
            if (_isOpen || isFocused()) theme->drawFocusRing(getSizeRect());
            else if (isHovered()) theme->drawOutline(getSizeRect(), palette.borderStrong);

            //draw the drop arrow: a chevron in the handle
            auto center = dropRect.center();
            float s = 4;
            float d = _menuDir == MenuDir::UP ? -2 : 2; //which way the point faces
            drawLine({{center.x - s, center.y - d}, {center.x, center.y + d}}, 1.5, palette.textMuted);
            drawLine({{center.x, center.y + d}, {center.x + s, center.y - d}}, 1.5, palette.textMuted);
         }

         auto& font = theme->font;

         auto textheight = font->size;
         //available vertical height
         auto availableHeight= getRect().height;
         auto textPosV = (availableHeight - textheight) / 2;

         //draw current item
         if (auto hasField = getCurrentField()){
            drawText(hasField.value()->text, {metrics.padX, textPosV}, font, getIsEnabled() ? palette.text : palette.textDisabled, font->size, font->spacing);
         }

         //draw if the menu is open
         if (_isOpen && theme->drawPart(Style::Part::PopupList, {}, _selectionMenuRect)){
            for (unsigned int i=0; i < fields.size(); i++){
               auto& field = fields.at(i);
               auto& rect = _selectionMenuItemRects.at(i);
               Style::PartState state;
               state.hot = field->highlighted;
               //inside the list's one pixel edge
               theme->drawPart(Style::Part::PopupListItem, state, {rect.x + 1, rect.y, rect.width - 2, rect.height});
               drawText(field->text, {rect.x + metrics.padX, rect.y + (rect.height - font->size) / 2}, font, theme->partTextColor(Style::Part::PopupListItem, state), font->size, font->spacing);
            }
         } else if (_isOpen){
            theme->drawBox(_selectionMenuRect, palette.field, palette.border);
            for (unsigned int i=0; i < fields.size(); i++){
               auto& field = fields.at(i);
               auto& rect = _selectionMenuItemRects.at(i);
               if (field->highlighted){
                  Rect<float> pill = {rect.x + 3, rect.y + 1, rect.width - 6, rect.height - 2};
                  drawRectangleRounded(pill, Theme::roundness(pill, metrics.radius), metrics.segments, palette.hoverRow);
               }
               drawText(field->text, {rect.x + metrics.padX, rect.y + (rect.height - font->size) / 2}, font, palette.text, font->size, font->spacing);
            }
         }
      }

   protected:
      void _init() override {
         setMinSize(0,  theme->font->size + theme->metrics.padY * 2);
         setMaxSize(std::numeric_limits<float>::max(), theme->font->size + theme->metrics.padY * 2);
      }
      Handled _unhandled_input(const InputEvent& event) override {
         auto closeMenu = [this]() {
            setModal(false);
            _isOpen = false;
            publish<EventComboBoxMenuClosed>(EventComboBoxMenuClosed(this));
         };

         auto openMenu = [this]() {
            setFocused(true);
            setModal(true);
            _highlight = currentIndex.value_or(0) < fields.size() ? currentIndex.value_or(0) : 0;
            for (size_t i = 0; i < fields.size(); ++i) fields[i]->highlighted = i == _highlight;
            //build the menu rect
            _selectionMenuRect = Rect<float>(getSelectionMenuPos(), {getWidth(), theme->metrics.rowHeight * fields.size()});
            //build the item rects
            _selectionMenuItemRects.clear();
            for (unsigned int i = 0; i < fields.size(); i++) {
               fieldSelectionRectHeight = theme->metrics.rowHeight;
               auto itemWidth = getRect().width;
               auto itemY = getRect().height + (i * fieldSelectionRectHeight);
               _selectionMenuItemRects.emplace_back(Rect<float>(getSelectionMenuPos() + Pos<float>(0, itemY - getHeight()), {itemWidth, fieldSelectionRectHeight}));
            }
         };

         if (!getIsEnabled()) return nullptr;
         if (auto key = event.isEvent<InputEventKey>(); key && key.value()->isDown && (isFocused() || _isOpen)) {
            using Key = InputInterface::KeyCode;
            const auto code = key.value()->key;
            if (_isOpen && code == Key::KEY_ESCAPE) {closeMenu(); return this;}
            if (fields.empty()) return nullptr;
            if (_highlight >= fields.size()) _highlight = 0;
            if (code == Key::KEY_ENTER || code == Key::KEY_SPACE || code == Key::KEY_KP_ENTER) {
               if (!key.value()->isRepeat) {
                  if (!_isOpen) {
                     _isOpen = true;
                     openMenu();
                     publish<EventComboBoxMenuOpened>(EventComboBoxMenuOpened(this));
                  } else {
                     currentIndex = _highlight;
                     publish<EventComboBoxItemSelected>(EventComboBoxItemSelected(this, _highlight, fields[_highlight].get()));
                     closeMenu();
                  }
               }
               return this;
            }
            if (_isOpen && (code == Key::KEY_DOWN || code == Key::KEY_UP)) {
               _highlight = (_highlight + (code == Key::KEY_DOWN ? 1 : fields.size()-1)) % fields.size();
               for (size_t i = 0; i < fields.size(); ++i) fields[i]->highlighted = i == _highlight;
               return this;
            }
         }
         if (auto isMouse = event.isMouse()) {
            auto& mouse = isMouse.value();
            //only accept inputs that are inside the main rect unless we are modal
            if (!mouse->isInside() && !isModal()) return nullptr;
            //open the menu
            if (mouse) {
               switch (event.eventId) {
                  case InputEventMouseMotion::ID: {
                     if (_isOpen) {
                        //highlight the field
                        auto indexAt = getIndexAt(mouse->getLocalPos());
                        if (indexAt) {
                           _highlight = *indexAt;
                           for (unsigned int i = 0; i < fields.size(); i++) {
                              auto& field = fields.at(i);
                              field->highlighted = indexAt.value() == i;
                              if (field->highlighted) {
                                 EventComboBoxItemHovered hoverEvent(this, i, field.get());
                                 publish(hoverEvent);
                              }
                           }
                           return this;
                        }
                     }
                     break;
                  }
                  case InputEventMouseButton::ID: {
                     auto& mbEvent = event.toEvent<InputEventMouseButton>();
                     if (mbEvent.isDown) return nullptr;
                     if (mouse->isInside()) {
                        //toggle menu visibility
                        _isOpen = !_isOpen;
                        if (_isOpen) {
                           //declare widget modal
                           openMenu();
                           publish<EventComboBoxMenuOpened>(EventComboBoxMenuOpened(this));
                        } else {
                           closeMenu();
                        }
                        return this;
                     } else {
                        //if the mouse was outside the widget's own rect, but the widget is receiving modal input
                        if (_selectionMenuRect.contains(mouse->getLocalPos())) {
                           //the mouse is inside the selectionmenu rect - treat it as item selection input
                           auto indexAt = getIndexAt(mouse->getLocalPos());
                           if (indexAt) {
                              //select the item at hte mouse position
                              currentIndex = indexAt.value();
                              EventComboBoxItemSelected selectEvent(this, indexAt.value(),
                                                                    getField(indexAt.value()).value());
                              publish(selectEvent);
                           }
                        }
                        //close the menu
                        closeMenu();
                        return this;
                     }
                     break;
                  }
               }
            }
         }
         return nullptr;
      }
      [[nodiscard]] std::optional<size_t> getIndexAt(const Pos<float>& pos) const {
         //get the item in the dropdown list at the specified location
         for (unsigned int i = 0; i < fields.size(); i++) {
            auto& selectionRect = _selectionMenuItemRects.at(i);
            if (selectionRect.contains(pos)) {
               return i;
            }
         }
         return {};
      }
      [[nodiscard]] Pos<float> getSelectionMenuPos() {
         switch (_menuDir) {
            case MenuDir::UP: return {0, -(theme->metrics.rowHeight * fields.size())};
            case MenuDir::DOWN: return {0, getHeight()};
         }
         throw std::runtime_error("Unhandled direction!");
      }
      void _on_modality_lost() override { _isOpen = false;}
      std::string toolTip;
      std::vector<std::unique_ptr<ComboBoxDataField<T>>> fields; //dont want addresses to change
      std::optional<size_t> currentIndex;

   private:
      float fieldSelectionRectHeight{};
      size_t _highlight = 0;
      bool _isOpen = false;
      Rect<int> _selectionMenuRect;
      std::vector<Rect<float>> _selectionMenuItemRects;
      MenuDir _menuDir = MenuDir::DOWN;
   };
}