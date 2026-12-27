#pragma once
#include "ReyEngine.h"
#include "Platform.h"
#include "ThemeParts.h"

namespace ReyEngine {
   namespace Style{
      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      enum class Outline {
         NONE, LINE, SHADOW
      };

   //   /////////////////////////////////////////////////////////////////////////////////////////
   //   struct OutlineProperty : public EnumProperty<Outline, 3>{
   //      OutlineProperty(const std::string& instanceName,  Outline&& defaultvalue)
   //      : EnumProperty<Outline, 3>(instanceName, std::move(defaultvalue)),
   //      PROPERTY_DECLARE(color, ReyEngine::Colors::black),
   //      PROPERTY_DECLARE(thickness, 1.0)
   //      {}
   //      const EnumPair<Outline, 3>& getDict() const override {return dict;}
   //      static constexpr EnumPair<Outline, 3> dict = {
   //         ENUM_PAIR_DECLARE(Outline, NONE),
   //         ENUM_PAIR_DECLARE(Outline, LINE),
   //         ENUM_PAIR_DECLARE(Outline, SHADOW),
   //      };
   //      void registerProperties() override {
   //         registerProperty(color);
   //         registerProperty(thickness);
   //      }
   //      ReyEngine::ColorProperty color;
   //      FloatProperty thickness;
   //   };

      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      enum class Fill {
         NONE, SOLID, GRADIENT
      };
      /////////////////////////////////////////////////////////////////////////////////////////
      // The colors every widget draws with, each named for what it is used for.
      struct Palette {
         ColorRGBA window        {0xEE, 0xF0, 0xF3}; //canvas / app background
         ColorRGBA surface       {0xF8, 0xF9, 0xFB}; //panels, menubars, tab strips, headers
         ColorRGBA field         {0xFF, 0xFF, 0xFF}; //text inputs, checkbox boxes, trees, the content under tabs
         ColorRGBA control       {0xE6, 0xE9, 0xEE}; //button at rest
         ColorRGBA controlHover  {0xDC, 0xE0, 0xE7};
         ColorRGBA controlActive {0xCB, 0xD1, 0xDA}; //button held down
         ColorRGBA border        {0xC4, 0xC9, 0xD1}; //all thin outlines, separators, grid lines
         ColorRGBA borderStrong  {0x9A, 0xA1, 0xAC}; //hovered outlines, scroll grabbers
         ColorRGBA text          {0x1F, 0x23, 0x28};
         ColorRGBA textMuted     {0x6A, 0x71, 0x7C}; //labels, headers, placeholders
         ColorRGBA textDisabled  {0xA8, 0xAE, 0xB6};
         ColorRGBA disabledFill  {0xF0, 0xF1, 0xF3};
         ColorRGBA accent        {0x2F, 0x6F, 0xED}; //focus, checked, toggled, dragging
         ColorRGBA accentHover   {0x25, 0x5F, 0xD6};
         ColorRGBA onAccent      {0xFF, 0xFF, 0xFF}; //text and marks drawn on accent
         ColorRGBA selection     {0xCF, 0xDD, 0xFB}; //selected rows, selected text, open menus
         ColorRGBA hoverRow      {0xE8, 0xEC, 0xF2}; //hovered rows and menu entries
         ColorRGBA danger        {0xD9, 0x4F, 0x4F}; //close buttons, destructive actions
         ColorRGBA tooltip       {0x2B, 0x30, 0x37}; //tooltip background; its text is onAccent
      };

      /////////////////////////////////////////////////////////////////////////////////////////
      // The sizes every widget draws with
      struct Metrics {
         float radius = 4;       //corner radius in pixels
         float borderWidth = 1;
         float focusWidth = 2;
         float padX = 8;         //space between a widget's edge and its text
         float padY = 4;
         float rowHeight = 24;   //rows in trees, menus and lists
         float fontSize = 16;
         int segments = 8;       //per rounded corner
         float scrollbarWidth = 20;
         float minThumbSize = 20; //the shortest a scroll bar's thumb gets
         float frameWidth = 0;    //the edge a scroll area keeps its content and scroll bars inside
         float containerRadius = 6; //corners of things that hold other things: scroll areas, menus, trees, panels
         float checkSize = 16;      //a checkbox's box
         float dropButtonWidth = 20; //the arrow end of a combo box
      };

