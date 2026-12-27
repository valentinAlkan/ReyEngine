#pragma once
#include "Widget.h"
#include "MathUtils.h"

namespace ReyEngine{
   class Slider : public Widget {
   public:
      REYENGINE_OBJECT(Slider)
      EVENT(EventSliderValueChanged, 812735879612)
         {}
         double value;
         Fraction pct;
      };

      EVENT(EventSliderPressed, 812735879613)
         {}
         double value;
         Fraction pct;
      };

      EVENT(EventSliderReleased, 812735879614)
         {}
         double value;
         Fraction pct;
      };

      enum class SliderType{VERTICAL, HORIZONTAL};
      Vec2<double> getRange(){return _range;}
      void setRange(Vec2<double> newRange){
         minSliderValue = newRange.x;
         maxSlidervalue = newRange.y;
         _range = {minSliderValue, maxSlidervalue};
         sliderValue = Math::clamp(minSliderValue, maxSlidervalue, sliderValue);
         _compute_appearance();
      }
      // Set the visible amount (page size) - determines grabber size
      // When visibleAmount >= range, grabber fills the slider
      // When visibleAmount is small relative to range, grabber is small (down to minimum)
      void setVisibleAmount(double amount) {
         _visibleAmount = amount;
         _compute_appearance();
      }
      double getVisibleAmount() const { return _visibleAmount; }
      /// how far a click on either arrow moves it (in its value's units)
      void setNudgeAmount(double amount){_nudgeAmount = amount;}
      inline float getSliderValue() const {return sliderValue;}
      inline void setSliderValue(float value, bool publish=true){
         sliderValue = Math::clamp(minSliderValue, maxSlidervalue, value);
         _compute_appearance(); //(the grabber's where the value is, to be caught there)
         if (publish) _publish_slider_val<EventSliderValueChanged>();
         _compute_appearance();
      }
      inline Fraction getSliderPct() const {return minSliderValue == maxSlidervalue ? Fraction(0.f) : _range.pct(sliderValue);}
      void setReadOnly(bool readOnly){
         _readOnly = readOnly;
         if (readOnly) {
            _is_dragging = false;
            if (isFocused()) setFocused(false);
         }
      }
      bool isReadOnly() const {return _readOnly;}
      void nudge(int direction){
         if (!_readOnly && getIsEnabled()) setSliderValue(sliderValue + direction * _nudgeAmount);
      }

      // Shared by the widget and custom-drawn overlays. Values include partial segments.
      static void drawBar(Rect<float> rect, float pct, const Style::SliderLook& look,
                          ColorRGBA track, ColorRGBA fill, bool vertical = false) {
         using Appearance = Style::SliderLook::Appearance;
         const float length = vertical ? rect.height : rect.width;
         if (rect.width <= 0 || rect.height <= 0) return;
         const int count = look.appearance == Appearance::SEGMENTED ? std::clamp(look.segments, 1, 1024) : 1;
         const float gap = std::clamp(look.segmentSpacing, 0.f, length / count);
         const float cell = (length - (count-1)*gap) / count;
         auto strip = [&](float offset, float size, ColorRGBA color){
            if (size <= 0) return;
            if (look.reverse) offset = length - offset - size;
            if (vertical) drawRectangle(Rect<float>(rect.x, rect.y+offset, rect.width, size), color);
            else drawRectangle(Rect<float>(rect.x+offset, rect.y, size, rect.height), color);
         };
         for (int i = 0; i < count; ++i) {
            const float at = i * (cell + gap);
            strip(at, cell, track);
            if (look.showFill.value_or(true)) strip(at, cell * std::clamp(pct * count - i, 0.f, 1.f), fill);
         }
      }
      inline void setSliderPct(Fraction pct, bool publish=true){setSliderValue(_range.lerp(pct), publish);}

      Slider(SliderType sliderDir)
      : sliderType(sliderDir)
      {
         constexpr float DEFAULT_SIZE = 20;
         constexpr float MAX_SIZE = 50;
         switch (sliderDir){
            case SliderType::HORIZONTAL:
               maxSize = {std::numeric_limits<float>::max(), MAX_SIZE};
               setHeight(DEFAULT_SIZE);
               break;
            case SliderType::VERTICAL:
               maxSize = {MAX_SIZE, std::numeric_limits<float>::max()};
               setWidth(DEFAULT_SIZE);
               break;
         }
         _range = {minSliderValue, maxSlidervalue};
      }
   protected:
      Handled _unhandled_input(const InputEvent& e) override {
         if (_readOnly || !getIsEnabled()) return nullptr;
         auto mouseEvent = e.isMouse();
         if (!mouseEvent) return nullptr;
         auto localPos = mouseEvent.value()->getLocalPos();
         if (theme->slider.appearance != Style::SliderLook::Appearance::SCROLLBAR) {
            const bool vertical = sliderType == SliderType::VERTICAL;
            const float length = vertical ? getHeight() : getWidth();
            const float end = theme->slider.showNudgeButtons.value_or(false) ? std::min(length/3, vertical ? getWidth() : getHeight()) : 0;
            const float at = vertical ? localPos.y : localPos.x;
            if (auto button = e.isEvent<InputEventMouseButton>()) {
               if (button.value()->button != InputInterface::MouseButton::LEFT) return nullptr;
               if (button.value()->isDown && mouseEvent.value()->isInside()) {
                  setFocused(true);
                  if (at < end || at > length-end) {
                     nudge((at < end ? -1 : 1) * (theme->slider.reverse ? -1 : 1));
                     return this;
                  }
                  _is_dragging = true;
                  _publish_slider_val<EventSliderPressed>();
               } else if (!button.value()->isDown && _is_dragging) {
                  _is_dragging = false;
                  _publish_slider_val<EventSliderReleased>();
                  return this;
               }
            }
            if (_is_dragging && length > 2*end && (e.isEvent<InputEventMouseMotion>() || e.isEvent<InputEventMouseButton>())) {
               const float pct = std::clamp((at-end)/(length-2*end), 0.f, 1.f);
               setSliderPct(Fraction(theme->slider.reverse ? 1-pct : pct));
               return this;
            }
            return nullptr;
         }
         if (e.isEvent<InputEventMouseMotion>()){
            if (_is_dragging) {
               setFocused(true);
               // Calculate new grabber position based on mouse movement (1:1 tracking)
               // Then convert grabber position to slider value
               double newValue;
               switch (sliderType) {
                  case SliderType::VERTICAL: {
                     float newGrabberY = localPos.y - _dragOffset;
                     // Position is relative to track, not full slider
                     Vec2<double> grabberRange = {_track.y, _track.y + _track.height - _grabber.height};
                     newValue = _range.lerp(grabberRange.pct(newGrabberY));
                     sliderValue = _range.clamp(newValue);
                  }
                  break;
                  case SliderType::HORIZONTAL: {
                     float newGrabberX = localPos.x - _dragOffset;
                     // Position is relative to track, not full slider
                     Vec2<double> grabberRange = {_track.x, _track.x + _track.width - _grabber.width};
                     newValue = _range.lerp(grabberRange.pct(newGrabberX));
                     sliderValue = _range.clamp(newValue);
                  }
                  break;
               }
               _compute_appearance();
               _publish_slider_val<EventSliderValueChanged>();
               return this;
            }
         }

         if (e.isEvent<InputEventMouseButton>()) {
            auto &buttonEvent = e.toEvent<InputEventMouseButton>();
            if (mouseEvent.value()->isInside() && buttonEvent.isDown) {
               // Check nudge buttons first
               if (_btnNudge0.contains(localPos)) {
                  _cursorInNudge0 = true;
                  setSliderValue(sliderValue - _nudgeAmount);
                  return this;
               }
               if (_btnNudge1.contains(localPos)) {
                  _cursorInNudge1 = true;
                  setSliderValue(sliderValue + _nudgeAmount);
                  return this;
               }
               // Check grabber for dragging
               if (_grabber.contains(localPos)) {
                  _cursorInGrabber = true;
                  _is_dragging = true;
                  // Store offset from mouse to grabber position so grabber follows mouse 1:1
                  switch (sliderType) {
                  case SliderType::VERTICAL:
                     _dragOffset = localPos.y - _grabber.y;
                     break;
                  case SliderType::HORIZONTAL:
                     _dragOffset = localPos.x - _grabber.x;
                     break;
                  }
                  setFocused(true);
                  _publish_slider_val<EventSliderPressed>();
                  return this;
               }
            }
            if (!buttonEvent.isDown) {
               _cursorInGrabber = false;
               _cursorInNudge0 = false;
               _cursorInNudge1 = false;
               if (_is_dragging) {
                  _is_dragging = false;
                  setFocused(false);
                  _publish_slider_val<EventSliderReleased>();
                  return this;
               }
            }
         }
         return nullptr;
      }
      void render2D(RenderContext&) const override {
         //(the theme's own parts are a scroll bar's)
         if (theme->slider.appearance == Style::SliderLook::Appearance::SCROLLBAR && _renderThemeParts()) return;
         const auto& palette = getTheme().palette;
         const auto& metrics = getTheme().metrics;
         auto pill = [&](const Rect<float>& r, const ColorRGBA& color){
            //fully rounded ends
            drawRectangleRounded(r, 1.0, metrics.segments, color);
         };
         const auto& look = theme->slider;
         using Appearance = Style::SliderLook::Appearance;
         if (look.appearance != Appearance::SCROLLBAR) {
            const bool vertical = sliderType == SliderType::VERTICAL;
            const bool thumb = look.showGrabber.value_or(look.appearance == Appearance::SLIDER);
            const float length = vertical ? getHeight() : getWidth();
            const float breadth = vertical ? getWidth() : getHeight();
            const float end = look.showNudgeButtons.value_or(false) ? std::min(length/3, breadth) : 0;
            const float thickness = look.appearance == Appearance::SLIDER ? std::min(breadth,look.trackThickness) : breadth;
            const float span = length - 2*end;
            const float inset = (breadth-thickness)/2;
            const float pct = getSliderPct().get();
            auto box = [vertical](float x, float y, float w, float h){
               return vertical ? Rect<float>(y,x,h,w) : Rect<float>(x,y,w,h);
            };
            drawBar(box(end,inset,span,thickness), pct, look, palette.border, palette.accent, vertical);
            if (thumb) {
               const float size = std::min({look.grabberSize, breadth, span});
               const float pos = std::clamp(span*(look.reverse ? 1-pct : pct)-size/2, 0.f, span-size);
               drawRectangle(box(end+pos,(breadth-size)/2,size,size), isFocused() ? palette.accentHover : palette.text);
            }
            if (end > 0) for (int side : {-1,1}) {
               const float c = side < 0 ? end/2 : length-end/2;
               auto point = [&](float x,float y){return box(c+x*end, breadth/2+y*end,0,0).pos();};
               drawTriangle(point(.13f*side,0), point(-.12f*side,-.17f), point(-.12f*side,.17f), palette.text);
            }
            if (isFocused() && !_readOnly) theme->drawFocusRing(getSizeRect());
            return;
         }
         //the track between the nudge buttons
         pill(_track.embiggen(-2), palette.surface);
         //nudge buttons: a chevron, on a hover tint
         bool vertical = sliderType == SliderType::VERTICAL;
         auto chevron = [&](const Rect<float>& r, bool hovered, bool towardStart){
            if (hovered) pill(r.embiggen(-2), palette.hoverRow);
            auto c = r.center();
            float s = std::max(2.0f, std::min(r.width, r.height) * 0.15f);
            float d = towardStart ? -s / 2 : s / 2; //which way the point faces
            auto color = hovered ? palette.text : palette.textMuted;
            if (vertical) {
               drawLine({{c.x - s, c.y - d}, {c.x, c.y + d}}, 1.5, color);
               drawLine({{c.x, c.y + d}, {c.x + s, c.y - d}}, 1.5, color);
            } else {
               drawLine({{c.x - d, c.y - s}, {c.x + d, c.y}}, 1.5, color);
               drawLine({{c.x + d, c.y}, {c.x - d, c.y + s}}, 1.5, color);
            }
         };
         chevron(_btnNudge0, _cursorInNudge0, true);
         chevron(_btnNudge1, _cursorInNudge1, false);
         //the grabber
         auto grabberColor = _is_dragging ? palette.accent : _cursorInGrabber ? palette.textMuted : palette.borderStrong;
         pill(_grabber.embiggen(-3), grabberColor);
      }
      void _on_rect_changed() override {
         _compute_appearance();
      };
      /// draws the bar from the theme's parts; false when the theme doesn't draw them
      bool _renderThemeParts() const {
         const auto& theme = getTheme();
         bool vertical = sliderType == SliderType::VERTICAL;
         auto mouse = getLocalMousePos();
         Style::PartState bar;
         bar.disabled = !getIsEnabled();
         bar.ownerHot = isHovered() || _is_dragging;
         auto partState = [&](const Rect<float>& r, bool pressed){
            auto state = bar;
            state.hot = isHovered() && r.contains(mouse);
            state.pressed = pressed;
            return state;
         };
         if (!theme.drawPart(vertical ? Style::Part::ScrollTrackV : Style::Part::ScrollTrackH, bar, _track)) return false;
         theme.drawPart(vertical ? Style::Part::ScrollArrowUp : Style::Part::ScrollArrowLeft, partState(_btnNudge0, _cursorInNudge0), _btnNudge0);
         theme.drawPart(vertical ? Style::Part::ScrollArrowDown : Style::Part::ScrollArrowRight, partState(_btnNudge1, _cursorInNudge1), _btnNudge1);
         theme.drawPart(vertical ? Style::Part::ScrollThumbV : Style::Part::ScrollThumbH, partState(_grabber, _is_dragging), _grabber);
         return true;
      }
      void _process(float dt) override {}
   private:
      template <typename EventType>
      void _publish_slider_val(){
         auto event = EventType(this);
         event.value = getSliderValue();
         event.pct = Fraction(getSliderPct()).get();
         publish<EventType>(event);
      }
      void _compute_appearance(){
         // Calculate grabber size based on visible amount vs total range
         // ratio = visibleAmount / (range + visibleAmount)
         // This way, if visible == range, grabber takes ~50% of slider
         // If visible >> range, grabber approaches 100%
         // If visible << range, grabber approaches minimum size
         double totalRange = _range.y - _range.x;

         switch(sliderType){
            case SliderType::VERTICAL: {
               float btnSize = getRect().width; // square buttons
               // Nudge buttons at top and bottom
               _btnNudge0 = {0, 0, btnSize, btnSize};
               _btnNudge1 = {0, getHeight() - btnSize, btnSize, btnSize};
               // Track is the area between buttons
               _track = {0, btnSize, getRect().width, getHeight() - 2 * btnSize};

               _grabber.width = _track.width;
               if (_visibleAmount > 0 && totalRange > 0) {
                  double ratio = _visibleAmount / (totalRange + _visibleAmount);
                  float calculatedHeight = static_cast<float>(_track.height * ratio);
                  _grabber.height = std::max(_minGrabberSize(), calculatedHeight);
               } else {
                  _grabber.height = _track.height / 10; // default behavior
               }
               Vec2<double> adjustedRange = {0, _track.height - _grabber.height};
               _grabber.x = _track.x;
               _grabber.y = _track.y + adjustedRange.lerp(getSliderPct());
            }
            break;
            case SliderType::HORIZONTAL: {
               float btnSize = getRect().height; // square buttons
               // Nudge buttons at left and right
               _btnNudge0 = {0, 0, btnSize, btnSize};
               _btnNudge1 = {getWidth() - btnSize, 0, btnSize, btnSize};
               // Track is the area between buttons
               _track = {btnSize, 0, getWidth() - 2 * btnSize, getRect().height};

               _grabber.height = _track.height;
               if (_visibleAmount > 0 && totalRange > 0) {
                  const double ratio = _visibleAmount / (totalRange + _visibleAmount);
                  float calculatedWidth = static_cast<float>(_track.width * ratio);
                  _grabber.width = std::max(_minGrabberSize(), calculatedWidth);
               } else {
                  _grabber.width = _track.width / 10; // default behavior
               }
               Vec2<double> adjustedRange = {0, _track.width - _grabber.width};
               _grabber.x = _track.x + adjustedRange.lerp(getSliderPct());
               _grabber.y = _track.y;
            }
            break;
         }
      }

      float sliderValue = 0; //0 to 100
      float minSliderValue = 0;
      float maxSlidervalue = 100;
      double _visibleAmount = 0; // 0 means use default (fixed size grabber)
      float _minGrabberSize() const {return theme ? getTheme().metrics.minThumbSize : 20.0f;}
      SliderType sliderType;
      bool _cursorInGrabber = false;
      bool _cursorInNudge0 = false;
      bool _cursorInNudge1 = false;
      bool _readOnly = false;
      void _on_focus_lost() override {_is_dragging = false;}
      bool _is_dragging = false;
      float _dragOffset = 0; // offset from mouse to grabber position when drag starts
      Rect<float> _grabber = {0, 0, 0, 0};
      Rect<float> _btnNudge0 = {0, 0, 0, 0}; // left/up nudge button
      Rect<float> _btnNudge1 = {0, 0, 0, 0}; // right/down nudge button
      Rect<float> _track = {0, 0, 0, 0}; // area where grabber can move (between nudge buttons)
      double _nudgeAmount = 5.0; // how much to nudge per click (in slider value units)
      Vec2<float> _range = {0,0};
      friend class ScrollArea;
   };
}