// What a canvas draws through its camera, and a click there: plain, clipped, modal and focused widgets, in either layer,
// and canvases inside canvases. Each is drawn, found by its color in the canvas's texture, then clicked at its middle.
// In a hidden window; skipped with nowhere to open one.
#include "UnitTest.h"
#include "Canvas.h"
#include <functional>

using namespace ReyEngine;

namespace {
   struct Block : Widget {
      REYENGINE_OBJECT(Block)
      bool painted = false;
      bool clipsItself = false;
      bool clipsChildren = false;
      std::optional<Pos<float>> clickedAt;
      std::optional<Rect<R_FLOAT>> getChildClipRect() const override {
         if (clipsChildren) return getSizeRect();
         return std::nullopt;
      }
      void render2D(RenderContext&) const override {
         std::optional<ScopeScissor> clip;
         if (clipsItself) clip.emplace(getRenderTransform(), getSizeRect());
         if (painted) drawRectangle(getSizeRect(), ColorRGBA(255, 0, 0, 255));
      }
      Handled _unhandled_input(const InputEvent& e) override {
         auto mouse = e.isMouse();
         if (!mouse || (!mouse.value()->isInside() && !isModal())) return nullptr;
         clickedAt = mouse.value()->getLocalPos();
         return this;
      }
   };

   struct Page : Canvas {
      REYENGINE_OBJECT(Page)
      //where there's red once it's drawn, in its own coordinates
      std::optional<Rect<float>> drawnRed() {
         {
            auto context = createRenderContext();
            renderProcess(context);
         }
         Image image = LoadImageFromTexture(readRenderTarget().getTexture());
         ImageFlipVertical(&image);
         int left = image.width, top = image.height, right = -1, bottom = -1;
         for (int y = 0; y < image.height; y++) {
            for (int x = 0; x < image.width; x++) {
               const Color c = GetImageColor(image, x, y);
               if (c.r < 240 || c.g > 20 || c.b > 20) continue;
               left = std::min(left, x);
               top = std::min(top, y);
               right = std::max(right, x + 1);
               bottom = std::max(bottom, y + 1);
            }
         }
         const float scale = (float)image.width / getWidth();
         UnloadImage(image);
         if (right < 0) return std::nullopt;
         return Rect<float>(left / scale, top / scale, (right - left) / scale, (bottom - top) / scale);
      }
   };

   using PagePtr = std::shared_ptr<Page>;
   using BlockPtr = std::shared_ptr<Block>;
   const Rect<float> PLACE(50, 30, 40, 20); //where each case's block is on the page, before the camera

   PagePtr addPage(auto& parent, const Rect<float>& rect) {
      auto page = make_child<Page>(parent, "page");
      page->setRect(rect);
      page->getCamera() = {{0, 0}, {0, 0}, 0, 1};
      return page;
   }
}