      /////////////////////////////////////////////////////////////////////////////////////////
      // How trees draw their rows' arrows (open: pointing down; shut: pointing right), and their indent
      struct ButtonLook {
         enum class Align {LEFT, CENTER, RIGHT};
         Align alignment = Align::CENTER;
         bool flat = false, indicator = false, trailingIcon = false;
         float iconSize = 20, iconGap = 10, hoverSeconds = 0;
      };

      struct SliderLook {
         enum class Appearance {SCROLLBAR, SLIDER, PROGRESS, SEGMENTED};
         Appearance appearance = Appearance::SCROLLBAR;
         bool reverse = false;
         float trackThickness = 5, grabberSize = 12, segmentSpacing = 3;
         int segments = 10;
         std::optional<bool> showGrabber, showNudgeButtons, showFill;
      };

      struct TreeLook {
         enum class Arrow {CHEVRON, TRIANGLE};
         Arrow arrow = Arrow::CHEVRON;
         float indent = 18;            //pixels a generation in; its arrow in the middle of it
         float arrowSize = 9;          //across its wide side
         float arrowThickness = 1.5f;  //a chevron's strokes (rounded at their ends and the bend)
         bool arrowMuted = true;       //the muted text colour (else the text's)
         /// lines from an open row's arrow down to its children: none, the selected row's only, or every open row's
         enum class Lines {NONE, SELECTED, ALL};
         Lines lines = Lines::NONE;
         ColorRGBA lineColor {0x9A, 0xA1, 0xAC, 0x80};
         float lineThickness = 1;
      };

      template <typename T>
      struct Margins {
         Margins() = default;
         Margins(const auto& iterable){*this = iterable;}
         Margins(const std::initializer_list<T>& init) {
             auto it = init.begin();
             if (init.size() >= 4) {
                value.w = *it++;  // left
                value.x = *it++;  // right
                value.y = *it++;  // top
                value.z = *it++;  // bottom
             }
         }
         Margins& operator=(std::initializer_list<T> init) {
            auto it = init.begin();
            if (init.size() >= 4) {
               value.w = *it++;
               value.x = *it++;
               value.y = *it++;
               value.z = *it++;
            }
            return *this;
         }
         int left(){return value.w;}
         int right(){return value.x;}
         int top(){return value.y;}
         int bottom(){return value.z;}
         void setLeft(T l){value.w = l;}
         void setRight(T r){value.x = r;}
         void setTop(T t){value.y = t;}
         void setBottom(T b){value.z = b;}
         void setAll(T a){value.w=a;value.x=a;value.y=a;value.z=a;}
         void operator=(const auto& iterable){value = iterable;}
      private:
          ReyEngine::Vec4<T> value;
      };

   //   struct CursorProperty : public Property<InputInterface::MouseCursor>{
   //      using Property<InputInterface::MouseCursor>::operator=;
   //      CursorProperty(const std::string& instanceName): Property<InputInterface::MouseCursor>(instanceName, PropertyTypes::Cursor, InputInterface::MouseCursor::DEFAULT){}
   //      std::string toString() const override {return std::to_string((int)value);}
   //      InputInterface::MouseCursor fromString(const std::string& data) override {return (InputInterface::MouseCursor)stoi(data);}
   //   };

      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      /////////////////////////////////////////////////////////////////////////////////////////
      // A syntax to define themes
      class Stylesheet {

      };
   }
   /////////////////////////////////////////////////////////////////////////////////////////
   /////////////////////////////////////////////////////////////////////////////////////////
   /////////////////////////////////////////////////////////////////////////////////////////
   //A theme, the underlying class that controls widgets' appearances
   class Theme {
   public:
      Theme(const std::string& instanceName = "DefaultTheme")
      : name(instanceName)
      {
         font = makeDefaultFont();
      }
      virtual ~Theme() = default;

      Style::Palette palette;
      Style::Metrics metrics;
      Style::TreeLook tree;
      Style::ButtonLook button;
      Style::SliderLook slider;
      std::shared_ptr<ReyEngineFont> heading, caption, monospace;
      bool textShadow = false;
      std::shared_ptr<ReyEngine::ReyEngineFont> font;
      float layoutMargin = 2; //only used by layouts - adds space BETWEEN all children
      Style::Margins<float> widgetPadding; //only used for anchoring - adds pixel buffer around our edges - this is usually the one you want
      InputInterface::MouseCursor cursor;
      std::string name;

