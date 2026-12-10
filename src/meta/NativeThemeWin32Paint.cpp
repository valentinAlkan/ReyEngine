// Built only on Windows (see REY_ENABLE_NATIVE_THEME in CMakeLists.txt). Never include an engine header here.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>
#include <algorithm>
#include <cstring>
#include <map>
#include "NativeThemeWin32Paint.h"

using namespace ReyEngine;
using namespace ReyEngine::NativeWin32;
using Style::Part;

namespace {
   /// A function Windows 10 added, looked up rather than linked so the program still starts on older Windows
   /// (where it's null, and things are drawn at 96 DPI)
   template <typename F>
   F newerApi(const wchar_t* dll, const char* name) {
      auto module = GetModuleHandleW(dll);
      if (!module) module = LoadLibraryW(dll);
      return module ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
   }
   using OpenThemeDataForDpiFn = HTHEME (WINAPI*)(HWND, LPCWSTR, UINT);
   using GetSystemMetricsForDpiFn = int (WINAPI*)(int, UINT);
   using SystemParametersInfoForDpiFn = BOOL (WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
   using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
   using GetDpiForSystemFn = UINT (WINAPI*)();
   const auto openThemeDataForDpi = newerApi<OpenThemeDataForDpiFn>(L"uxtheme.dll", "OpenThemeDataForDpi");
   const auto getSystemMetricsForDpi = newerApi<GetSystemMetricsForDpiFn>(L"user32.dll", "GetSystemMetricsForDpi");
   const auto systemParametersInfoForDpi = newerApi<SystemParametersInfoForDpiFn>(L"user32.dll", "SystemParametersInfoForDpi");
   const auto getDpiForWindow = newerApi<GetDpiForWindowFn>(L"user32.dll", "GetDpiForWindow");
   const auto getDpiForSystem = newerApi<GetDpiForSystemFn>(L"user32.dll", "GetDpiForSystem");

   /// a UxTheme class at a DPI, opened the first time it is asked for and kept for the life of the process
   HTHEME themeFor(const wchar_t* className, unsigned dpi = 96) {
      static std::map<std::pair<std::wstring, unsigned>, HTHEME> opened;
      std::pair<std::wstring, unsigned> key = {className, dpi};
      auto it = opened.find(key);
      if (it != opened.end()) return it->second;
      auto theme = openThemeDataForDpi ? openThemeDataForDpi(nullptr, className, dpi) : OpenThemeData(nullptr, className);
      opened[key] = theme;
      return theme;
   }
   int systemMetric(int index, unsigned dpi) {
      return getSystemMetricsForDpi ? getSystemMetricsForDpi(index, dpi) : GetSystemMetrics(index);
   }

   struct Layer {
      int part = 0;
      int state = 0;
   };
   /// what UxTheme calls the part: a class, and the parts painted one over the other to make it
   struct Native {
      const wchar_t* className = nullptr;
      Layer layers[2] = {};
      int count = 0;
      Native() = default;
      Native(const wchar_t* className, int part, int state): className(className), count(1) {layers[0] = {part, state};}
      Native(const wchar_t* className, Layer a, Layer b): className(className), count(2) {layers[0] = a; layers[1] = b;}
   };

   /// what UxTheme calls the part, in the state given. No class for parts UxTheme doesn't draw.
   Native lookup(Part part, const Style::PartState& s) {
      //the usual four states, which most parts number 1-4 in this order
      auto four = [&](){return s.disabled ? 4 : s.pressed ? 3 : s.hot ? 2 : 1;};
      switch (part) {
         case Part::PushButton:
            return {L"BUTTON", BP_PUSHBUTTON, s.disabled ? PBS_DISABLED : s.pressed ? PBS_PRESSED : s.hot ? PBS_HOT : s.focused ? PBS_DEFAULTED : PBS_NORMAL};
         case Part::CheckBox:
            return {L"BUTTON", BP_CHECKBOX, (s.checked ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL) + four() - 1};
         case Part::TextField:
            return {L"EDIT", EP_EDITBORDER_NOSCROLL, s.disabled ? EPSN_DISABLED : s.focused ? EPSN_FOCUSED : s.hot ? EPSN_HOT : EPSN_NORMAL};
         case Part::ComboField:
            return {L"COMBOBOX", CP_READONLY, four()};
         case Part::ComboDropButton:
            return {L"COMBOBOX", CP_DROPDOWNBUTTONRIGHT, four()};
         case Part::Frame:
            return {L"LISTBOX", LBCP_BORDER_NOSCROLL, s.disabled ? LBPSN_DISABLED : s.focused ? LBPSN_FOCUSED : s.hot ? LBPSN_HOT : LBPSN_NORMAL};
         case Part::ScrollArrowUp:
         case Part::ScrollArrowDown:
         case Part::ScrollArrowLeft:
         case Part::ScrollArrowRight: {
            //each direction has four states, then all four directions' "hover" (pointer elsewhere on the bar)
            int dir = (int)part - (int)Part::ScrollArrowUp;
            int state = dir * 4 + four();
            if (!s.disabled && !s.pressed && !s.hot && s.ownerHot) state = ABS_UPHOVER + dir;
            return {L"SCROLLBAR", SBP_ARROWBTN, state};
         }
         case Part::ScrollTrackV:
         case Part::ScrollTrackH:
         case Part::ScrollThumbV:
         case Part::ScrollThumbH: {
            static const int parts[] = {SBP_LOWERTRACKVERT, SBP_LOWERTRACKHORZ, SBP_THUMBBTNVERT, SBP_THUMBBTNHORZ};
            int state = four();
            if (state == SCRBS_NORMAL && s.ownerHot) state = SCRBS_HOVER;
            return {L"SCROLLBAR", parts[(int)part - (int)Part::ScrollTrackV], state};
         }
         case Part::MenuBar:
            return {L"MENU", MENU_BARBACKGROUND, MB_ACTIVE};
         case Part::MenuBarItem:
            return {L"MENU", MENU_BARITEM, s.disabled ? MBI_DISABLED : s.pressed ? MBI_PUSHED : s.hot ? MBI_HOT : MBI_NORMAL};
         case Part::MenuPopup:
            return {L"MENU", Layer{MENU_POPUPBACKGROUND, 0}, Layer{MENU_POPUPBORDERS, 0}};
         case Part::MenuPopupItem:
            return {L"MENU", MENU_POPUPITEM, s.disabled ? (s.hot ? MPI_DISABLEDHOT : MPI_DISABLED) : s.hot ? MPI_HOT : MPI_NORMAL};
         case Part::ListItem: {
            int state = s.disabled ? TREIS_DISABLED : s.selected ? (s.hot ? TREIS_HOTSELECTED : s.focused ? TREIS_SELECTED : TREIS_SELECTEDNOTFOCUS) : s.hot ? TREIS_HOT : TREIS_NORMAL;
            return {L"Explorer::TreeView", TVP_TREEITEM, state};
         }
         case Part::TreeExpander:
            if (s.hot) return {L"Explorer::TreeView", TVP_HOTGLYPH, s.checked ? HGLPS_OPENED : HGLPS_CLOSED};
            return {L"Explorer::TreeView", TVP_GLYPH, s.checked ? GLPS_OPENED : GLPS_CLOSED};
         case Part::HeaderItem:
            return {L"HEADER", HP_HEADERITEM, s.pressed ? HIS_PRESSED : s.hot ? HIS_HOT : HIS_NORMAL};
         case Part::HeaderSortArrow:
            return {L"HEADER", HP_HEADERSORTARROW, s.checked ? HSAS_SORTEDUP : HSAS_SORTEDDOWN};
         case Part::TabItem:
            return {L"TAB", TABP_TABITEM, s.disabled ? TIS_DISABLED : s.selected ? TIS_SELECTED : s.hot ? TIS_HOT : TIS_NORMAL};
         case Part::TabPane:
            return {L"TAB", TABP_PANE, 0};
         case Part::GroupBox:
            return {L"BUTTON", BP_GROUPBOX, s.disabled ? GBS_DISABLED : GBS_NORMAL};
         case Part::ToolButton:
            return {L"TOOLBAR", TP_BUTTON, s.disabled ? TS_DISABLED : s.pressed ? TS_PRESSED : s.hot ? TS_HOT : TS_NORMAL};
         default:
            return {};
      }
   }

   /// parts drawn at their own size rather than the rect they're given
   bool hasNaturalSize(Part part) {
      return part == Part::CheckBox || part == Part::TreeExpander || part == Part::HeaderSortArrow;
   }

   /// a 32 bit top-down bitmap to paint into
   struct Canvas {
      HDC dc = nullptr;
      HBITMAP bitmap = nullptr;
      HGDIOBJ previous = nullptr;
      uint32_t* bits = nullptr; //BGRA
      Canvas(int w, int h) {
         BITMAPINFO info = {};
         info.bmiHeader.biSize = sizeof(info.bmiHeader);
         info.bmiHeader.biWidth = w;
         info.bmiHeader.biHeight = -h; //top-down
         info.bmiHeader.biPlanes = 1;
         info.bmiHeader.biBitCount = 32;
         info.bmiHeader.biCompression = BI_RGB;
         dc = CreateCompatibleDC(nullptr);
         void* data = nullptr;
         bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
         bits = (uint32_t*)data;
         if (bitmap) previous = SelectObject(dc, bitmap);
      }
      ~Canvas() {
         if (previous) SelectObject(dc, previous);
         if (bitmap) DeleteObject(bitmap);
         if (dc) DeleteDC(dc);
      }
      [[nodiscard]] bool ok() const {return dc && bits;}
   };

   RGB rgb(COLORREF c) {return {GetRValue(c), GetGValue(c), GetBValue(c)};}
}

/////////////////////////////////////////////////////////////////////////////////////////
Pixels NativeWin32::paintPart(Part part, const Style::PartState& state, int width, int height, unsigned dpi) {
   Pixels out;
   if (width <= 0 || height <= 0) return out;
   auto native = lookup(part, state);
   if (!native.className) return out;
   auto theme = themeFor(native.className, dpi);
   if (!theme) return out;

   //UxTheme doesn't write alpha reliably (its GDI-drawn edges leave it at 0), so paint the part over black and
   //over white: how much the background shows through gives the alpha, and the copy over black the color.
   Canvas black(width, height), white(width, height);
   if (!black.ok() || !white.ok()) return out;
   size_t count = (size_t)width * height;
   std::fill(black.bits, black.bits + count, 0xFF000000u);
   std::fill(white.bits, white.bits + count, 0xFFFFFFFFu);
   RECT rect = {0, 0, width, height};
   for (int i = 0; i < native.count; i++) {
      auto& layer = native.layers[i];
      if (FAILED(DrawThemeBackground(theme, black.dc, layer.part, layer.state, &rect, nullptr))) return out;
      if (FAILED(DrawThemeBackground(theme, white.dc, layer.part, layer.state, &rect, nullptr))) return out;
   }
   GdiFlush();

   out.width = width;
   out.height = height;
   out.rgba.resize(count * 4);
   for (size_t i = 0; i < count; i++) {
      auto b = black.bits[i], w = white.bits[i];
      //per channel: white - black = (1 - alpha) * 255. Green is the most precise channel.
      int bg = (b >> 8) & 0xFF, wg = (w >> 8) & 0xFF;
      int alpha = std::clamp(255 - (wg - bg), 0, 255);
      auto unmultiply = [&](int c){return alpha ? (uint8_t)std::min(255, c * 255 / alpha) : (uint8_t)0;};
      out.rgba[i * 4 + 0] = unmultiply((b >> 16) & 0xFF);
      out.rgba[i * 4 + 1] = unmultiply(bg);
      out.rgba[i * 4 + 2] = unmultiply(b & 0xFF);
      out.rgba[i * 4 + 3] = (uint8_t)alpha;
   }
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWin32::naturalSize(Part part, const Style::PartState& state, unsigned dpi, int& width, int& height) {
   if (!hasNaturalSize(part)) return false;
   auto native = lookup(part, state);
   auto theme = native.className ? themeFor(native.className, dpi) : nullptr;
   if (!theme) return false;
   SIZE size = {};
   if (FAILED(GetThemePartSize(theme, nullptr, native.layers[0].part, native.layers[0].state, nullptr, TS_DRAW, &size))) return false;
   width = size.cx;
   height = size.cy;
   return width > 0 && height > 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWin32::bitmapSize(Part part, const Style::PartState& state, unsigned dpi, int& width, int& height) {
   if (!hasNaturalSize(part)) return false;
   auto native = lookup(part, state);
   auto theme = native.className ? themeFor(native.className, dpi) : nullptr;
   if (!theme) return false;
   SIZE size = {};
   if (FAILED(GetThemePartSize(theme, nullptr, native.layers[0].part, native.layers[0].state, nullptr, TS_TRUE, &size))) return false;
   width = size.cx;
   height = size.cy;
   return width > 0 && height > 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWin32::hasPart(Part part) {
   auto native = lookup(part, {});
   auto theme = native.className ? themeFor(native.className) : nullptr;
   return theme && IsThemePartDefined(theme, native.layers[0].part, 0);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool NativeWin32::textColor(Part part, const Style::PartState& state, RGB& out) {
   auto native = lookup(part, state);
   auto theme = native.className ? themeFor(native.className) : nullptr;
   if (!theme) return false;
   COLORREF color = 0;
   auto& layer = native.layers[native.count - 1];
   if (FAILED(GetThemeColor(theme, layer.part, layer.state, TMT_TEXTCOLOR, &color))) return false;
   out = rgb(color);
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
SystemColors NativeWin32::systemColors() {
   return {
      rgb(GetSysColor(COLOR_BTNFACE)),
      rgb(GetSysColor(COLOR_WINDOW)),
      rgb(GetSysColor(COLOR_WINDOWTEXT)),
      rgb(GetSysColor(COLOR_GRAYTEXT)),
      rgb(GetSysColor(COLOR_HIGHLIGHT)),
      rgb(GetSysColor(COLOR_HIGHLIGHTTEXT)),
      rgb(GetSysColor(COLOR_BTNSHADOW)),
      rgb(GetSysColor(COLOR_3DDKSHADOW)),
      rgb(GetSysColor(COLOR_INFOBK)),
      rgb(GetSysColor(COLOR_INFOTEXT)),
      rgb(GetSysColor(COLOR_WINDOWFRAME)),
   };
}

/////////////////////////////////////////////////////////////////////////////////////////
SystemFont NativeWin32::systemFont(unsigned dpi) {
   SystemFont out;
   NONCLIENTMETRICSW metrics = {};
   metrics.cbSize = sizeof(metrics);
   bool got = systemParametersInfoForDpi
            ? systemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)
            : SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
   if (!got) return out;
   //lfHeight is the em height; raylib sizes a font by its cell (ascent + descent), which Windows' metrics give
   out.pixelHeight = std::abs(metrics.lfMessageFont.lfHeight);
   if (auto font = CreateFontIndirectW(&metrics.lfMessageFont)) {
      auto dc = CreateCompatibleDC(nullptr);
      auto previous = SelectObject(dc, font);
      TEXTMETRICW text = {};
      if (GetTextMetricsW(dc, &text)) out.pixelHeight = text.tmHeight;
      SelectObject(dc, previous);
      DeleteDC(dc);
      DeleteObject(font);
   }
   //the face's file: the fonts folder keeps Segoe UI (the message font since Vista) as segoeui.ttf
   wchar_t windowsDir[MAX_PATH] = {};
   if (!GetWindowsDirectoryW(windowsDir, MAX_PATH)) return out;
   std::wstring face = metrics.lfMessageFont.lfFaceName;
   std::wstring file;
   if (face == L"Segoe UI") file = L"segoeui.ttf";
   else if (face == L"Tahoma") file = L"tahoma.ttf";
   if (file.empty()) return out;
   std::wstring path = std::wstring(windowsDir) + L"\\Fonts\\" + file;
   if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return out;
   int length = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
   std::string utf8(length > 0 ? length - 1 : 0, '\0');
   if (length > 0) WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8.data(), length, nullptr, nullptr);
   out.file = utf8;
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
int NativeWin32::scrollbarWidth(unsigned dpi) {return systemMetric(SM_CXVSCROLL, dpi);}
int NativeWin32::minThumbSize(unsigned dpi) {return systemMetric(SM_CYVTHUMB, dpi);}

/////////////////////////////////////////////////////////////////////////////////////////
unsigned NativeWin32::windowDpi(void* window) {
   unsigned dpi = 0;
   if (window && getDpiForWindow) dpi = getDpiForWindow((HWND)window);
   if (!dpi && getDpiForSystem) dpi = getDpiForSystem();
   return dpi ? dpi : 96;
}
