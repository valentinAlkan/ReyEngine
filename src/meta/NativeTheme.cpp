// Built only on Windows (see REY_ENABLE_NATIVE_THEME in CMakeLists.txt). The Win32 calls are in NativeThemeWin32Paint.cpp.
#include "NativeTheme.h"
#include "NativeThemeWin32Paint.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>

using namespace ReyEngine;
using namespace ReyEngine::Style;

/////////////////////////////////////////////////////////////////////////////////////////
namespace {
   /// Parts that stretch to whatever rect they're given are painted once, small, and drawn in nine slices: corners
   /// as painted, edges stretched along their length, the middle both ways (see NINE_SLICE_MARGIN). Fixed-size
   /// parts (arrows, and those drawn at their natural size) are painted at their size.
   bool stretches(Part part) {
      switch (part) {
         case Part::CheckBox:
         case Part::TreeExpander:
         case Part::HeaderSortArrow:
         case Part::ScrollArrowUp: case Part::ScrollArrowDown: case Part::ScrollArrowLeft: case Part::ScrollArrowRight:
            return false;
         default:
            return true;
      }
   }

   /// Small parts the theme may only have 96-DPI bitmaps for, as shapes, in the 96-DPI bitmap's pixels (pixel
   /// centres at .5): a rounded box, and a stroke (a tick or a chevron) over it. Drawn at a higher DPI from these,
   /// they stay sharp where Windows would stretch the small bitmap a pixel at a time. Their colours come from that
   /// bitmap, so they still look like the system's.
   struct Glyph {
      bool box = false;  //a rounded box the bitmap's size: a border when its edge differs from its inside
      float radius = 0;
      std::vector<Pos<float>> stroke;
      float strokeWidth = 0;
   };
   std::optional<Glyph> glyphFor(Part part, const PartState& state) {
      switch (part) {
         case Part::CheckBox: {
            Glyph glyph{.box = true, .radius = 2.5f, .strokeWidth = 1.3f};
            if (state.checked) glyph.stroke = {{3.4f, 6.8f}, {5.4f, 8.8f}, {9.7f, 4.5f}};
            return glyph;
         }
         case Part::TreeExpander:
            if (state.checked) return Glyph{.stroke = {{4.5f, 6.5f}, {7.5f, 9.5f}, {10.5f, 6.5f}}, .strokeWidth = 1.25f};
            return Glyph{.stroke = {{6.5f, 5.5f}, {9.5f, 8.5f}, {6.5f, 11.5f}}, .strokeWidth = 1.25f};
         case Part::HeaderSortArrow:
            if (state.checked) return Glyph{.stroke = {{3.5f, 3.5f}, {6.5f, 0.6f}, {9.5f, 3.5f}}, .strokeWidth = 1.0f};
            return Glyph{.stroke = {{3.5f, 1.5f}, {6.5f, 4.4f}, {9.5f, 1.5f}}, .strokeWidth = 1.0f};
         default:
            return std::nullopt;
      }
   }

   /// Draws a glyph at width x height, its colours taken from the part's 96-DPI bitmap. Edges are anti-aliased from
   /// each pixel's distance to them.
   NativeWin32::Pixels drawGlyph(const Glyph& glyph, const NativeWin32::Pixels& small, int width, int height) {
      auto at = [&](int x, int y) -> ColorRGBA {
         x = std::clamp(x, 0, small.width - 1);
         y = std::clamp(y, 0, small.height - 1);
         auto p = &small.rgba[(size_t)(y * small.width + x) * 4];
         return {p[0], p[1], p[2], p[3]};
      };
      auto distance = [](ColorRGBA a, ColorRGBA b){return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);};
      //the colours: a box's edge and inside; the stroke's, from the pixel that stands out most from what's under it
      ColorRGBA edge = at(small.width / 2, 0), inside = at(2, small.height / 2), ink = {0, 0, 0, 0};
      int best = -1;
      for (int y = 0; y < small.height; y++) {
         for (int x = 0; x < small.width; x++) {
            auto c = at(x, y);
            //a box's tick is inside its border; a lone stroke is its most opaque pixel
            int score = glyph.box ? (x >= 3 && y >= 3 && x < small.width - 3 && y < small.height - 3 && c.a > 200 ? distance(c, inside) : -1) : c.a;
            if (score > best) {best = score; ink = c;}
         }
      }
      if (!glyph.box) ink.a = std::max<uint8_t>(ink.a, 160); //its most opaque pixel is still only part-covered

