// Blend3D::DECAL drawn for real, in a hidden window (skipped with nowhere to open one): flat things at one height, each
// over those drawn before it with none showing through; hidden by what's in front; hiding what's see-through under them.
#include <cmath>
#include <functional>
#include <tuple>
#include <vector>
#include "ReyEngine3D.h"
#include "Application.h"
#include "Window.h"
#include "Canvas3D.h"
#include "MeshInstance3D.h"
#include "UnitTest.h"

using namespace ReyEngine;

namespace {
   constexpr int SKIPPED = 77;
   /// flat fans lying at a height, drawn one after another
   class Flats : public Node3D {
   public:
      REYENGINE_OBJECT(Flats)
      struct Fan {float x, z, radius, turn; ColorRGBA color;};
      explicit Flats(float height = 0, Blend3D blend = Blend3D::DECAL): _height(height) {setBlend(blend);}
      std::vector<Fan> fans;
   protected:
      void render3D(RenderContext3D& context) const override {
         for (const Fan& f : fans) {
            auto batch = context.beginTriangles({.cullBackFaces = false});
            auto edge = [&](int i){return Vec3<float>(f.x + f.radius * std::cos(f.turn + i * 0.7853982f), _height, f.z + f.radius * std::sin(f.turn + i * 0.7853982f));};
            for (int i = 0; i < 8; i++) {
               batch.add({{f.x, _height, f.z}, f.color});
               batch.add({edge(i), f.color});
               batch.add({edge(i + 1), f.color});
            }
         }
      }
   private:
      float _height;
   };

   const ColorRGBA RED_(255, 0, 0, 255), GREEN_(0, 255, 0, 255), BLUE_(0, 0, 255, 255), WHITE_(255, 255, 255, 255), GRAY_(90, 90, 90, 255);
   using Picture = std::vector<Color>;
   /// the scene, its picture there to be read
   class Scene : public Canvas3D {
   public:
      REYENGINE_OBJECT(Scene)
      using Canvas::readRenderTarget;
   };
   Picture pictureOf(const Scene& canvas) {
      Image image = LoadImageFromTexture(canvas.readRenderTarget().getTexture());
      Color* pixels = LoadImageColors(image);
      Picture out(pixels, pixels + (size_t)image.width * image.height);
      UnloadImageColors(pixels);
      UnloadImage(image);
      return out;
   }
   bool is(const Color& c, const ColorRGBA& of) {return c.r == of.r && c.g == of.g && c.b == of.b;}
   size_t count(const Picture& p, const ColorRGBA& of) {
      size_t n = 0;
      for (const Color& c : p) n += is(c, of);
      return n;
   }
   /// how many of one picture's pixels of a colour aren't in another
   size_t lost(const Picture& from, const Picture& to, const ColorRGBA& color) {
      size_t n = 0;
      for (size_t i = 0; i < from.size(); i++) n += is(from[i], color) && !is(to[i], color);
      return n;
   }

   /// the scenes one after another: each set up, and its picture taken once it's been drawn
   class Stages : public Widget {
   public:
      REYENGINE_OBJECT(Stages)
      std::vector<std::function<void()>> scenes;
      std::vector<Picture> pictures;
      Window* window = nullptr;
      const Scene* canvas = nullptr;
   protected:
      void _init() override {setProcess(true);}
      void _process(float) override {
         const int scene = _frame / 4, at = _frame % 4;
         _frame++;
         if (scene >= (int)scenes.size()) {window->close(); return;}
         if (at == 0) scenes[scene]();
         if (at == 3) pictures.push_back(pictureOf(*canvas));
      }
   private:
      int _frame = 0;
   };
}

int main() {
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   auto& window = Application::createWindowPrototype("decal test", 640, 480, {}, 60)->createWindow();
   if (!IsWindowReady()) {
      std::printf("no window: skipped\n");
      return SKIPPED;
   }
   auto root = window.getCanvas();
   auto canvas = make_child<Scene>(root, "canvas");
   canvas->setAnchoring(Anchor::FILL);
   canvas->getCamera3D().position = {0.3f, 2, 2.5f};
   canvas->getCamera3D().target = {0, 0, 0};
   auto decals = make_child<Flats>(canvas, "decals", 0.003f);                //(first in the tree: the floor's after it)
   auto mark = make_child<Flats>(canvas, "mark", 0.001f, Blend3D::ALPHA);    //(see-through kind, under them)
   auto mesh = ReyMesh::makeCube();
   auto floor = make_child<MeshInstance3D>(canvas, "floor", mesh, GRAY_);
   floor->setPosition(0, -0.5f, 0);
   floor->setScale({20, 1, 20});
   auto box = make_child<MeshInstance3D>(canvas, "box", mesh, WHITE_);
   box->setPosition(0.2f, 0.22f, 0.3f); //(its foot clear of the decals, which are over the bottom 3 mm of what stands on the floor)
   box->setScale({0.3f, 0.4f, 0.3f});
   auto stages = make_child<Stages>(root, "stages");
   stages->window = &window;
   stages->canvas = canvas.get();
   // the top one, alone; over others at the same height, put down before it; and with a mark under them all
   const Flats::Fan top{0, 0, 0.8f, 0.2f, GREEN_};
   std::vector<Flats::Fan> under;
   for (int i = 0; i < 12; i++) under.push_back({0.3f * std::cos((float)i), 0.3f * std::sin((float)i * 1.7f), 0.5f + 0.05f * (float)i, 0.37f * (float)i, RED_});
   auto all = under;
   all.push_back(top);
   stages->scenes = {
      [&]{decals->fans = {top};},
      [&]{decals->fans = all;},
      [&]{mark->fans = {{0, 0, 1.6f, 0.1f, BLUE_}};},
      [&]{decals->fans.clear(); mark->fans.clear();},
   };
   window.exec();
   CHECK(stages->pictures.size() == 4);
   if (stages->pictures.size() == 4) {
      const auto& [alone, over, marked, bare] = std::tie(stages->pictures[0], stages->pictures[1], stages->pictures[2], stages->pictures[3]);
      std::printf("green %zu, red round it %zu, blue round both %zu, white %zu\n", count(alone, GREEN_), count(over, RED_), count(marked, BLUE_), count(bare, WHITE_));
      CHECK(count(alone, GREEN_) > 5000 && count(over, RED_) > 1000 && count(marked, BLUE_) > 1000 && count(bare, WHITE_) > 1000);
      CHECK(lost(alone, over, GREEN_) == 0);    //the last drawn's whole
      CHECK(lost(over, marked, GREEN_) == 0 && lost(over, marked, RED_) == 0); //the mark's hidden under them
      CHECK(lost(bare, over, WHITE_) == 0);     //the box is in front
   }
   return UnitTest::result();
}
