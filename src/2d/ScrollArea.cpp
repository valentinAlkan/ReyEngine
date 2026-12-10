#include "Window.h"
#include "ScrollArea.h"
#include "rlgl.h"
#include "Label.h"
using namespace std;
using namespace ReyEngine;

/////////////////////////////////////////////////////////////////////////////////////////
Handled Internal::ScrollAreaViewport::_processInput(const InputEvent& e) {
   //input has to stop at the same edge the scissor does, otherwise clipped-away content
   //is still clickable.
   if (auto isMouse = e.isMouse(); isMouse && !isMouse.value()->isInside()) return nullptr;
   return Widget::_processInput(e);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Internal::ScrollAreaContent::_on_child_rect_changed(Widget*) {
   _owner.refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Internal::ScrollAreaContent::_on_child_added_to_tree(TypeNode*) {
   _owner.refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::render2D(RenderContext&) const {
   //the old Canvas-based implementation got this from ClearBackground on its render target
   const auto& theme = getTheme();
   if (!theme.drawPart(Style::Part::Frame, {.hot = isHovered()}, getSizeRect())) {
      theme.drawBox(getSizeRect(), theme.palette.surface, theme.palette.border, theme.metrics.containerRadius);
   }
   //the corner between the two scroll bars, which neither covers
   if (_vslider && _vslider->getVisible() && _hslider && _hslider->getVisible()) {
      drawRectangle({_vslider->getRect().x, _hslider->getRect().y, _vslider->getWidth(), _hslider->getHeight()}, theme.palette.surface);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
ScrollArea::ScrollArea() {
   _ignoreOutsideInput = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
TypeNode* ScrollArea::getChildInsertionNode() {
   //before _init runs we have no content node yet, so internal setup lands on us directly
   return _content ? _content->getNode() : getNode();
}

/////////////////////////////////////////////////////////////////////////////////////////
Size<R_FLOAT> ScrollArea::getViewportSize() const {
   return {_scroll.axisX().viewport(), _scroll.axisY().viewport()};
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::_init() {
   //Build our internal children against getNode() explicitly - passing the raw TypeNode
   //bypasses getChildInsertionNode(), which is what keeps them out of the content area.
   _viewport = make_child<Internal::ScrollAreaViewport>(getNode(), std::string(VIEWPORT_NAME));
   _content = make_child<Internal::ScrollAreaContent>(_viewport->getNode(), std::string(CONTENT_NAME), *this);
   _vslider = make_child<Slider>(getNode(), std::string(VSLIDER_NAME), Slider::SliderType::VERTICAL);
   _hslider = make_child<Slider>(getNode(), std::string(HSLIDER_NAME), Slider::SliderType::HORIZONTAL);

   _scroll.attachVBar(_vslider);
   _scroll.attachHBar(_hslider);

   //bar drag -> offset. fromBar so the model doesn't write back and fight the drag.
   subscribe<Slider::EventSliderValueChanged>(_hslider, [this](const auto& e){
      _scroll.setOffsetX((float)e.value, /*fromBar*/true);
      applyOffset();
   });
   subscribe<Slider::EventSliderValueChanged>(_vslider, [this](const auto& e){
      _scroll.setOffsetY((float)e.value, /*fromBar*/true);
      applyOffset();
   });

   //Focus the slider for the duration of a drag so it keeps receiving input once the
   //mouse leaves our rect. Focus lives on the owning canvas, which is now somewhere
   //above us rather than being us.
   auto cbSliderPress = [](Slider::EventSliderPressed& event){
      event.publisher->template asMut<Slider>().value()->setFocused(true);
   };
   auto cbSliderRelease = [](Slider::EventSliderReleased& event){
      event.publisher->template asMut<Slider>().value()->setFocused(false);
   };
   subscribeMutable<Slider::EventSliderPressed>(_vslider, cbSliderPress);
   subscribeMutable<Slider::EventSliderPressed>(_hslider, cbSliderPress);
   subscribeMutable<Slider::EventSliderReleased>(_vslider, cbSliderRelease);
   subscribeMutable<Slider::EventSliderReleased>(_hslider, cbSliderRelease);

   refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::hideVSlider(bool hidden) {
   _hideVSlider = hidden;
   refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::hideHSlider(bool hidden) {
   _hideHSlider = hidden;
   refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::setOffsetX(const Percent& pct) {
   _scroll.setOffsetX(_scroll.maxOffsetX() * Fraction(pct).get());
   applyOffset();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::setOffsetY(const Percent& pct) {
   _scroll.setOffsetY(_scroll.maxOffsetY() * Fraction(pct).get());
   applyOffset();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::setOffsetX(float amt) {
   _scroll.setOffsetX(amt); //clamped by the model
   applyOffset();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::setOffsetY(float amt) {
   _scroll.setOffsetY(amt); //clamped by the model
   applyOffset();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::applyOffset() {
   if (!_content) return;
   //scrolling forward moves the content backward
   const auto offset = _scroll.offset();
   const Pos<R_FLOAT> newPos = {-offset.x, -offset.y};
   if (_content->getPos() == newPos) return;
   //guard: moving the content notifies us right back as a child-rect change
   const bool wasRefreshing = _refreshing;
   _refreshing = true;
   _content->setPosition(newPos);
   _refreshing = wasRefreshing;
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::refreshScroll() {
   if (_refreshing) return;   //re-entered from our own child updates
   if (!_content) return;     //_init hasn't run yet
   _refreshing = true;

   //everything sits inside the theme's frame
   const float inset = getTheme().metrics.frameWidth;
   const Size<R_FLOAT> ourSize = {std::max<R_FLOAT>(0, getWidth() - inset * 2), std::max<R_FLOAT>(0, getHeight() - inset * 2)};

   const float sliderSize = getTheme().metrics.scrollbarWidth;
   //Sizing the content can resize what's in it (anchored children follow its width), which can change what
   //the bars need - news that arrives while _refreshing, so is dropped. So go again until the content holds
   //still: a bar appearing only ever shrinks the viewport, so this settles in a pass or two.
   //How far the children reach, from the content's top left. Not getChildBoundingBox(), which counts the content
   //node's own size too: that's the last viewport, so a bar showing on one axis would make the content look as
   //wide as the area was without it, and call for the other bar.
   auto childExtent = [this](){
      Size<R_FLOAT> extent = {0, 0};
      for (auto& child : _content->getChildren()) {
         auto isWidget = child->as<Widget>();
         if (!isWidget || !isWidget.value()->getVisible()) continue;
         auto r = isWidget.value()->getRect();
         extent.x = std::max(extent.x, r.x + r.width);
         extent.y = std::max(extent.y, r.y + r.height);
      }
      return extent;
   };
   for (int pass = 0; pass < 3; pass++) {
      const auto contentSize = childExtent();

      //Resolves both axes together: a bar on one axis eats into the other's viewport, which
      //can be exactly what makes the other bar necessary.
      _scroll.layout(contentSize, ourSize, sliderSize);

      //the model sets bar visibility from need; the hide flags override it
      if (_vslider) _vslider->setVisible(!_hideVSlider && _scroll.needsVBar());
      if (_hslider) _hslider->setVisible(!_hideHSlider && _scroll.needsHBar());

      const auto viewportSize = getViewportSize();
      if (_viewport) _viewport->setRect({{inset, inset}, viewportSize});
      //content matches the viewport so anchored/FILL children fill the visible area
      if (_content->getSize() == viewportSize) break; //nothing in it moved
      _content->setSize(viewportSize);
      if (childExtent() == contentSize) break;
   }

   //with both bars showing, neither takes the corner between them
   const bool bothBars = _vslider && _vslider->getVisible() && _hslider && _hslider->getVisible();
   if (_vslider) _vslider->setRect({inset + ourSize.x - sliderSize, inset, sliderSize, ourSize.y - (bothBars ? sliderSize : 0)});
   if (_hslider) _hslider->setRect({inset, inset + ourSize.y - sliderSize, ourSize.x - (bothBars ? sliderSize : 0), sliderSize});

   _refreshing = false;
   applyOffset();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::_on_rect_changed(){
   refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
void ScrollArea::_on_child_rect_changed(Widget* child){
   //our own children are the viewport and the sliders, all of which we place ourselves
   if (child == _viewport.get() || child == _vslider.get() || child == _hslider.get()) return;
   refreshScroll();
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled ScrollArea::_processInput(const InputEvent& e) {
   //Canvas used to do this for us. Focused/modal widgets still need the event even when
   //the pointer has left us - that's what keeps a slider drag alive.
   if (_ignoreOutsideInput && !isFocused() && !isModal()) {
      if (auto isMouse = e.isMouse(); isMouse && !isMouse.value()->isInside()) return nullptr;
   }
   return Widget::_processInput(e);
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled ScrollArea::_unhandled_input(const InputEvent& e) {
   switch (e.eventId){
      case InputEventMouseWheel::ID:{
         constexpr float WHEEL_SPEED = 30.0f; //pixels per wheel notch, matching Tree
         auto& mwEvent = e.toEvent<InputEventMouseWheel>();
         bool handled = false;
         if (_scroll.needsHBar() && mwEvent.wheelMove.x != 0){
            _scroll.scrollByX(-mwEvent.wheelMove.x * WHEEL_SPEED);
            handled = true;
         }
         if (_scroll.needsVBar() && mwEvent.wheelMove.y != 0){
            _scroll.scrollByY(-mwEvent.wheelMove.y * WHEEL_SPEED);
            handled = true;
         }
         if (handled) {
            applyOffset();
            return {this, e.isMouse().value()->getLocalPos()};
         }
      }
   }
   return nullptr;
}
