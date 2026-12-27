// Skinned models' textures, drawn for real in a hidden window (skipped with nowhere to open one): the parts' images put in
// one texture (where a coordinate lands in it), a textured part drawn with its image, nearest filtering sharp, a part
// without one in its own colour; each part's mean colour; drawn in one go as part by part; an instance's colour on the texture.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>
#include "ReyEngine3D.h"
#include "Application.h"
#include "Window.h"
#include "Canvas3D.h"
#include "SkinnedModel3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using namespace ReyEngine::Animation3D;
using UnitTest::near;

namespace {
   constexpr int SKIPPED = 77;
   using Picture = std::vector<Color>;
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
   size_t count(const Picture& p, unsigned char r, unsigned char g, unsigned char b) {
      size_t n = 0;
      for (const Color& c : p) n += c.r == r && c.g == g && c.b == b;
      return n;
   }
   bool same(const Picture& a, const Picture& b) {
      if (a.size() != b.size()) return false;
      for (size_t i = 0; i < a.size(); i++) if (a[i].r != b[i].r || a[i].g != b[i].g || a[i].b != b[i].b) return false;
      return true;
   }
   /// how many pixels are none of the colours given, nor the background (the corner's)
   size_t others(const Picture& p, const std::vector<Color>& colours) {
      size_t n = 0;
      for (const Color& c : p) {
         bool known = c.r == p[0].r && c.g == p[0].g && c.b == p[0].b; //(the background, in the corner)
         for (const Color& k : colours) known |= c.r == k.r && c.g == k.g && c.b == k.b;
         n += !known;
      }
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

   /// a square facing +z, x from x0 to x0 + 1, y from -0.5 to 0.5, on bone 0; its texture coordinates its corners'
   SkinnedMeshData square(const std::string& name, float x0, int image, std::array<float, 4> color) {
      SkinnedMeshData m;
      m.name = name;
      m.image = image;
      m.baseColor = color;
      m.positions = {{x0, -0.5f, 0}, {x0 + 1, -0.5f, 0}, {x0 + 1, 0.5f, 0}, {x0, 0.5f, 0}};
      m.normals.assign(4, {0, 0, 1});
      m.texcoords = {{0, 1}, {1, 1}, {1, 0}, {0, 0}}; //(v down the image: its top row at the top)
      m.joints.assign(4, {0, 0, 0, 0});
      m.weights.assign(4, {1, 0, 0, 0});
      m.indices = {0, 1, 2, 0, 2, 3};
      return m;
   }
}

int main() {
   {  // where coordinates land in the model's texture: images one under another, white under them
      const std::vector<std::array<int, 2>> images = {{256, 256}, {128, 64}};
      const float high = 256 + 64 + SkinnedModel3D::ATLAS_WHITE_ROWS;
      auto a = SkinnedModel3D::atlasCoordinate(images, 0, {1, 1});
      CHECK(near(a[0], 1) && near(a[1], 256 / high));
      auto b = SkinnedModel3D::atlasCoordinate(images, 1, {1, 0.5f});
      CHECK(near(b[0], 0.5f) && near(b[1], (256 + 32) / high));
      auto clamped = SkinnedModel3D::atlasCoordinate(images, 1, {2, -1});
      CHECK(near(clamped[0], 0.5f) && near(clamped[1], 256 / high));
      auto none = SkinnedModel3D::atlasCoordinate(images, -1, {0.3f, 0.3f});
      CHECK(none[1] * high > 256 + 64 && none[1] * high < high);
   }

   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   auto& window = Application::createWindowPrototype("skinned texture test", 640, 480, {}, 60)->createWindow();
   if (!IsWindowReady()) {
      std::printf("no window: skipped\n");
      return SKIPPED;
   }
   // a 2 by 2 image: red, green over blue, yellow
   Image checker = GenImageColor(2, 2, RED);
   ImageDrawPixel(&checker, 1, 0, GREEN);
   ImageDrawPixel(&checker, 0, 1, BLUE);
   ImageDrawPixel(&checker, 1, 1, YELLOW);
   int size = 0;
   unsigned char* png = ExportImageToMemory(checker, ".png", &size);
   UnloadImage(checker);
   SkinnedModelData data;
   data.skeleton = std::make_shared<Skeleton>();
   data.skeleton->addBone("root", NO_BONE, Trs{});
   data.images.push_back({"image/png", std::vector<std::byte>((const std::byte*)png, (const std::byte*)png + size)});
   MemFree(png);
   data.meshes = {square("textured", -1.1f, 0, {1, 1, 1, 1}), square("plain", 0.1f, -1, {1, 0, 1, 1})};
   auto nearest = SkinnedModel3D::upload(data, SkinnedModel3D::TextureFilter::NEAREST);
   auto smooth = SkinnedModel3D::upload(data, SkinnedModel3D::TextureFilter::SMOOTH);
   CHECK(nearest && smooth);
   if (!nearest || !smooth) {
      if (!nearest) std::printf("%s\n", nearest.error().c_str());
      return UnitTest::result();
   }
   CHECK((*nearest)->getTexture() && (*nearest)->getMergedMesh());
   CHECK((*nearest)->getParts()[0].material->getTexture() == (*nearest)->getTexture() && !(*nearest)->getParts()[1].material->getTexture());
   {  // each part's colour over its surface: the textured one's two triangles' middles on red and yellow, half each
      const auto& parts = (*nearest)->getParts();
      const ColorRGBA mean = parts[0].meanColor, plain = parts[1].meanColor;
      std::printf("mean %d %d %d, area %.3f; plain %d %d %d\n", mean.r, mean.g, mean.b, parts[0].area, plain.r, plain.g, plain.b);
      CHECK(std::abs((int)mean.r - (RED.r + YELLOW.r) / 2) <= 1 && std::abs((int)mean.g - (RED.g + YELLOW.g) / 2) <= 1 && std::abs((int)mean.b - (RED.b + YELLOW.b) / 2) <= 1);
      CHECK(near(parts[0].area, 1) && near(parts[1].area, 1));
      CHECK(plain.r == 255 && plain.g == 0 && plain.b == 255);
   }
   {  // untextured models have none
      SkinnedModelData plain = data;
      plain.images.clear();
      for (auto& m : plain.meshes) m.image = -1;
      auto model = SkinnedModel3D::upload(plain);
      CHECK(model && !(*model)->getTexture());
      // nor an image that can't be read
      SkinnedModelData broken = data;
      broken.images[0].bytes.resize(10);
      auto bad = SkinnedModel3D::upload(broken);
      CHECK(!bad && bad.error().find("can't be read") != std::string::npos);
   }

   auto root = window.getCanvas();
   auto canvas = make_child<Scene>(root, "canvas");
   canvas->setAnchoring(Anchor::FILL);
   canvas->getCamera3D().position = {0, 0, 2.2f};
   canvas->getCamera3D().target = {0, 0, 0};
   auto sharp = make_child<SkinnedModelInstance3D>(canvas, "sharp", *nearest);
   auto blurred = make_child<SkinnedModelInstance3D>(canvas, "blurred", *smooth);
   blurred->setVisible(false);
   auto stages = make_child<Stages>(root, "stages");
   stages->window = &window;
   stages->canvas = canvas.get();
   stages->scenes = {
      [&]{SkinnedModelInstance3D::setMerging(true);},
      [&]{SkinnedModelInstance3D::setMerging(false);},
      [&]{SkinnedModelInstance3D::setMerging(true); sharp->setPartColor(0, ColorRGBA(255, 255, 255, 255));},
      [&]{sharp->setVisible(false); blurred->setVisible(true);},
   };
   window.exec();
   CHECK(stages->pictures.size() == 4);
   if (stages->pictures.size() == 4) {
      const Picture& merged = stages->pictures[0];
      const std::vector<Color> colours = {RED, GREEN, BLUE, YELLOW, MAGENTA};
      std::printf("red %zu green %zu blue %zu yellow %zu magenta %zu, others %zu; smooth: others %zu\n", count(merged, 230, 41, 55),
                  count(merged, 0, 228, 48), count(merged, 0, 121, 241), count(merged, 253, 249, 0), count(merged, 255, 0, 255),
                  others(merged, colours), others(stages->pictures[3], colours));
      // each texel a sharp square, the plain part its own colour (the texture's white under it)
      const size_t quarter = count(merged, RED.r, RED.g, RED.b);
      CHECK(quarter > 2000);
      for (const Color& c : {GREEN, BLUE, YELLOW}) CHECK(count(merged, c.r, c.g, c.b) * 10 > quarter * 9 && count(merged, c.r, c.g, c.b) * 9 < quarter * 10);
      CHECK(count(merged, 255, 0, 255) > 3 * quarter);
      CHECK(others(merged, colours) == 0);
      // red top left, yellow bottom right (the image's top at the top; the render target's rows bottom first)
      const int width = canvas->getWidth();
      const auto middle = [&](const Picture& p, const Color& c){
         double x = 0, y = 0, n = 0;
         for (size_t i = 0; i < p.size(); i++) if (p[i].r == c.r && p[i].g == c.g && p[i].b == c.b) {x += (double)(i % (size_t)width); y += (double)(i / (size_t)width); n++;}
         return std::array<double, 2>{x / std::max(n, 1.0), y / std::max(n, 1.0)};
      };
      const auto red = middle(merged, RED), yellow = middle(merged, YELLOW);
      std::printf("red about %.0f %.0f, yellow about %.0f %.0f (rows from the bottom)\n", red[0], red[1], yellow[0], yellow[1]);
      CHECK(red[0] < yellow[0] && red[1] > yellow[1]);
      // part by part the same; an instance's white on the texture the same
      CHECK(same(stages->pictures[1], merged));
      CHECK(same(stages->pictures[2], merged));
      // smooth blends texels
      CHECK(others(stages->pictures[3], colours) > 1000);
   }
   return UnitTest::result();
}
