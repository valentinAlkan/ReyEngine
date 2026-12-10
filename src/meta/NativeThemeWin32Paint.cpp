// Built only on Windows (see REY_ENABLE_NATIVE_THEME in CMakeLists.txt). Never include an engine header here.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <algorithm>
#include <cstring>
#include <map>
#include "NativeThemeWin32Paint.h"

using namespace ReyEngine;
using namespace ReyEngine::NativeWin32;
using Style::Part;

namespace {
   /// a UxTheme class, opened the first time it is asked for and kept for the life of the process
   HTHEME themeFor(const wchar_t* className) {
      static std::map<std::wstring, HTHEME> opened;
      auto it = opened.find(className);
      if (it != opened.end()) return it->second;
      auto theme = OpenThemeData(nullptr, className);
      opened[className] = theme;
      return theme;
   }

   struct Native {
      const wchar_t* className = nullptr;
      int part = 0;
      int state = 0;
   };

   /// what UxTheme calls the part, in the state given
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
         default:
            return {};
      }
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
Pixels NativeWin32::paintPart(Part part, const Style::PartState& state, int width, int height) {
   Pixels out;
   if (width <= 0 || height <= 0) return out;
   auto native = lookup(part, state);
   if (!native.className) return out;
   auto theme = themeFor(native.className);
   if (!theme) return out;

   //UxTheme doesn't write alpha reliably (its GDI-drawn edges leave it at 0), so paint the part over black and
   //over white: how much the background shows through gives the alpha, and the copy over black the color.
   Canvas black(width, height), white(width, height);
   if (!black.ok() || !white.ok()) return out;
   size_t count = (size_t)width * height;
   std::fill(black.bits, black.bits + count, 0xFF000000u);
   std::fill(white.bits, white.bits + count, 0xFFFFFFFFu);
   RECT rect = {0, 0, width, height};
   if (FAILED(DrawThemeBackground(theme, black.dc, native.part, native.state, &rect, nullptr))) return out;
   if (FAILED(DrawThemeBackground(theme, white.dc, native.part, native.state, &rect, nullptr))) return out;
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
bool NativeWin32::naturalSize(Part part, int& width, int& height) {
   if (part != Part::CheckBox) return false;
   auto native = lookup(part, {});
   auto theme = themeFor(native.className);
   if (!theme) return false;
   SIZE size = {};
   if (FAILED(GetThemePartSize(theme, nullptr, native.part, native.state, nullptr, TS_DRAW, &size))) return false;
   width = size.cx;
   height = size.cy;
   return width > 0 && height > 0;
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
   };
}

/////////////////////////////////////////////////////////////////////////////////////////
SystemFont NativeWin32::systemFont() {
   SystemFont out;
   NONCLIENTMETRICSW metrics = {};
   metrics.cbSize = sizeof(metrics);
   if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) return out;
   out.pixelHeight = std::abs(metrics.lfMessageFont.lfHeight);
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
int NativeWin32::scrollbarWidth() {return GetSystemMetrics(SM_CXVSCROLL);}
int NativeWin32::minThumbSize() {return GetSystemMetrics(SM_CYVTHUMB);}