      const float sx = (float)width / small.width, sy = (float)height / small.height, scale = std::min(sx, sy);
      std::vector<float> out((size_t)width * height * 4, 0); //premultiplied
      auto over = [&](size_t i, ColorRGBA c, float coverage){
         float a = std::clamp(coverage, 0.0f, 1.0f) * c.a / 255.0f;
         if (a <= 0) return;
         float* p = &out[i * 4];
         p[0] = c.r / 255.0f * a + p[0] * (1 - a);
         p[1] = c.g / 255.0f * a + p[1] * (1 - a);
         p[2] = c.b / 255.0f * a + p[2] * (1 - a);
         p[3] = a + p[3] * (1 - a);
      };
      //how far a point is outside the box (negative inside), and from the stroke's centre line
      const float radius = glyph.radius * scale;
      auto boxDistance = [&](float x, float y){
         float qx = std::abs(x - width / 2.0f) - width / 2.0f + radius, qy = std::abs(y - height / 2.0f) - height / 2.0f + radius;
         return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
      };
      auto strokeDistance = [&](float x, float y){
         float nearest = 1e9f;
         for (size_t i = 0; i + 1 < glyph.stroke.size(); i++) {
            float ax = glyph.stroke[i].x * sx, ay = glyph.stroke[i].y * sy, bx = glyph.stroke[i + 1].x * sx, by = glyph.stroke[i + 1].y * sy;
            float dx = bx - ax, dy = by - ay;
            float t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
            nearest = std::min(nearest, std::hypot(x - ax - t * dx, y - ay - t * dy));
         }
         return nearest;
      };
      const bool bordered = glyph.box && distance(edge, inside) > 30;
      const float border = std::max(1.0f, std::floor(scale + 0.25f));
      const float halfStroke = glyph.strokeWidth * scale / 2;
      for (int y = 0; y < height; y++) {
         for (int x = 0; x < width; x++) {
            size_t i = (size_t)(y * width + x);
            float px = x + 0.5f, py = y + 0.5f;
            if (glyph.box) {
               float d = boxDistance(px, py);
               if (bordered) {
                  over(i, edge, 0.5f - d);
                  over(i, inside, 0.5f - (d + border));
               } else over(i, inside, 0.5f - d);
            }
            if (!glyph.stroke.empty()) over(i, ink, 0.5f - (strokeDistance(px, py) - halfStroke));
         }
      }
      NativeWin32::Pixels pixels;
      pixels.width = width;
      pixels.height = height;
      pixels.rgba.resize(out.size());
      for (size_t i = 0; i < (size_t)width * height; i++) {
         float a = out[i * 4 + 3];
         for (int c = 0; c < 3; c++) pixels.rgba[i * 4 + c] = (uint8_t)std::lround(a > 0 ? std::clamp(out[i * 4 + c] / a, 0.0f, 1.0f) * 255 : 0);
         pixels.rgba[i * 4 + 3] = (uint8_t)std::lround(a * 255);
      }
      return pixels;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
struct NativeWindowsTheme::Cache {
   //a part painted at one size in one state. Nine-sliced parts are painted at one small size whatever they're
   // drawn at, so this stays small; it's emptied if it ever gets this big.
   static constexpr size_t MAX_ENTRIES = 512;
   std::unordered_map<uint64_t, std::unique_ptr<ReyTexture>> textures;
   std::unordered_map<uint64_t, Size<int>> naturalSizes; //by DPI, part and state; {0,0} when the part has none
   std::unordered_map<int, bool> has;                    //by part
   std::unordered_map<uint64_t, std::optional<ColorRGBA>> textColors; //by part and state

