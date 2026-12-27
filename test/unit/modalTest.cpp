// Modality and focus on a canvas: given up, nested, hidden and removed. In a hidden window (a canvas's theme needs a
// font's texture); skipped with nowhere to open one.
#include "UnitTest.h"
#include "Canvas.h"

using namespace ReyEngine;

namespace {
   constexpr int SKIPPED = 77;
   struct TestWidget : Widget {
      REYENGINE_OBJECT(TestWidget)
      void render2D(RenderContext&) const override {}
   };
}

int main(){
   SetTraceLogLevel(LOG_WARNING);
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(64, 64, "modal test");
   if (!IsWindowReady()) return SKIPPED;
   auto [canvas, canvasNode] = make_node<Canvas>("canvas");
   auto a = make_child<TestWidget>(canvas, "a");
   auto b = make_child<TestWidget>(canvas, "b");
   auto inner = make_child<TestWidget>(a, "inner");

   // nested: closing one gives modality back to the one before
   a->setModal(true);
   b->setModal(true);
   CHECK(b->isModal());
   b->setModal(false);
   CHECK(a->isModal());
   // closing the one underneath leaves the one over it, and nothing to go back to
   b->setModal(true);
   a->setModal(false);
   CHECK(b->isModal());
   b->setModal(false);
   CHECK(!canvas->getModal());

   // hidden: given up; and never given back to one that's hidden
   a->setModal(true);
   a->setVisible(false);
   CHECK(!canvas->getModal());
   a->setVisible(true);
   inner->setModal(true);
   b->setModal(true);
   a->setVisible(false);
   b->setModal(false);
   CHECK(!canvas->getModal());
   a->setVisible(true);

   // the parent of the modal one hidden (it used to loop for ever)
   inner->setModal(true);
   a->setVisible(false);
   CHECK(!canvas->getModal());
   a->setVisible(true);

   // focus given up isn't given back to what had it before
   a->setFocused(true);
   b->setFocused(true);
   b->setFocused(false);
   CHECK(!canvas->getFocus());
   // and removing one widget leaves another's focus alone
   a->setFocused(true);
   {
      auto removed = canvas->getNode()->removeChild("b");
      CHECK(a->isFocused());
   }

   // removed, itself or what it's in, while modal: the canvas forgets it (it used to keep, and draw, what was freed)
   auto c = make_child<TestWidget>(canvas, "c");
   c->setModal(true);
   inner->setModal(true);
   {
      auto removed = canvas->getNode()->removeChild("a");
      CHECK(c->isModal());
      CHECK(!canvas->getFocus());
   }
   {
      auto removed = canvas->getNode()->removeChild("c");
      CHECK(!canvas->getModal());
   }
   return UnitTest::result();
}
