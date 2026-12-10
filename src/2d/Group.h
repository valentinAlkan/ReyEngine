#pragma once
#include "Widget.h"

namespace ReyEngine {
   class Group : public Layout {
   public:
      REYENGINE_OBJECT(Group)
      Group(const std::string& groupName="")
      : Layout(LayoutDir::VERTICAL)
      , _groupName(groupName)
      {
      }
      void _init() override {
         if (_groupName.empty()) _groupName = getName();
      }
      void render2D(RenderContext&) const override {
         const auto& palette = theme->palette;
         if (theme->hasPart(Style::Part::GroupBox)) {
            //the theme's whole frame, top edge level with the title's middle, clipped away around the title
            Style::PartState state;
            state.disabled = !getIsEnabled();
            auto titleSize = measureText(_groupName, theme->font);
            Rect<float> title = {_textPos.x - 2, 0, titleSize.x + 4, titleSize.y};
            Rect<float> frame = {_frameRect.x, _frameRect.y, _frameRect.width, _frameRect.height};
            const auto transform = getGlobalTransform();
            const Rect<float> around[] = {
               {0, 0, title.x, getHeight()},                                      //left of the title
               {title.x + title.width, 0, getWidth() - title.x - title.width, getHeight()}, //right of it
               {title.x, title.height, title.width, getHeight() - title.height},  //below it
            };
            for (const auto& clip : around) {
               if (clip.width <= 0 || clip.height <= 0) continue;
               ScopeScissor scissor(transform, clip);
               theme->drawPart(Style::Part::GroupBox, state, frame);
            }
            drawText(_groupName, _textPos, theme->font, theme->partTextColor(Style::Part::GroupBox, state), theme->font->size, theme->font->spacing);
            return;
         }
         drawLine(_frameRect.left(), 1.0, palette.border);
         drawLine(_frameRect.right(), 1.0, palette.border);
         drawLine(_frameRect.bottom(), 1.0, palette.border);
         drawLine(_leftStub, 1.0, palette.border);
         drawLine(_rightStub, 1.0, palette.border);
         drawText(_groupName, _textPos, theme->font, palette.textMuted, theme->font->size, theme->font->spacing);
      }
      void setGroupName(const std::string& groupName){_groupName = groupName;}
      [[nodiscard]] std::string getGroupName() const {return _groupName;}
      void _on_rect_changed() override {
         static constexpr float STUB_OFFSET = 15;
         auto textHeight = measureText(_groupName, theme->font).y;
         _frameRect = getSizeRect().embiggen(-4);
         _frameRect = _frameRect.splitAtVPos(textHeight - textHeight * .5 ).second;
         _leftStub = _frameRect.top().shorten(_frameRect.width - STUB_OFFSET);
         _textPos = Pos<float>(20, 0);
         _rightStub = _frameRect.top().reverse().shorten(STUB_OFFSET * 2 + measureText(_groupName, theme->font).x);
         auto layoutLine = measureText(_groupName, theme->font).y;
         _layoutArea = getSizeRect().splitAtVPos(layoutLine).second.embiggen(-_extraMargin);
         arrangeChildren();
      }
   protected:
      float _extraMargin = 10;
      std::string _groupName;
      Rect<float> _groupRect; //the rect that contains all children
      Rect<float> _frameRect; //the visual frame detail
      Line<float> _leftStub;
      Line<float> _rightStub;
      Pos<float> _textPos;
   };
}