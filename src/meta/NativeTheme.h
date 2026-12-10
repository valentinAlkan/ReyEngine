#pragma once
#include "Theme.h"

// Themes that draw widgets with the platform's own theme engine, so they look the way the system draws its own
// controls. Each exists only where it is built: test for its macro before naming it.
//    REY_NATIVE_THEME_WIN32 - NativeWindowsTheme (UxTheme), when REY_ENABLE_NATIVE_THEME is on and building for Windows

#ifdef REY_NATIVE_THEME_WIN32
namespace ReyEngine {
   /// Draws parts with UxTheme, and takes its palette, font and scroll bar sizes from the system's settings.
   /// Parts are painted once per state and size (stretching ones once per state: see drawPart), then drawn as textures.
   ///
   /// Sizes follow the DPI: the window's by default, checked a few times a second, so moving the window to a monitor
   /// with another scale repaints the parts and resizes the font and metrics. (Widgets that sized themselves from the
   /// old metrics keep those sizes until they are laid out again.) Make one only once the window is open.
   class NativeWindowsTheme : public Theme {
   public:
      /// dpi: 0 follows the window's; anything else (96 is 100%) is used whatever the window's is
      NativeWindowsTheme(const std::string& instanceName = "NativeWindowsTheme", unsigned dpi = 0);
      bool drawPart(Style::Part, const Style::PartState&, const Rect<float>&) const override;
      [[nodiscard]] bool hasPart(Style::Part) const override;
      [[nodiscard]] ColorRGBA partTextColor(Style::Part, const Style::PartState&) const override;
      /// how many painted parts it is holding as textures
      [[nodiscard]] size_t texturesHeld() const;
      [[nodiscard]] unsigned getDpi() const {return _dpi;}
      /// size everything for a DPI (96 is 100%), and stop following the window's
      void setDpi(unsigned dpi);
   protected:
      std::shared_ptr<Theme> _clone() const override {return std::shared_ptr<Theme>(new NativeWindowsTheme(*this));}
      NativeWindowsTheme(const NativeWindowsTheme&) = default;
   private:
      struct Cache;
      std::shared_ptr<Cache> _cache; //shared with copies: the parts look the same in all of them
      ColorRGBA _highlight;       //COLOR_HIGHLIGHT and COLOR_HIGHLIGHTTEXT: a combo box's open list marks rows with them
      ColorRGBA _highlightText;
      ColorRGBA _listFrame;       //COLOR_WINDOWFRAME: that list's edge
      unsigned _dpi = 96;
      float _scale = 1;           //_dpi over 96
      bool _followWindow = true;
      std::shared_ptr<ReyEngineFont> _previousFont; //a DPI change swaps the font mid-frame: a widget drawing may still hold the old one
      mutable double _lastDpiCheck = 0;
      void _applyDpi(unsigned dpi);
      void _followWindowDpi() const; //throttled
      static constexpr float NINE_SLICE_MARGIN = 8; //corners and edges a nine-sliced part keeps as painted, at 96 DPI
   };
}
#endif
