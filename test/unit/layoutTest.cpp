// Where nested widgets are on their canvas; and a layout's ratios stay with their children as others are removed and added. On a canvas in a hidden window (its theme needs a
// font's texture); skipped with nowhere to open one.
#include "UnitTest.h"
#include "Canvas.h"
#include "Layout.h"

using namespace ReyEngine;

int main(){
   SetTraceLogLevel(LOG_WARNING);
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(64, 64, "layout test");
   if (!IsWindowReady()) return 77;
   auto [canvas, canvasNode] = make_node<Canvas>("canvas");
   {  // each widget's place is in its parent's, however deep
      auto outer = make_child<Widget>(canvas, "outer");
      auto middle = make_child<Widget>(outer, "middle");
      auto inner = make_child<Widget>(middle, "inner");
      outer->setRect(Rect<float>(100, 200, 500, 500));
      middle->setRect(Rect<float>(10, 20, 300, 300));
      inner->setRect(Rect<float>(1, 2, 30, 40));
      const auto near = [](const Pos<float>& p, float x, float y){return UnitTest::near(p.x, x) && UnitTest::near(p.y, y);};
      CHECK(near(outer->toCanvasSpace({5, 6}).get(), 105, 206));
      CHECK(near(middle->toCanvasSpace({5, 6}).get(), 115, 226));
      CHECK(near(inner->toCanvasSpace({5, 6}).get(), 116, 228));
      const Rect<float> r = inner->toCanvasRect().get();
      CHECK(near(r.pos(), 111, 222) && r.width == 30 && r.height == 40);
   }
   auto layout = make_child<Layout>(canvas, "layout", Layout::LayoutDir::HORIZONTAL);
   layout->getTheme().layoutMargin = 0; //(so widths are the ratios' alone)
   auto a = make_child<Widget>(layout, "a");
   auto b = make_child<Widget>(layout, "b");
   auto c = make_child<Widget>(layout, "c");
   layout->layoutRatios = {1, 2, 7};
   layout->setRect(Rect<float>(0, 0, 1000, 50));
   CHECK(a->getWidth() == 100 && b->getWidth() == 200 && c->getWidth() == 700);
   {
      auto removed = layout->getNode()->removeChild("a");
      CHECK((layout->layoutRatios == std::vector<float>{2, 7}));
   }
   layout->setRect(Rect<float>(0, 0, 900, 50));
   CHECK(b->getWidth() == 200 && c->getWidth() == 700);
   CHECK(b->getPos().x == 0 && c->getPos().x == 200);
   auto d = make_child<Widget>(layout, "d");
   CHECK((layout->layoutRatios == std::vector<float>{2, 7, 1}));
   return UnitTest::result();
}
