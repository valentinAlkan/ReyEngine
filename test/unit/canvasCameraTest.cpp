// Where widgets are on a canvas whose camera is panned, zoomed or turned: where they're reported is where they're drawn,
// and the mouse there is found at the same place in them. In a hidden window (a canvas's theme needs a font's texture);
// skipped with nowhere to open one.
#include "UnitTest.h"
#include "Canvas.h"
#include "../TestHarness.h"

using namespace ReyEngine;

namespace {
   //takes the mouse when it's over it (or whatever it does, while modal), and keeps where it was
   struct Clicked : Widget {
      REYENGINE_OBJECT(Clicked)
      Handled _unhandled_input(const InputEvent& e) override {
         auto mouse = e.isMouse();
         if (!mouse || (!mouse.value()->isInside() && !isModal())) return nullptr;
         at = mouse.value()->getLocalPos();
         return this;
      }
      std::optional<Pos<float>> at;
   };
}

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

   {  // a click where a widget's drawn is found there in it: in either layer, nested, focused and modal
      auto& camera = canvas->getCamera();
      camera = {{8, 9}, {30, 20}, 0, 2};
      canvas->setRect(Rect<float>(0, 0, 400, 400));
      child->setVisible(false);
      fixed->setVisible(false);
      auto panel = make_child<Widget>(canvas, "panel");
      auto button = make_child<Clicked>(panel, "button");
      auto direct = make_child<Clicked>(canvas, "direct");
      panel->setRect(Rect<float>(40, 30, 150, 60));
      button->setRect(Rect<float>(10, 5, 100, 50));
      direct->setRect(Rect<float>(40, 100, 100, 50));
      const auto click = [&](Clicked& widget){
         const Pos<float> to = widget.toCanvasSpace({40, 30}).get();
         widget.at.reset();
         InputEventMouseButton press(canvas.get(), to, InputInterface::MouseButton::LEFT, true, false);
         canvas->processInput(InputEvent(press));
         return widget.at && near(*widget.at, {40, 30});
      };
      for (const bool foreground : {false, true}) {
         for (Widget* w : {(Widget*)panel.get(), (Widget*)direct.get()}) {
            if (foreground) canvas->moveToForeground(w);
            else canvas->moveToBackground(w);
         }
         for (Clicked* w : {button.get(), direct.get()}) {
            CHECK(click(*w));
            w->setFocused(true);
            CHECK(click(*w));
            w->setFocused(false);
            w->setModal(true);
            CHECK(click(*w));
            w->setModal(false);
            const float zoom = foreground ? 1 : 2;
            CHECK(near(TestHarness::windowSize(*w), {100 * zoom, 50 * zoom}));
            CHECK(near(TestHarness::windowCenter(*w), w->toWindowSpace({50, 25}).get()));
         }
         // and the canvas's own point to a child's
         const auto inDirect = canvas->toChildPos(direct.get(), direct->toCanvasSpace({7, 8}).get());
         CHECK(inDirect && near(*inDirect, {7, 8}));
      }
      CHECK(!canvas->toChildPos(button.get(), {0, 0})); //(not a child of the canvas's own)
   }
   return UnitTest::result();
}