int main(){
   SetTraceLogLevel(LOG_WARNING);
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(64, 64, "canvas draw test");
   if (!IsWindowReady()) return 77;

   struct Case {
      const char* name;
      std::function<BlockPtr(PagePtr&, const std::function<void(Widget*)>& layer)> make;
      bool clicked = true;
   };
   const auto add = [](auto& parent, const Rect<float>& rect){
      static int made = 0;
      auto block = make_child<Block>(parent, "block" + std::to_string(made++));
      block->setRect(rect);
      return block;
   };
   const Case cases[] = {
      {"plain", [&](PagePtr& page, auto& layer){
         auto block = add(page, PLACE);
         layer(block.get());
         return block;
      }},
      {"clipping itself", [&](PagePtr& page, auto& layer){
         auto block = add(page, PLACE);
         layer(block.get());
         block->clipsItself = true;
         return block;
      }},
      {"cut to what it's in", [&](PagePtr& page, auto& layer){
         auto area = add(page, PLACE);
         layer(area.get());
         area->clipsChildren = true;
         return add(area, {-20, -20, 200, 200});
      }, false},
      {"modal", [&](PagePtr& page, auto& layer){
         auto block = add(page, PLACE);
         layer(block.get());
         block->setModal(true);
         return block;
      }},
      {"modal, nested, clipping itself", [&](PagePtr& page, auto& layer){
         auto panel = add(page, {40, 20, 100, 100});
         layer(panel.get());
         auto block = add(panel, {10, 10, 40, 20});
         block->clipsItself = true;
         block->setModal(true);
         return block;
      }},
      {"focused, nested", [&](PagePtr& page, auto& layer){
         auto panel = add(page, {40, 20, 100, 100});
         layer(panel.get());
         auto block = add(panel, {10, 10, 40, 20});
         block->setFocused(true);
         return block;
      }},
      {"in a canvas in it", [&](PagePtr& page, auto& layer){
         auto inner = addPage(page, {40, 20, 100, 100});
         layer(inner.get());
         return add(inner, {10, 10, 40, 20});
      }},
      {"in a canvas in a panel, after another widget", [&](PagePtr& page, auto& layer){
         auto before = add(page, {150, 150, 5, 5});
         page->moveToBackground(before.get());
         auto panel = add(page, {30, 10, 120, 120});
         layer(panel.get());
         add(panel, {0, 0, 5, 5});
         auto inner = addPage(panel, {10, 10, 100, 100});
         return add(inner, {10, 10, 40, 20});
      }},
      {"after a canvas", [&](PagePtr& page, auto& layer){
         auto inner = addPage(page, {150, 150, 20, 20});
         layer(inner.get());
         auto block = add(page, PLACE);
         layer(block.get());
         return block;
      }},
      {"clipping itself in a canvas in a clipping panel", [&](PagePtr& page, auto& layer){
         auto area = add(page, {45, 25, 60, 60});
         layer(area.get());
         area->clipsChildren = true;
         auto inner = addPage(area, {5, 5, 50, 50});
         auto block = add(inner, {0, 0, 40, 20});
         block->clipsItself = true;
         return block;
      }},
      {"in a canvas in a clipping panel, after one that clips", [&](PagePtr& page, auto& layer){
         auto area = add(page, {45, 25, 60, 60});
         layer(area.get());
         area->clipsChildren = true;
         auto inner = addPage(area, {5, 5, 50, 50});
         add(inner, {45, 45, 5, 5})->clipsItself = true;
         return add(inner, {0, 0, 40, 20});
      }},
   };

   const auto close = [](float a, float b){return std::abs(a - b) <= 1;};
   for (const Case& c : cases) {
      for (const bool foreground : {false, true}) {
         for (const float zoom : {1.f, 2.f, 0.5f}) {
            auto [page, node] = make_node<Page>("page");
            page->setTheme(std::make_shared<Theme>());
            page->__initIfNeeded();
            page->setRect(Rect<float>(0, 0, 400, 400));
            page->getCamera() = {{20, 10}, {5, 4}, 0, zoom};
            auto block = c.make(page, [&, page = page](Widget* w){foreground ? page->moveToForeground(w) : page->moveToBackground(w);});
            block->painted = true;

            const Pos<float> at = foreground ? PLACE.pos() : Pos<float>((PLACE.x - 5) * zoom + 20, (PLACE.y - 4) * zoom + 10);
            const float scale = foreground ? 1 : zoom;
            const auto red = page->drawnRed();
            const bool drawn = red && close(red->x, at.x) && close(red->y, at.y)
                            && close(red->width, PLACE.width * scale) && close(red->height, PLACE.height * scale);
            CHECK(drawn);

            bool clicked = true;
            if (c.clicked) {
               InputEventMouseButton press(page.get(), at + Pos<float>(20 * scale, 10 * scale), InputInterface::MouseButton::LEFT, true, false);
               page->processInput(InputEvent(press));
               clicked = block->clickedAt && close(block->clickedAt->x, 20) && close(block->clickedAt->y, 10);
               CHECK(clicked);
            }
            if (!drawn || !clicked) std::printf("  %s, %s, zoom %g: %s %s\n", c.name, foreground ? "foreground" : "background", zoom, drawn ? "" : "drawn wrong", clicked ? "" : "clicked wrong");
         }
      }
   }
   return UnitTest::result();
}
