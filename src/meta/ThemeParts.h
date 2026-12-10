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
      MenuBar,          //a menu bar's background
      MenuBarItem,      //one entry on it: hot when pointed at, pressed while its menu is open
      MenuPopup,        //a drop down menu's background and edge
      MenuPopupItem,    //one entry in it (only drawn when hot)
      PopupList,        //a ComboBox's open list: background and edge
      PopupListItem,    //one row in it (only drawn when hot)
      ListItem,         //a row in a tree or list (only drawn when hot or selected)
      TreeExpander,     //the open/closed mark of a tree item that has children: checked = open. Drawn at its natural size
      HeaderItem,       //a column header
      HeaderSortArrow,  //a sorted column's arrow: checked = ascending. Drawn at its natural size
      TabItem,          //a tab: selected = the current one
      TabPane,          //the box the current tab's content sits in
      GroupBox,         //a group's frame, whole: the widget clips out its title
      ToolButton,       //a flat button, as on a toolbar: nothing at rest, a face when hot or pressed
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
      bool selected = false;
      [[nodiscard]] unsigned bits() const {
         return (disabled ? 1u : 0) | (hot ? 2u : 0) | (pressed ? 4u : 0) | (focused ? 8u : 0) | (checked ? 16u : 0)
              | (ownerHot ? 32u : 0) | (selected ? 64u : 0);
      }
   };
}
