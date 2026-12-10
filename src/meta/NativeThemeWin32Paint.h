#pragma once
// The Win32 half of NativeWindowsTheme: paints parts with UxTheme into plain pixel buffers.
// Kept apart from the engine's headers: windows.h and raylib can't share a translation unit
// (Rectangle, DrawText, CloseWindow, LoadImage...), so this header uses neither.
#include <cstdint>
#include <string>
#include <vector>
#include "ThemeParts.h"

// Everything that has a size takes the DPI to give it at: 96 is 100%.
namespace ReyEngine::NativeWin32 {
   /// straight (not premultiplied) RGBA, top row first
   struct Pixels {
      int width = 0;
      int height = 0;
      std::vector<uint8_t> rgba;
      [[nodiscard]] bool empty() const {return rgba.empty();}
   };

   /// Paints the part as Windows would at width x height. Empty when the system's theme can't draw it.
   Pixels paintPart(Style::Part, const Style::PartState&, int width, int height, unsigned dpi);

   /// The part's own size, for parts drawn at one (checkboxes, tree expanders, sort arrows); false otherwise.
   bool naturalSize(Style::Part, const Style::PartState&, unsigned dpi, int& width, int& height);
   /// The size of the bitmap the theme has for such a part at the DPI. Smaller than naturalSize when the theme has
   /// no bitmap for the DPI (it only loads those for the DPI the user signed in at) and would stretch a smaller one.
   bool bitmapSize(Style::Part, const Style::PartState&, unsigned dpi, int& width, int& height);

   /// Whether the system's theme has the part
   bool hasPart(Style::Part);

   struct RGB {uint8_t r, g, b;};
   /// the color the theme gives text on the part, when it gives one
   bool textColor(Style::Part, const Style::PartState&, RGB& out);

   /// the system colors the palette is built from
   struct SystemColors {
      RGB face;          //COLOR_BTNFACE: dialogs and controls
      RGB window;        //COLOR_WINDOW: text fields and lists
      RGB windowText;    //COLOR_WINDOWTEXT
      RGB grayText;      //COLOR_GRAYTEXT
      RGB highlight;     //COLOR_HIGHLIGHT
      RGB highlightText; //COLOR_HIGHLIGHTTEXT
      RGB shadow;        //COLOR_BTNSHADOW
      RGB darkShadow;    //COLOR_3DDKSHADOW
      RGB infoBack;      //COLOR_INFOBK: tooltips
      RGB infoText;      //COLOR_INFOTEXT
      RGB windowFrame;   //COLOR_WINDOWFRAME: the edge of a combo box's open list
   };
   SystemColors systemColors();

   /// the font Windows uses for dialogs and controls (the message font)
   struct SystemFont {
      std::string file;  //the font file, when one could be found
      int pixelHeight = 0; //its whole height, ascent and descent: what raylib's LoadFontEx calls its size
   };
   SystemFont systemFont(unsigned dpi);

   int scrollbarWidth(unsigned dpi);  //SM_CXVSCROLL
   int minThumbSize(unsigned dpi);    //SM_CYVTHUMB

   /// the DPI of the monitor a window (an HWND) is on; the system's if it can't say. 96 before Windows 10.
   unsigned windowDpi(void* window);
}
