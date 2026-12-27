// What a canvas draws through its camera, and a click there: plain, clipped, modal and focused widgets, in either layer,
// and canvases inside canvases, the camera panned, zoomed or turned. Each is drawn, every pixel of the canvas's texture
// checked, then clicked. Then clip regions by themselves, turned any way and nested.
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
      using Canvas::readRenderTarget;
      void draw() {
         auto context = createRenderContext();
         renderProcess(context);
      }
   };

   //how far inside a rectangle a point is (outside: less than 0)
   float depthIn(const Rect<float>& r, const Vector2& p) {
      return std::min({p.x - r.x, r.x + r.width - p.x, p.y - r.y, r.y + r.height - p.y});
   }

   // How many pixels of a target are wrong: red where they shouldn't be, or not where they should. depth says how far
   // inside what's meant to be red a place on it is, in its pixels; one within margin of an edge may be either.
   int wrongPixels(const RenderTarget& target, float margin, const std::function<float(Vector2)>& depth) {
      Image image = LoadImageFromTexture(target.getTexture());
      ImageFlipVertical(&image);
      const float scale = target.getRenderScale();
      const auto* pixels = (const Color*)image.data; //(a target is RGBA, 8 bits each)
      int wrong = 0, meant = 0;
      for (int y = 0; y < image.height; y++) {
         for (int x = 0; x < image.width; x++) {
            const Color c = pixels[y * image.width + x];
            const bool red = c.r > 240 && c.g < 20 && c.b < 20;
            const float in = depth({(x + 0.5f) / scale, (y + 0.5f) / scale});
            if (in > margin) meant++;
            if (std::abs(in) > margin && red != (in > 0)) wrong++;
         }
      }
      UnloadImage(image);
      return meant ? wrong : -1; //(nothing to see would pass for anything)
   }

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
   const Camera2D views[] = {
      {{20, 10}, {5, 4}, 0, 1}, {{20, 10}, {5, 4}, 0, 2}, {{20, 10}, {5, 4}, 0, 0.5f},
      {{200, 200}, {5, 4}, 30, 1}, {{200, 200}, {5, 4}, 45, 2}, {{200, 200}, {5, 4}, 90, 1}, {{200, 200}, {5, 4}, -120, 1.5f},
      {{200, 200}, {5, 4}, 180, 1}, {{200, 200}, {5, 4}, 200, 0.5f},
   };
   for (const float density : {1.f, 2.f}) { //supersampled too
   RenderTarget::setDefaultRenderScale(density);
   for (const Case& c : cases) {
      for (const bool foreground : {false, true}) {
         for (const Camera2D& camera : views) {
            auto [page, node] = make_node<Page>("page");
            page->setTheme(std::make_shared<Theme>());
            page->__initIfNeeded();
            page->setRect(Rect<float>(0, 0, 400, 400));
            page->getCamera() = camera;
            auto block = c.make(page, [&, page = page](Widget* w){foreground ? page->moveToForeground(w) : page->moveToBackground(w);});
            block->painted = true;

            //the camera doesn't move the foreground
            const Camera2D seen = foreground ? Camera2D{{0, 0}, {0, 0}, 0, 1} : camera;
            page->draw();
            //(a canvas in a canvas is a picture, its edges a pixel of its own out at most)
            const Matrix toPage = MatrixInvert(GetCameraMatrix2D(seen));
            const int wrong = wrongPixels(page->readRenderTarget(), std::max(1.f, seen.zoom), [&](Vector2 p){
               return depthIn(PLACE, Vector2Transform(p, toPage)) * seen.zoom;
            });
            const bool drawn = wrong == 0;
            CHECK(drawn);

            bool clicked = true;
            if (c.clicked) {
               InputEventMouseButton press(page.get(), Pos<float>(GetWorldToScreen2D({PLACE.x + 12, PLACE.y + 6}, seen)), InputInterface::MouseButton::LEFT, true, false);
               page->processInput(InputEvent(press));
               clicked = block->clickedAt && close(block->clickedAt->x, 12) && close(block->clickedAt->y, 6);
               CHECK(clicked);
            }
            if (!drawn || !clicked) std::printf("  %s, %s, zoom %g, turned %g, density %g: %d pixels wrong %s\n", c.name, foreground ? "foreground" : "background", camera.zoom, camera.rotation, density, wrong, clicked ? "" : "clicked wrong");
         }
      }
   }
   }

   {  // clip regions by themselves: up to three at once, each turned (some a quarter turn, some not at all, some mirrored),
      // clip to just where they overlap; and once the inner ones end, the outer ones clip as they did
      struct Clip {Rect<float> rect; Transform2D xform; Matrix inverse;};
      uint32_t seed = 12345;
      const auto random = [&](float low, float high){
         seed = seed * 1664525u + 1013904223u;
         return low + (high - low) * (float)(seed >> 16) / 65535.f;
      };
      int turned = 0;
      for (const float density : {1.f, 2.f}) {
         RenderTarget::setDefaultRenderScale(density);
         RenderTarget target({200, 200});
         RenderTarget other({50, 50});
         for (int round = 0; round < 60; round++) {
            std::vector<Clip> clips;
            for (int i = 0; i < 1 + round % 3; i++) {
               const float angle = round % 5 == 0 ? 90.f * (float)(int)random(0, 4) : i == round % 4 ? 0 : random(-180, 180);
               if (std::fmod(angle, 90.f) != 0) turned++;
               const float wide = random(60, 160), high = random(60, 160);
               Matrix m = MatrixScale(random(0, 1) < 0.3f ? -1.f : 1.f, random(0.8f, 1.2f), 1);
               m = MatrixMultiply(m, MatrixRotateZ(angle * DEG2RAD));
               m = MatrixMultiply(m, MatrixTranslate(random(80, 120), random(80, 120), 0));
               clips.push_back({{-wide / 2, -high / 2, wide, high}, Transform2D(m), MatrixInvert(m)});
            }
            const auto depth = [&](size_t count, Vector2 p){
               float in = 1000;
               for (size_t i = 0; i < count; i++) {
                  in = std::min(in, depthIn(clips[i].rect, Vector2Transform(p, clips[i].inverse)));
               }
               return in;
            };
            const Rect<float> everywhere(-10, -10, 300, 300);
            const ColorRGBA red(255, 0, 0, 255), blue(0, 0, 255, 255);
            {  // all of them; another target drawn to meanwhile isn't clipped, and doesn't lose this one's
               {
                  RenderContext context(target);
                  ClearBackground(BLACK);
                  std::vector<std::unique_ptr<ScopeScissor>> live;
                  for (const auto& clip : clips) live.push_back(std::make_unique<ScopeScissor>(CanvasSpace<Transform2D>(clip.xform), clip.rect));
                  {
                     auto frozen = context.freeze();
                     RenderContext inner(other);
                     ClearBackground(BLACK);
                     drawRectangle(everywhere, red);
                  }
                  drawRectangle(everywhere, red);
                  while (!live.empty()) live.pop_back(); //innermost first
               }
               CHECK(wrongPixels(target, 1, [&](Vector2 p){return depth(clips.size(), p);}) == 0);
               CHECK(wrongPixels(other, 1, [&](Vector2){return 10.f;}) == 0);
            }
            {  // the outermost, once the ones in it have ended
               {
                  RenderContext context(target);
                  ClearBackground(BLACK);
                  ScopeScissor outer(CanvasSpace<Transform2D>(clips[0].xform), clips[0].rect);
                  {
                     std::vector<std::unique_ptr<ScopeScissor>> live;
                     for (size_t i = 1; i < clips.size(); i++) live.push_back(std::make_unique<ScopeScissor>(CanvasSpace<Transform2D>(clips[i].xform), clips[i].rect));
                     drawRectangle(everywhere, blue);
                     while (!live.empty()) live.pop_back();
                  }
                  drawRectangle(everywhere, red);
               }
               CHECK(wrongPixels(target, 1, [&](Vector2 p){return depth(1, p);}) == 0);
            }
            {  // and nothing's clipped once they've all ended
               {
                  RenderContext context(target);
                  ClearBackground(BLACK);
                  {ScopeScissor clip(CanvasSpace<Transform2D>(clips[0].xform), clips[0].rect);}
                  drawRectangle(everywhere, red);
               }
               CHECK(wrongPixels(target, 1, [&](Vector2){return 10.f;}) == 0);
            }
         }
      }
      CHECK(turned > 50);

      // apart, whichever is turned: nothing's drawn
      RenderTarget target({200, 200});
      for (const float angle : {0.f, 45.f}) {
         {
            RenderContext context(target);
            ClearBackground(Color{255, 0, 0, 255});
            const Matrix m = MatrixMultiply(MatrixRotateZ(angle * DEG2RAD), MatrixTranslate(50, 50, 0));
            ScopeScissor one(CanvasSpace<Transform2D>(Transform2D(m)), Rect<float>(-20, -20, 40, 40));
            ScopeScissor two(Rect<float>(120, 120, 40, 40));
            drawRectangle(Rect<float>(0, 0, 200, 200), ColorRGBA(0, 0, 255, 255));
         }
         CHECK(wrongPixels(target, 0, [](Vector2){return 1000.f;}) == 0);
      }
   }
   {  // a transform for a scope: what's drawn in it is moved, and what's drawn after isn't
      RenderTarget target({100, 100});
      {
         RenderContext context(target);
         ClearBackground(Color{0, 0, 0, 255});
         {
            auto moved = context.scopeTransform(Transform2D(MatrixTranslate(50, 0, 0)));
            CHECK(!context.empty());
            drawRectangle(Rect<float>(0, 0, 20, 100), ColorRGBA(255, 0, 0, 255));
         }
         CHECK(context.empty());
         drawRectangle(Rect<float>(70, 0, 20, 100), ColorRGBA(255, 0, 0, 255));
      }
      CHECK(wrongPixels(target, 1, [](Vector2 p){return depthIn({50, 0, 40, 100}, p);}) == 0);
   }
   return UnitTest::result();
}
