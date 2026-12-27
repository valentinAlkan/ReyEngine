#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include "Node3D.h"

namespace ReyEngine {
   /// How a sky looks: its colours from the horizon up, the sun, and clouds. Painted (see paintSky) into a picture all
   /// round, which a Sky3D draws.
   struct SkyLook {
      ColorRGBA zenith{58, 118, 205, 255};      //straight up
      ColorRGBA horizon{178, 210, 232, 255};    //at the horizon, the haze
      ColorRGBA below{22, 72, 112, 255};        //under it (the sea, far off, say)
      Vec3<float> toSun{0.4f, 0.75f, 0.3f};     //which way the sun is (needn't be a unit)
      ColorRGBA sun{255, 248, 228, 255};
      float sunDegrees = 1.6f;                  //across its disc
      float glow = 0.45f;                       //how much the sky about the sun is lit (0: none)
      float cloudCover = 0.45f;                 //0: none; 1: overcast
      float cloudScale = 1.f;                   //bigger: bigger clouds
      ColorRGBA cloudLit{255, 255, 255, 255};   //clouds' tops, toward the sun
      ColorRGBA cloudShade{168, 178, 196, 255}; //their undersides
      uint32_t seed = 1;                        //which clouds
      bool operator==(const SkyLook&) const = default;
   };

   /// The sky painted all round: width by height pixels, rows from straight up (the top) to straight down (the
   /// bottom), columns round from yaw 0 (looking along -z) clockwise seen from above (toward +x), as a figure turns.
   /// The horizon's halfway down. Deterministic: the same look and size, the same picture.
   [[nodiscard]] std::vector<ColorRGBA> paintSky(const SkyLook& look, int width, int height);
   /// which way a pixel of such a picture (at u and v, from 0 to 1 across and down) looks
   [[nodiscard]] Vec3<float> skyDirection(float u, float v);

   /// A sky all round, as far as can be: drawn before anything else in its Canvas3D (it must be one of the canvas's
   /// own children), about the eye wherever it is, behind everything, unlit. Its picture's painted (paintSky) when
   /// it's first drawn, and shared with any other sky of the same look.
   class Sky3D : public Node3D {
   public:
      REYENGINE_OBJECT(Sky3D)
      static constexpr int WIDTH = 2048, HEIGHT = 1024;
      explicit Sky3D(const SkyLook& look = {}): _look(look){}
      void setLook(const SkyLook& look){_look = look; _picture.reset();}
      [[nodiscard]] const SkyLook& getLook() const {return _look;}
   protected:
      void render3D(RenderContext3D&) const override;
   private:
      struct Picture;
      SkyLook _look;
      mutable std::shared_ptr<Picture> _picture; //made when first drawn (it needs a window)
   };
}
