// The sky's picture, painted without a window: the horizon paler than straight up, the sun brightest, what's below
// the horizon its colour, clouds where there's cover (none where there isn't), and the same picture each time.
#include <chrono>
#include "Sky3D.h"
#include "UnitTest.h"

using namespace ReyEngine;
using UnitTest::near;

namespace {
   constexpr int W = 512, H = 256;
   const ColorRGBA& pixel(const std::vector<ColorRGBA>& p, float u, float v){
      return p[(size_t)std::min(H - 1, (int)(v * H)) * W + (size_t)std::min(W - 1, (int)(u * W))];
   }
   int brightness(const ColorRGBA& c){return c.r + c.g + c.b;}
   /// how many pixels above the horizon, away from the sun, are whiter than the clear sky would be there
   int cloudy(const std::vector<ColorRGBA>& p, const Vec3<float>& toSun){
      int n = 0;
      for (int row = 0; row < H / 2; row++) for (int col = 0; col < W; col++) {
         if (skyDirection((col + 0.5f) / W, (row + 0.5f) / H).dot(toSun) > 0.95f) continue;
         const ColorRGBA& c = p[(size_t)row * W + col];
         if (c.r > 200 && c.b - c.r < 25) n++;
      }
      return n;
   }
}

int main(){
   {  // straight up and along a row: which way each pixel looks
      const auto up = skyDirection(0.5f, 0);
      CHECK(near(up.y, 1, 1e-5));
      const auto ahead = skyDirection(0, 0.5f), right = skyDirection(0.25f, 0.5f);
      CHECK(near(ahead.z, -1, 1e-5) && near(right.x, 1, 1e-5));
   }
   SkyLook clear;
   clear.cloudCover = 0;
   clear.toSun = {0, 0.5f, -1}; //(ahead, low)
   const auto start = std::chrono::steady_clock::now();
   const auto sky = paintSky(clear, W, H);
   std::printf("painted %dx%d in %.0f ms\n", W, H, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
   {  // the colours: up, the horizon, below it
      const ColorRGBA& up = pixel(sky, 0.5f, 0.01f), &horizon = pixel(sky, 0.5f, 0.495f), &below = pixel(sky, 0.5f, 0.8f);
      CHECK(up.b > up.r + 60 && horizon.r > up.r + 60);
      CHECK(below == clear.below);
   }
   {  // the sun: brightest where it is
      int brightest = 0;
      float atU = 0, atV = 0;
      for (int row = 0; row < H; row++) for (int col = 0; col < W; col++) {
         if (const int b = brightness(sky[(size_t)row * W + col]); b > brightest) {brightest = b; atU = (col + 0.5f) / W; atV = (row + 0.5f) / H;}
      }
      const auto d = skyDirection(atU, atV);
      const auto toSun = clear.toSun.normalize().value();
      CHECK(d.dot(toSun) > 0.999f && brightest > 700);
   }
   {  // clouds: none clear, some with cover, more with more
      SkyLook some = clear, more = clear;
      some.cloudCover = 0.4f;
      more.cloudCover = 0.7f;
      const auto toSun = clear.toSun.normalize().value();
      const int none = cloudy(sky, toSun), few = cloudy(paintSky(some, W, H), toSun), many = cloudy(paintSky(more, W, H), toSun);
      std::printf("cloudy pixels: %d clear, %d at 0.4, %d at 0.7\n", none, few, many);
      CHECK(none == 0 && few > W * H / 40 && many > few);
   }
   CHECK(paintSky(clear, W, H) == sky); //(the same each time)
   return UnitTest::result();
}