   /// the texture, painted the first time it's asked for; null when UxTheme can't draw it
   const ReyTexture* get(Part part, const PartState& state, int w, int h, unsigned dpi) {
      uint64_t key = ((uint64_t)part << 56) | ((uint64_t)state.bits() << 48) | ((uint64_t)(uint16_t)dpi << 32) | ((uint64_t)(uint16_t)w << 16) | (uint16_t)h;
      auto it = textures.find(key);
      if (it != textures.end()) return it->second.get();
      if (textures.size() >= MAX_ENTRIES) textures.clear();
      auto pixels = ownGlyph(part, state, dpi) ? glyphPixels(part, state, w, h) : NativeWin32::paintPart(part, state, w, h, dpi);
      std::unique_ptr<ReyTexture> texture;
      if (!pixels.empty()) {
         texture = std::make_unique<ReyTexture>(Size<int>(w, h), ColorRGBA(0, 0, 0, 0));
         texture->update(pixels.rgba.data());
      }
      return (textures[key] = std::move(texture)).get();
   }
   Size<int> naturalSize(Part part, const PartState& state, unsigned dpi) {
      uint64_t key = ((uint64_t)dpi << 16) | ((uint64_t)part << 8) | state.bits();
      auto it = naturalSizes.find(key);
      if (it != naturalSizes.end()) return it->second;
      int w = 0, h = 0;
      if (ownGlyph(part, state, dpi)) {
         //the 96-DPI size, scaled: a part the theme doesn't scale at all (sort arrows) grows with the rest
         NativeWin32::naturalSize(part, state, 96, w, h);
         w = (int)std::lround(w * dpi / 96.0);
         h = (int)std::lround(h * dpi / 96.0);
      } else if (!NativeWin32::naturalSize(part, state, dpi, w, h)) w = h = 0;
      return naturalSizes[key] = {w, h};
   }

   std::unordered_map<uint64_t, bool> ownGlyphs; //by DPI, part and state
   /// Whether we draw the part ourselves at the DPI: it's one we have a shape for, and the theme has no bitmap of
   /// the size it should be (see NativeWin32::bitmapSize), so it would stretch a smaller one, or not scale it at all.
   bool ownGlyph(Part part, const PartState& state, unsigned dpi) {
      if (dpi <= 96 || !glyphFor(part, state)) return false;
      uint64_t key = ((uint64_t)dpi << 16) | ((uint64_t)part << 8) | state.bits();
      auto it = ownGlyphs.find(key);
      if (it != ownGlyphs.end()) return it->second;
      int w96 = 0, h96 = 0, bw = 0, bh = 0;
      bool own = NativeWin32::naturalSize(part, state, 96, w96, h96) && NativeWin32::bitmapSize(part, state, dpi, bw, bh)
                 && (bw < std::lround(w96 * dpi / 96.0) || bh < std::lround(h96 * dpi / 96.0));
      return ownGlyphs[key] = own;
   }
   /// the part drawn from its shape, coloured from its 96-DPI bitmap
   NativeWin32::Pixels glyphPixels(Part part, const PartState& state, int w, int h) {
      int w96 = 0, h96 = 0;
      if (!NativeWin32::naturalSize(part, state, 96, w96, h96)) return {};
      auto small = NativeWin32::paintPart(part, state, w96, h96, 96);
      if (small.empty()) return {};
      return drawGlyph(glyphFor(part, state).value(), small, w, h);
   }
   bool hasPart(Part part) {
      auto it = has.find((int)part);
      if (it != has.end()) return it->second;
      return has[(int)part] = NativeWin32::hasPart(part);
   }
   std::optional<ColorRGBA> textColor(Part part, const PartState& state) {
      uint64_t key = ((uint64_t)part << 8) | state.bits();
      auto it = textColors.find(key);
      if (it != textColors.end()) return it->second;
      NativeWin32::RGB rgb{};
      std::optional<ColorRGBA> color;
      if (NativeWin32::textColor(part, state, rgb)) color = ColorRGBA(rgb.r, rgb.g, rgb.b);
      return textColors[key] = color;
   }
};

/////////////////////////////////////////////////////////////////////////////////////////
NativeWindowsTheme::NativeWindowsTheme(const std::string& instanceName, unsigned dpi)
: Theme(instanceName)
, _cache(std::make_shared<Cache>())
, _followWindow(dpi == 0)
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
   _highlight = c(sys.highlight);
   _highlightText = c(sys.highlightText);
   _listFrame = c(sys.windowFrame);

