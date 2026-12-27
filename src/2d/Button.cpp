#include "Button.h"
using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
Handled Button::_unhandled_input(const InputEvent& event) {
   if (!getIsEnabled()) return nullptr;
   switch (event.eventId){
      case InputEventKey::ID:{
         auto &kbEvent = event.toEvent<InputEventKey>();
         switch (kbEvent.key){
            case InputInterface::KeyCode::KEY_SPACE:
            case InputInterface::KeyCode::KEY_ENTER:
            case InputInterface::KeyCode::KEY_KP_ENTER:
               if (kbEvent.isDown && !kbEvent.isRepeat && isFocused()){
                  if (_isToggle) setDown(!_down);
                  else click();
                  return this;
               }
         }
      }break;
      case InputEventMouseButton::ID: {
         auto &mbEvent = event.toEvent<InputEventMouseButton>();
         if (mbEvent.button == InputInterface::MouseButton::LEFT) {
            bool isInside = event.isMouse().value()->isInside();
            bool isPress = mbEvent.isDown && isInside;
            bool isRelease = isFocused() && _drawState == DrawState::DOWN_PRESS && !mbEvent.isDown;
            if (mbEvent.isDown && !isInside && isFocused()) {
               setFocused(false);
               //clear focus when clicking down outside the button
               //dont' handle
               return nullptr;
            }
            if (isPress && isInside) {
               //normal inside-click
               _drawState = DrawState::DOWN_PRESS;
               setFocused(true);
               return this;
            }
            if (isRelease) {
               //mouse release
               // (its state set before it's said: what hears of it asks what it is now)
               if (!_isToggle) {
                  _down = false;
                  _drawState = DrawState::UP;
                  _on_up_publish(!isInside);
               } else if (!isInside) {
                  _drawState = _down ? DrawState::DOWN : DrawState::UP; //(let go off it: as it was)
               } else if (_down) {
                  _down = false;
                  _drawState = DrawState::UP;
                  _on_up_publish(false);
               } else {
                  _down = true;
                  _drawState = DrawState::DOWN;
                  _on_down_publish();
               }
               if (!isInside) {
                  setFocused(false);
               }
               return this;
            }
         }
      }break;
   }
    return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Button::setDown(bool newDown, PublishType pubTybe){
   if (newDown && !getDown()) {
      _down = newDown;
      _drawState = DrawState::DOWN;
      if (pubTybe == PublishType::DO_PUBLISH) _on_down_publish();
   } else if (!newDown && getDown()){
      _down = newDown;
      _drawState = DrawState::UP;
      if (pubTybe == PublishType::DO_PUBLISH) _on_up_publish(false);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Button::click() {
   setDown(true, PublishType::DO_PUBLISH);
   setDown(false, PublishType::DO_PUBLISH);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Button::_render2D() const {
   const auto& palette = theme->palette;
   auto rect = getSizeRect();
   Style::PartState state;
   state.disabled = !getIsEnabled();
   state.hot = isHovered();
   state.pressed = _drawState != DrawState::UP; //toggled on shows as held down
   state.focused = isFocused();
   //the theme's own face, edge and focus, if it draws them; the icon and text go on it all the same
   const bool themeDrewFace = theme->drawPart(Style::Part::PushButton, state, rect);
   ColorRGBA fill = palette.control;
   ColorRGBA border = palette.border;
   ColorRGBA textColor = palette.text;
   if (!getIsEnabled()) {
      fill = palette.disabledFill;
      textColor = palette.textDisabled;
   } else if (_drawState == DrawState::DOWN_PRESS) {
      fill = palette.controlActive;
      border = palette.borderStrong;
   } else if (_drawState == DrawState::DOWN) {
      //toggled on
      fill = isHovered() ? palette.accentHover : palette.accent;
      border = palette.accentHover;
      textColor = palette.onAccent;
   } else if (isHovered()) {
      fill = palette.controlHover;
      border = palette.borderStrong;
   }
   const auto& look = theme->button;
   const bool selected = isFocused() && getIsEnabled();
   const bool hovered = isHovered() && getIsEnabled();
   const float step = look.hoverSeconds > 0 ? getFrameDelta() / look.hoverSeconds : 1.f;
   _hover = std::clamp(_hover + (hovered ? step : -step), 0.f, 1.f);
   if (themeDrewFace) {
      textColor = state.disabled ? palette.textDisabled : palette.text; //(not the accent's, toggled on)
   } else if (look.flat) {
      if (selected || _down || _drawState == DrawState::DOWN_PRESS) {
         textColor = palette.onAccent;
         drawRectangle(rect, _drawState == DrawState::DOWN_PRESS || hovered ? palette.accentHover : palette.accent);
      } else if (_hover > 0) {
         auto tint = palette.controlHover;
         tint.a = (unsigned char)(tint.a * _hover);
         drawRectangle(rect, tint);
         if (look.indicator) {
            const float height = rect.height * _hover;
            drawRectangle(Rect<float>(0,(rect.height-height)/2,4,height), palette.accent);
            if (hovered) textColor = palette.accentHover;
         }
      }
   } else {
      theme->drawBox(rect, fill, border);
      if (selected) theme->drawFocusRing(rect);
   }
   if (!themeDrewFace && selected && look.indicator) drawRectangle(Rect<float>(0,0,4,rect.height), palette.onAccent);
   const auto& font = *theme->font;
   const auto size = font.measure(text);
   const float iconWidth = _icon ? look.iconSize + (text.empty() ? 0 : look.iconGap) : 0;
   const float width = iconWidth + size.x;
   float x = (rect.width - width) / 2;
   if (look.alignment == Style::ButtonLook::Align::LEFT) x = theme->metrics.padX;
   if (look.alignment == Style::ButtonLook::Align::RIGHT) x = rect.width - theme->metrics.padX - width;
   if (look.flat && look.indicator && look.alignment == Style::ButtonLook::Align::LEFT)
      x += std::min(8.f, std::max(0.f, rect.width - x - width)) * _hover;
   if (_icon) {
      const float ix = look.trailingIcon ? x + width - look.iconSize : x;
      _icon({ix, (rect.height-look.iconSize)/2, look.iconSize, look.iconSize}, textColor);
      if (!look.trailingIcon) x += iconWidth;
   }
   const float y = (rect.height - size.y) / 2;
   if (theme->textShadow && !selected) drawText(text, {x+1,y+1}, font, ColorRGBA(0,0,0,160), font.size, font.spacing);
   drawText(text, {x,y}, font, textColor, font.size, font.spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Button::getDown() const {
   // a toggle: whether it's on (not whether it's being pressed, which doesn't change that till it's let go); a button
   // that isn't: whether it's held down
   if (_isToggle) return _down;
   return _drawState == DrawState::DOWN || _drawState == DrawState::DOWN_PRESS;
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void ToggleButton::_on_down_publish() {
   Button::_on_down_publish();
   publish(ToggleButton::ButtonToggleEvent(this));
}

/////////////////////////////////////////////////////////////////////////////////////////
void ToggleButton::_on_up_publish(bool mouseEscaped) {
   Button::_on_up_publish(mouseEscaped);
   publish(ToggleButton::ButtonToggleEvent(this));
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void PushButton::_on_up_publish(bool mouseEscaped) {
   Button::_on_up_publish(mouseEscaped);
   if (!mouseEscaped) publish(PushButton::ButtonPressEvent(this));
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void CheckBox::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   Style::PartState state;
   state.disabled = !getIsEnabled();
   state.hot = isHovered();
   state.checked = getDown();
   state.focused = isFocused();
   bool themeDrewBox = theme->drawPart(Style::Part::CheckBox, state, _box); //with its focus, if it shows any
   if (themeDrewBox) {
      //nothing more to draw for the box
   } else if (!getIsEnabled()) {
      theme->drawBox(_box, palette.disabledFill, palette.border, 3);
   } else if (getDown()) {
      theme->drawBox(_box, isHovered() ? palette.accentHover : palette.accent, palette.accentHover, 3);
      //the check mark
      auto at = [&](float x, float y){return Pos<float>(_box.x + _box.width * x, _box.y + _box.height * y);};
      drawLine({at(0.25, 0.52), at(0.44, 0.71)}, 2.0, palette.onAccent);
      drawLine({at(0.44, 0.71), at(0.77, 0.31)}, 2.0, palette.onAccent);
   } else {
      theme->drawBox(_box, palette.field, isHovered() ? palette.accent : palette.borderStrong, 3);
   }
   if (!themeDrewBox && isFocused()) theme->drawFocusRing(_box.embiggen(3), 5);
   drawText(text, _textRect.pos(), theme->font, getIsEnabled() ? palette.text : palette.textDisabled, theme->font->size, theme->font->spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void CheckBox::_on_rect_changed() {
   const float BOX = theme ? theme->metrics.checkSize : 16;
   static constexpr float GAP = 8;
   auto size = getSizeRect();
   _box = Rect<float>(4, (size.height - BOX) / 2, BOX, BOX);
   auto textX = _box.x + BOX + GAP;
   auto textHeight = theme ? theme->font->size : size.height;
   _textRect = Rect<float>(textX, (size.height - textHeight) / 2, std::max(0.0f, size.width - textX), textHeight);
}