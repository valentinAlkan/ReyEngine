#pragma once
// The pieces of a widget a theme can draw whole: a widget asks its theme to draw one (see Theme::drawPart)
// and draws it itself only when the theme says it didn't.
// No includes on purpose: the native themes' platform code (which can't see the engine's headers) uses it too.

namespace ReyEngine::Style {
   enum class Part {
      PushButton,       //a button's face and edge; ToggleButtons too, held down while toggled
      CheckBox,         //just the box (drawn at its natural size, centered in the rect it is given)
      TextField,        //a LineEdit's background and edge
      ComboField,       //a closed ComboBox's whole face
      ComboDropButton,  //the arrow at a ComboBox's right end, drawn over its ComboField
      Frame,            //the sunken edge around a list or scroll area, with its background
      ScrollArrowUp, ScrollArrowDown, ScrollArrowLeft, ScrollArrowRight,
      ScrollTrackV, ScrollTrackH,   //the whole track; the thumb is drawn over it
      ScrollThumbV, ScrollThumbH,
      COUNT
   };

   /// What a part is showing. A theme uses what it knows how to show and ignores the rest.
   struct PartState {
      bool disabled = false;
      bool hot = false;       //the pointer is over this part
      bool pressed = false;   //held down (or toggled on, for a ToggleButton)
      bool focused = false;
      bool checked = false;
      bool ownerHot = false;  //the pointer is over the widget the part belongs to (scroll bars light their arrows)
      [[nodiscard]] unsigned bits() const {
         return (disabled ? 1u : 0) | (hot ? 2u : 0) | (pressed ? 4u : 0) | (focused ? 8u : 0) | (checked ? 16u : 0) | (ownerHot ? 32u : 0);
      }
   };
}