   //Windows' controls are square
   metrics.radius = 0;
   metrics.containerRadius = 0;
   _applyDpi(dpi ? dpi : NativeWin32::windowDpi(GetWindowHandle()));
}

/////////////////////////////////////////////////////////////////////////////////////////
void NativeWindowsTheme::setDpi(unsigned dpi) {
   _followWindow = false;
   _applyDpi(dpi);
}

/////////////////////////////////////////////////////////////////////////////////////////
void NativeWindowsTheme::_followWindowDpi() const {
   if (!_followWindow) return;
   auto now = GetTime();
   if (now - _lastDpiCheck < 0.25) return;
   _lastDpiCheck = now;
   auto dpi = NativeWin32::windowDpi(GetWindowHandle());
   //the theme is shared by every widget that draws with it: resizing it is what makes them all follow
   if (dpi != _dpi) const_cast<NativeWindowsTheme*>(this)->_applyDpi(dpi);
}

/////////////////////////////////////////////////////////////////////////////////////////
void NativeWindowsTheme::_applyDpi(unsigned dpi) {
   if (dpi == 0) dpi = 96;
   bool changed = dpi != _dpi;
   _dpi = dpi;
   _scale = (float)dpi / 96.0f;
   auto scaled = [&](float at96){return std::round(at96 * _scale);};
   metrics.padX = scaled(6);
   metrics.padY = scaled(3);
   metrics.borderWidth = std::max(1.0f, std::floor(_scale));
   metrics.focusWidth = std::max(1.0f, std::floor(_scale));
   metrics.scrollbarWidth = (float)NativeWin32::scrollbarWidth(dpi);
   metrics.minThumbSize = (float)NativeWin32::minThumbSize(dpi);
   metrics.dropButtonWidth = metrics.scrollbarWidth; //a combo box's arrow is as wide as a scroll bar
   metrics.frameWidth = std::max(1.0f, std::floor(_scale)); //Frame (a list box's edge): its scroll bars sit inside it
   auto check = _cache->naturalSize(Part::CheckBox, {}, dpi);
   metrics.checkSize = check.x > 0 ? (float)check.x : scaled(13);

   auto sysFont = NativeWin32::systemFont(dpi);
   if (!sysFont.file.empty() && sysFont.pixelHeight > 0) {
      //raylib keeps each glyph's advance in whole pixels: at the font's own size that rounding shows (a letter
      // pulled into the next). Loaded at twice the size and drawn scaled down, it's half as much.
      static constexpr int OVERSAMPLE = 2;
      auto loaded = std::make_shared<ReyEngineFont>(sysFont.file, sysFont.pixelHeight * OVERSAMPLE);
      if (!loaded->isDefault) {
         SetTextureFilter(loaded->font.texture, TEXTURE_FILTER_BILINEAR);
         loaded->size = (float)sysFont.pixelHeight;
         loaded->spacing = 0;
         loaded->color = palette.text;
         loaded->colorDisabled = palette.textDisabled;
         _previousFont = font;
         font = loaded;
         metrics.fontSize = (float)sysFont.pixelHeight;
         metrics.rowHeight = std::round(sysFont.pixelHeight * 1.3f);
      }
   } else {
      metrics.rowHeight = scaled(21);
   }
   //the parts at the old DPI won't be drawn again
   if (changed) _cache->textures.clear();
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWindowsTheme::drawPart(Part part, const PartState& state, const Rect<float>& rect) const {
   _followWindowDpi();
   //whole pixels: the parts are bitmaps, and stretching them by a fraction blurs their edges
   Rect<float> at = {std::round(rect.x), std::round(rect.y), std::round(rect.width), std::round(rect.height)};
   //a combo box's open list is a plain list box, which the theme leaves to the system colors
   switch (part) {
      case Part::PopupList:
         drawRectangle(at, palette.field);
         drawRectangleLines(at, 1, _listFrame);
         return true;
      case Part::PopupListItem:
         if (state.hot) drawRectangle(at, _highlight);
         return true;
      default: break;
   }
   auto natural = _cache->naturalSize(part, state, _dpi);
   if (natural.x > 0) {
      at = {std::round(rect.x + (rect.width - natural.x) / 2), std::round(rect.y + (rect.height - natural.y) / 2), (float)natural.x, (float)natural.y};
   }
   if (at.width < 1 || at.height < 1) return true; //nothing to see, but nothing for the widget to draw either
   if (!stretches(part)) {
      auto texture = _cache->get(part, state, (int)at.width, (int)at.height, _dpi);
      if (!texture) return false;
      drawTexture(*texture, {0, 0, at.width, at.height}, at, Colors::white);
      return true;
   }
   //Nine slices. The part is painted with room for its corners and edges (a margin wide enough for any of the
   // theme's rounded corners and edge lines) around a small middle; an axis shorter than that is painted at its
   // own length and not sliced. So every button of one height, say, shares one texture, whatever its width.
   const int margin = (int)std::round(NINE_SLICE_MARGIN * _scale);
   const int middle = margin;
   auto refLength = [&](float length){return std::min((int)length, margin * 2 + middle);};
   const int refW = refLength(at.width), refH = refLength(at.height);
   auto texture = _cache->get(part, state, refW, refH, _dpi);
   if (!texture) return false;
   //each axis cut into three: where they start and how long they are, in the texture and on screen
   struct Cuts {float src[3]; float srcLen[3]; float dst[3]; float dstLen[3];};
   auto cut = [&](float dstStart, float dstLength, int refLength_){
      Cuts c{};
      if ((int)dstLength == refLength_) {
         //not sliced: one piece, the whole length
         c.src[0] = 0; c.srcLen[0] = (float)refLength_; c.dst[0] = dstStart; c.dstLen[0] = dstLength;
         return c;
      }
      float m = (float)margin;
      c.src[0] = 0;                c.srcLen[0] = m;                    c.dst[0] = dstStart;                 c.dstLen[0] = m;
      c.src[1] = m;                c.srcLen[1] = (float)refLength_ - 2 * m; c.dst[1] = dstStart + m;          c.dstLen[1] = dstLength - 2 * m;
      c.src[2] = refLength_ - m;   c.srcLen[2] = m;                    c.dst[2] = dstStart + dstLength - m; c.dstLen[2] = m;
      return c;
   };
   auto x = cut(at.x, at.width, refW);
   auto y = cut(at.y, at.height, refH);
   for (int row = 0; row < 3; row++) {
      if (y.dstLen[row] <= 0) continue;
      for (int col = 0; col < 3; col++) {
         if (x.dstLen[col] <= 0) continue;
         drawTexture(*texture, {x.src[col], y.src[row], x.srcLen[col], y.srcLen[row]}, {x.dst[col], y.dst[row], x.dstLen[col], y.dstLen[row]}, Colors::white);
      }
   }
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWindowsTheme::hasPart(Part part) const {
   if (part == Part::PopupList || part == Part::PopupListItem) return true;
   return _cache->hasPart(part);
}

/////////////////////////////////////////////////////////////////////////////////////////
ColorRGBA NativeWindowsTheme::partTextColor(Part part, const PartState& state) const {
   if (part == Part::PopupListItem && state.hot) return _highlightText;
   if (!state.disabled) {
      if (auto color = _cache->textColor(part, state)) return color.value();
   }
   return Theme::partTextColor(part, state);
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t NativeWindowsTheme::texturesHeld() const {
   return _cache->textures.size();
}
