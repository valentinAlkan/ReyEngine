// Where widgets are on a canvas whose camera is panned, zoomed or turned: where they're reported is where they're drawn,
// and the mouse there is found at the same place in them. In a hidden window (a canvas's theme needs a font's texture);
// skipped with nowhere to open one.
#include "UnitTest.h"
#include "Canvas.h"

using namespace ReyEngine;

int main(){
   SetTraceLogLevel(LOG_WARNING);
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(64, 64, "canvas camera test");
   if (!IsWindowReady()) return 77;
   auto [canvas, canvasNode] = make_node<Canvas>("canvas");
   auto child = make_child<Widget>(canvas, "child");
   auto nested = make_child<Widget>(child, "nested");
   auto fixed = make_child<Widget>(canvas, "fixed");
   child->setRect(Rect<float>(100, 50, 40, 40));
   nested->setRect(Rect<float>(10, 5, 10, 10));
   fixed->setRect(Rect<float>(100, 50, 40, 40));
   canvas->moveToBackground(child.get());
   canvas->moveToForeground(fixed.get());

   const auto near = [](const Vec2<float>& a, const Vec2<float>& b){return UnitTest::near(a.x, b.x, 0.01f) && UnitTest::near(a.y, b.y, 0.01f);};
   const Pos<float> in(3, 4); //a point in each widget
   struct View {float zoom; Vector2 target; Vector2 offset; float rotation;};
   for (const View& view : {View{1, {0, 0}, {0, 0}, 0}, View{1, {30, 20}, {0, 0}, 0}, View{2, {0, 0}, {0, 0}, 0},
                            View{0.5f, {30, 20}, {8, 9}, 0}, View{1, {0, 0}, {0, 0}, 90}, View{3, {30, 20}, {8, 9}, 30}}) {
      auto& camera = canvas->getCamera();
      camera.zoom = view.zoom;
      camera.target = view.target;
      camera.offset = view.offset;
      camera.rotation = view.rotation;
      const auto check = [&](Widget& widget, const Pos<float>& drawn){
         CHECK(near(widget.toCanvasSpace(in).get(), drawn));
         CHECK(near(widget.toWindowSpace(in).get(), drawn));
         CHECK(near(widget.getWindowTransform().inverse().transform(drawn), in)); //(as getLocalMousePos)
      };
      check(*child, canvas->toForegroundPos(Pos<float>(103, 54)));
      check(*nested, canvas->toForegroundPos(Pos<float>(113, 59)));
      check(*fixed, {103, 54}); //the camera doesn't move the foreground
   }
   return UnitTest::result();
}
