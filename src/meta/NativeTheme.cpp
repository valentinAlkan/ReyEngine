// Built only on Windows (see REY_ENABLE_NATIVE_THEME in CMakeLists.txt). The Win32 calls are in NativeThemeWin32Paint.cpp.
#include "NativeTheme.h"
#include "NativeThemeWin32Paint.h"
#include <cmath>
#include <unordered_map>

using namespace ReyEngine;
using namespace ReyEngine::Style;

/////////////////////////////////////////////////////////////////////////////////////////
struct NativeWindowsTheme::Cache {
   //a part painted at one size in one state. Parts that change length all the time (scroll thumbs) would
   // fill this without end, so it is emptied when it gets this big.
   static constexpr size_t MAX_ENTRIES = 512;
   std::unordered_map<uint64_t, std::unique_ptr<ReyTexture>> textures;
   std::unordered_map<int, Size<int>> naturalSizes; //by part; {0,0} when the part has none

   /// the texture, painted the first time it's asked for; null when UxTheme can't draw it
   const ReyTexture* get(Part part, const PartState& state, int w, int h) {
      uint64_t key = ((uint64_t)part << 56) | ((uint64_t)state.bits() << 48) | ((uint64_t)(uint16_t)w << 16) | (uint16_t)h;
      auto it = textures.find(key);
      if (it != textures.end()) return it->second.get();
      if (textures.size() >= MAX_ENTRIES) textures.clear();
      auto pixels = NativeWin32::paintPart(part, state, w, h);
      std::unique_ptr<ReyTexture> texture;
      if (!pixels.empty()) {
         texture = std::make_unique<ReyTexture>(Size<int>(w, h), ColorRGBA(0, 0, 0, 0));
         texture->update(pixels.rgba.data());
      }
      return (textures[key] = std::move(texture)).get();
   }
   Size<int> naturalSize(Part part) {
      auto it = naturalSizes.find((int)part);
      if (it != naturalSizes.end()) return it->second;
      int w = 0, h = 0;
      if (!NativeWin32::naturalSize(part, w, h)) w = h = 0;
      return naturalSizes[(int)part] = {w, h};
   }
};

/////////////////////////////////////////////////////////////////////////////////////////
NativeWindowsTheme::NativeWindowsTheme(const std::string& instanceName)
: Theme(instanceName)
, _cache(std::make_shared<Cache>())
{
   auto sys = NativeWin32::systemColors();
   auto c = [](const NativeWin32::RGB& rgb){return ColorRGBA(rgb.r, rgb.g, rgb.b);};
   palette.window = c(sys.face);
   palette.surface = c(sys.face);
   palette.field = c(sys.window);
   palette.control = c(sys.face);
   palette.controlHover = ColorRGBA(0xE5, 0xF1, 0xFB); //what the theme's own parts use; there is no system color for it
   palette.controlActive = ColorRGBA(0xCC, 0xE4, 0xF7);
   palette.border = ColorRGBA(0xAB, 0xAD, 0xB3);       //text fields' edges
   palette.borderStrong = c(sys.shadow);
   palette.text = c(sys.windowText);
   palette.textMuted = c(sys.grayText);
   palette.textDisabled = c(sys.grayText);
   palette.disabledFill = c(sys.face);
   palette.accent = c(sys.highlight);
   palette.accentHover = c(sys.highlight);
   palette.onAccent = c(sys.highlightText);
   palette.selection = ColorRGBA(0xCC, 0xE8, 0xFF);    //Explorer's selected rows
   palette.hoverRow = ColorRGBA(0xE5, 0xF3, 0xFF);     //and its hovered ones
   palette.tooltip = c(sys.infoBack);

   //Windows' controls are square
   metrics.radius = 0;
   metrics.padX = 6;
   metrics.padY = 3;
   metrics.scrollbarWidth = (float)NativeWin32::scrollbarWidth();
   metrics.minThumbSize = (float)NativeWin32::minThumbSize();
   metrics.frameWidth = 1; //Frame (a list box's edge): its scroll bars sit inside it

   auto sysFont = NativeWin32::systemFont();
   if (!sysFont.file.empty() && sysFont.pixelHeight > 0) {
      auto loaded = std::make_shared<ReyEngineFont>(sysFont.file, sysFont.pixelHeight);
      if (!loaded->isDefault) {
         loaded->size = (float)sysFont.pixelHeight;
         loaded->spacing = 0;
         loaded->color = palette.text;
         loaded->colorDisabled = palette.textDisabled;
         font = loaded;
         metrics.fontSize = (float)sysFont.pixelHeight;
         metrics.rowHeight = std::round(sysFont.pixelHeight * 1.75f);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWindowsTheme::drawPart(Part part, const PartState& state, const Rect<float>& rect) const {
   //whole pixels: the parts are bitmaps, and stretching them by a fraction blurs their edges
   Rect<float> at = {std::round(rect.x), std::round(rect.y), std::round(rect.width), std::round(rect.height)};
   auto natural = _cache->naturalSize(part);
   if (natural.x > 0) {
      at = {std::round(rect.x + (rect.width - natural.x) / 2), std::round(rect.y + (rect.height - natural.y) / 2), (float)natural.x, (float)natural.y};
   }
   if (at.width < 1 || at.height < 1) return true; //nothing to see, but nothing for the widget to draw either
   auto texture = _cache->get(part, state, (int)at.width, (int)at.height);
   if (!texture) return false;
   drawTexture(*texture, {0, 0, at.width, at.height}, at, Colors::white);
   return true;
}
