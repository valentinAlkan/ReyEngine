#pragma once
#include "Theme.h"

// Themes that draw widgets with the platform's own theme engine, so they look the way the system draws its own
// controls. Each exists only where it is built: test for its macro before naming it.
//    REY_NATIVE_THEME_WIN32 - NativeWindowsTheme (UxTheme), when REY_ENABLE_NATIVE_THEME is on and building for Windows

#ifdef REY_NATIVE_THEME_WIN32
namespace ReyEngine {
   /// Draws parts with UxTheme, and takes its palette, font and scroll bar sizes from the system's settings.
   /// Parts are painted once per state and size, then drawn as textures.
   class NativeWindowsTheme : public Theme {
   public:
      NativeWindowsTheme(const std::string& instanceName = "NativeWindowsTheme");
      bool drawPart(Style::Part, const Style::PartState&, const Rect<float>&) const override;
      [[nodiscard]] bool hasPart(Style::Part) const override;
      [[nodiscard]] ColorRGBA partTextColor(Style::Part, const Style::PartState&) const override;
      /// how many painted parts it is holding as textures
      [[nodiscard]] size_t texturesHeld() const;
   protected:
      std::shared_ptr<Theme> _clone() const override {return std::shared_ptr<Theme>(new NativeWindowsTheme(*this));}
      NativeWindowsTheme(const NativeWindowsTheme&) = default;
   private:
      struct Cache;
      std::shared_ptr<Cache> _cache; //shared with copies: the parts look the same in all of them
      ColorRGBA _highlight;       //COLOR_HIGHLIGHT and COLOR_HIGHLIGHTTEXT: a combo box's open list marks rows with them
      ColorRGBA _highlightText;
      ColorRGBA _listFrame;       //COLOR_WINDOWFRAME: that list's edge
      float _scale = 1;           //the system's DPI over 96
      static constexpr float NINE_SLICE_MARGIN = 8; //corners and edges a nine-sliced part keeps as painted, at 96 DPI
   };
}
#endif
