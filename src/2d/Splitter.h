#pragma once
#include "Layout.h"
#include "Theme.h"

namespace ReyEngine{
   /// Two panes, side by side (HORIZONTAL) or one above the other (VERTICAL), with a bar between them dragged to share
   /// the space out: its first two widget children are the panes (any more are hidden). One pane keeps its size as the
   /// splitter's resized (the first, by default; the second for a dock on the right or at the bottom), and neither is
   /// made smaller than its least size (getMinSize) while the other has room to give.
   class Splitter : public Layout {
   public:
      REYENGINE_OBJECT(Splitter)
      /// the bar's moved (by dragging it): the kept pane's size now
      EVENT_ARGS(EventSplitMoved, 10712812863301, float split)
      , split(split)
      {}
         float split;
      };
      enum class Keep {FIRST, SECOND};
      explicit Splitter(LayoutDir direction = LayoutDir::HORIZONTAL): Layout(LayoutDir::NONE), _direction(direction){}
      [[nodiscard]] LayoutDir getDirection() const {return _direction;}
      /// which pane keeps its size, and the size it's to have (pixels, across the split: as wide as it can be, if
      /// there isn't room)
      void setKeep(Keep keep){_keep = keep; arrangeChildren();}
      [[nodiscard]] Keep getKeep() const {return _keep;}
      void setSplit(float size){_split = size; arrangeChildren();}
      [[nodiscard]] float getSplit() const {return _split;}
      /// the bar's thickness (pixels)
      void setBarWidth(float width){_barWidth = width; arrangeChildren();}
      [[nodiscard]] float getBarWidth() const {return _barWidth;}
      /// where the bar is (in the splitter's space)
      [[nodiscard]] Rect<float> getBarRect() const;
      /// the kept pane's size, as it's to be in a splitter so long across: what's asked, but each pane at least its least
      /// (the first's, if there isn't room for both), and nothing past the length
      [[nodiscard]] static float fitSplit(float length, float barWidth, float asked, float leastKept, float leastOther);
      void render2D(RenderContext&) const override;
   protected:
      Handled _unhandled_input(const InputEvent&) override;
      void arrangeChildren() override;
      void _on_child_added_to_tree(TypeNode*) override;
      void _on_mouse_exit() override;
   private:
      [[nodiscard]] float length() const;
      [[nodiscard]] float along(const Pos<float>& p) const;
      const LayoutDir _direction;
      Keep _keep = Keep::FIRST;
      float _split = 250;
      float _barWidth = 6;
      bool _dragging = false, _overBar = false;
      float _grab = 0; //(where in the bar it was taken hold of)
   };
   class HSplitter : public Splitter{public: REYENGINE_OBJECT(HSplitter) HSplitter(): Splitter(LayoutDir::HORIZONTAL){}};
   class VSplitter : public Splitter{public: REYENGINE_OBJECT(VSplitter) VSplitter(): Splitter(LayoutDir::VERTICAL){}};
}