      //Set the size of the font
      void setFontSize(float size){
         font->size = size;
      }
      std::shared_ptr<Theme> copy(const std::string& newThemeName){
         auto newTheme = _clone();
         newTheme->name = newThemeName;
         for (auto* role : {&newTheme->font, &newTheme->heading, &newTheme->caption, &newTheme->monospace})
            if (*role) *role = std::make_shared<ReyEngineFont>(**role);
         return newTheme;
      }

      /// Draws one whole part of a widget (see ThemeParts.h) the way this theme wants it, and says whether it did.
      /// This theme draws none: widgets draw their own from the palette and metrics. The native themes draw them
      /// with the platform's own theme engine.
      virtual bool drawPart(Style::Part, const Style::PartState&, const Rect<float>&) const {return false;}
      /// Whether drawPart draws this part. For widgets that lay themselves out differently when it does
      /// (a tree makes room for expander marks); others can just call drawPart.
      [[nodiscard]] virtual bool hasPart(Style::Part) const {return false;}
      /// The color of text drawn on a part this theme drew
      [[nodiscard]] virtual ColorRGBA partTextColor(Style::Part, const Style::PartState& state) const {
         return state.disabled ? palette.textDisabled : palette.text;
      }

      /// raylib's roundness (a fraction of the shorter side) that gives the rect corners of the given radius
      [[nodiscard]] static float roundness(const Rect<float>& r, float radius){
         auto shorter = std::min(r.width, r.height);
         if (shorter <= 0 || radius <= 0) return 0;
         return std::min(1.0f, radius * 2 / shorter);
      }
      /// a rounded box of the theme's radius (or the one given): filled, and outlined inside its edges
      void drawBox(const Rect<float>& r, const ColorRGBA& fill, const ColorRGBA& border, float radius = -1) const {
         if (radius < 0) radius = metrics.radius;
         drawRectangleRounded(r, roundness(r, radius), metrics.segments, fill);
         drawOutline(r, border, metrics.borderWidth, radius);
      }
      /// an outline drawn inside the rect's edges, with its outer corners of the theme's radius (or the one given)
      void drawOutline(const Rect<float>& r, const ColorRGBA& color, float thick = -1, float radius = -1) const {
         if (thick < 0) thick = metrics.borderWidth;
         if (radius < 0) radius = metrics.radius;
         auto inner = r.embiggen(-thick); //raylib draws rounded outlines outside the rect it is given
         if (inner.width <= 0 || inner.height <= 0) return;
         drawRectangleRoundedLines(inner, roundness(inner, std::max(0.0f, radius - thick)), metrics.segments, thick, color);
      }
      /// the accent ring drawn just inside a focused widget's edges
      void drawFocusRing(const Rect<float>& r, float radius = -1) const {
         drawOutline(r, palette.accent, metrics.focusWidth, radius);
      }

   protected:
      /// the UI font (RobotoFlex from the resources), loaded once and shared by every theme (each with its own copy, so
      /// sizes and colors stay per theme); raylib's built in font when the file can't be found
      std::shared_ptr<ReyEngineFont> makeDefaultFont() const {
         static std::weak_ptr<ReyEngineFont> loaded;
         std::shared_ptr<ReyEngineFont> retval;
         if (auto existing = loaded.lock()) {
            retval = std::make_shared<ReyEngineFont>(*existing);
         } else {
            std::string path = CrossPlatform::getFontsDir() + REYENGINE_FILESYSTEM_PATH_SEP + "RobotoFlex.ttf";
            retval = std::make_shared<ReyEngineFont>(path, (int)metrics.fontSize);
            loaded = retval;
         }
         //the built in font is a bitmap drawn at 20: scaled down it blurs
         retval->size = retval->isDefault ? 20 : metrics.fontSize;
         retval->spacing = retval->isDefault ? 1 : 0;
         retval->color = palette.text;
         retval->colorDisabled = palette.textDisabled;
         return retval;
      }
   protected:
      /// a copy of the same kind of theme: copy() renames it
      virtual std::shared_ptr<Theme> _clone() const {return std::shared_ptr<Theme>(new Theme(*this));}
      Theme(const Theme&) = default;
      Theme& operator=(const Theme&) = default;
   };
}

