#include "Application.h"
#include "Window.h"
#include "Layout.h"
#include "Button.h"
#include "LineEdit.h"
#include "MenuBar.h"
#include "ScrollArea.h"
#include "ColorPicker.h"
#include "Tree.h"
#include "ComboBox.h"
#include "TabContainer.h"
#include "Group.h"
#include "RichTextEditor.h"
#include "FileBrowser.h"
#include "NativeTheme.h"
#include "TestHarness.h"

using namespace std;
using namespace ReyEngine;

//displays a single named color belonging to a theme
class ThemeMember : public Widget {
public:
   REYENGINE_OBJECT(ThemeMember)
   EVENT(EventSelected, 561234987003){}};
   static constexpr float HEIGHT = 26;
   ThemeMember(const std::string& text = "", ColorRGBA* color = nullptr)
   : _text(text)
   , _color(color)
   {}
   void setColorSource(const std::string& text, ColorRGBA* color){_text = text; _color = color;}
   [[nodiscard]] std::string getText() const {return _text;}
   [[nodiscard]] ColorRGBA* getColorSource() {return _color;}
   void setSelected(bool selected){_selected = selected;}
   [[nodiscard]] bool isSelected() const {return _selected;}
protected:
   Handled _unhandled_input(const InputEvent& e) override {
      if (auto mouseEvent = e.isMouse()){
         if (e.isEvent<InputEventMouseButton>()){
            auto& btnEvent = e.toEvent<InputEventMouseButton>();
            if (btnEvent.isDown && btnEvent.button == InputInterface::MouseButton::LEFT && mouseEvent.value()->isInside()){
               EventSelected event(this);
               publish(event);
               return this;
            }
         }
      }
      return nullptr; //everything else (including right clicks) falls through to the explorer
   }
   void render2D(RenderContext&) const override {
      if (!_color) return;
      const auto& palette = theme->palette;
      auto& font = theme->font;
      auto row = getSizeRect();
      if (_selected) theme->drawBox(row, palette.selection, palette.accent);
      else if (isHovered()) drawRectangleRounded(row, Theme::roundness(row, theme->metrics.radius), theme->metrics.segments, palette.hoverRow);
      //a swatch of the color, then its name, then its hex value at the right
      static constexpr float SWATCH = 14;
      Rect<float> swatch = {8, (row.height - SWATCH) / 2, SWATCH, SWATCH};
      theme->drawBox(swatch, *_color, ColorRGBA(0, 0, 0, 46), 3);
      float textY = (row.height - font->size) / 2;
      drawText(_text, {swatch.x + SWATCH + 8, textY}, font, palette.text, font->size, font->spacing);
      char hex[16];
      snprintf(hex, sizeof(hex), "#%02X%02X%02X", _color->r, _color->g, _color->b);
      auto hexWidth = measureText(hex, font).x;
      drawText(hex, {row.width - hexWidth - 8, textY}, font, palette.textMuted, font->size, font->spacing);
   }
private:
   std::string _text;
   ColorRGBA* _color = nullptr; //points into the theme, so edits to the theme show up live
   bool _selected = false;
};

class ThemeExplorer : public Widget {
public:
   REYENGINE_OBJECT(ThemeExplorer)
   EVENT_ARGS(EventSelectionChanged, 561234987004, const std::shared_ptr<ThemeMember>& member)
   , member(member)
   {}
      const std::shared_ptr<ThemeMember> member; //null when the selection was cleared
   };
   [[nodiscard]] std::shared_ptr<ThemeMember> getSelected() const {return _selectedMember;}
protected:
   void _init() override {
      auto& p = theme->palette;
      const std::pair<const char*, ColorRGBA*> members[] = {
         {"window",        &p.window},
         {"surface",       &p.surface},
         {"field",         &p.field},
         {"control",       &p.control},
         {"controlHover",  &p.controlHover},
         {"controlActive", &p.controlActive},
         {"border",        &p.border},
         {"borderStrong",  &p.borderStrong},
         {"text",          &p.text},
         {"textMuted",     &p.textMuted},
         {"textDisabled",  &p.textDisabled},
         {"disabledFill",  &p.disabledFill},
         {"accent",        &p.accent},
         {"accentHover",   &p.accentHover},
         {"onAccent",      &p.onAccent},
         {"selection",     &p.selection},
         {"hoverRow",      &p.hoverRow},
         {"danger",        &p.danger},
         {"tooltip",       &p.tooltip},
      };
      int i = 0;
      for (const auto& [text, color] : members){
         auto member = make_child<ThemeMember>("themeMember" + std::to_string(i++), text, color);
         subscribe<ThemeMember::EventSelected>(member, [this, member](const ThemeMember::EventSelected&){_select(member);});
         _members.push_back(member);
      }
      _layoutMembers();
      //size ourselves to our content so the enclosing scroll area can scroll it
      setMinHeight(_members.size() * (ThemeMember::HEIGHT + RECT_GAP) + 8);
      //track the scroll area's width (the scroll area does not size its content - our height stays our own)
      setAnchoring(Anchor::TOP_WIDTH);
   }
   void _on_rect_changed() override {
      if (!_has_inited) return;
      _layoutMembers();
   }
   Handled _unhandled_input(const InputEvent& e) override {
      //right clicking anywhere on the explorer clears the selection
      if (auto mouseEvent = e.isMouse()){
         if (e.isEvent<InputEventMouseButton>()){
            auto& btnEvent = e.toEvent<InputEventMouseButton>();
            if (btnEvent.isDown && btnEvent.button == InputInterface::MouseButton::RIGHT && mouseEvent.value()->isInside()){
               _select(nullptr);
               return this;
            }
         }
      }
      return nullptr;
   }
private:
   void _select(const std::shared_ptr<ThemeMember>& member){
      if (_selectedMember) _selectedMember->setSelected(false);
      _selectedMember = member;
      if (_selectedMember) _selectedMember->setSelected(true);
      EventSelectionChanged event(this, _selectedMember);
      publish(event);
   }
   std::shared_ptr<ThemeMember> _selectedMember;
   static constexpr float RECT_GAP = 1.0;
   void _layoutMembers(){
      static constexpr float INSET = 4; //off the scroll area's rounded edges
      float y = INSET;
      for (auto& member : _members){
         member->setRect(INSET, y, std::max(0.0f, getWidth() - INSET * 2), ThemeMember::HEIGHT);
         y += ThemeMember::HEIGHT + RECT_GAP;
      }
   }
   std::vector<std::shared_ptr<ThemeMember>> _members;
};

//the theme's colors by name, as the explorer lists them
static std::vector<std::pair<std::string, ColorRGBA*>> paletteColors(Theme& theme) {
   auto& p = theme.palette;
   return {
      {"window", &p.window}, {"surface", &p.surface}, {"field", &p.field}, {"control", &p.control},
      {"controlHover", &p.controlHover}, {"controlActive", &p.controlActive}, {"border", &p.border},
      {"borderStrong", &p.borderStrong}, {"text", &p.text}, {"textMuted", &p.textMuted}, {"textDisabled", &p.textDisabled},
      {"disabledFill", &p.disabledFill}, {"accent", &p.accent}, {"accentHover", &p.accentHover}, {"onAccent", &p.onAccent},
      {"selection", &p.selection}, {"hoverRow", &p.hoverRow}, {"danger", &p.danger}, {"tooltip", &p.tooltip},
   };
}

int main(int argc, char** argv) {
   auto testOptions = TestHarness::parse(argc, argv);
   //--native-theme: draw with the platform's own theme engine, where one was built (see NativeTheme.h)
   // --native-dpi <dpi>: with it, size it for that DPI (96 is 100%) instead of following the window's
   bool nativeTheme = false;
   unsigned nativeDpi = 0;
   for (int i = 1; i < argc; i++) {
      if (strcmp(argv[i], "--native-theme") == 0) nativeTheme = true;
      else if (strcmp(argv[i], "--native-dpi") == 0 && i + 1 < argc) nativeDpi = (unsigned)std::stoi(argv[++i]);
   }


   auto& window = Application::createWindowPrototype("UITest", 1920, 1080, {WindowFlags::RESIZE}, 60)->createWindow();
   auto root = window.getCanvas();
   if (nativeTheme) {
#ifdef REY_NATIVE_THEME_WIN32
      root->setTheme(std::make_shared<NativeWindowsTheme>("NativeWindowsTheme", nativeDpi)); //before any children, which take their parent's theme
#else
      Logger::warn() << "--native-theme: no native theme is built for this platform; using the default" << endl;
#endif
   }

   auto mainHLayout = make_child<Layout>(root, "mainVLayout", Layout::LayoutDir::HORIZONTAL);
   mainHLayout->getTheme().layoutMargin = 8;
   mainHLayout->getTheme().widgetPadding = {8,8,8,8};
   mainHLayout->setAnchoring(ReyEngine::Anchor::FILL);
   auto vlayoutl = make_child<Layout>(mainHLayout, "vlayoutl", Layout::LayoutDir::VERTICAL);
   auto vlayoutm1 = make_child<Layout>(mainHLayout, "vlayoutm1", Layout::LayoutDir::VERTICAL);
   auto vlayoutm2 = make_child<Layout>(mainHLayout, "vlayoutm2", Layout::LayoutDir::VERTICAL);
   auto vlayoutr = make_child<Layout>(mainHLayout, "vlayoutr", Layout::LayoutDir::VERTICAL);

   //add each widget type
   auto menuBar = make_child<MenuBar>(vlayoutm1, "menubar");
   auto fileMenu = menuBar->createDropDown("File");
   fileMenu->push_back("Open file...", "this", "is", "some", "items");
   auto editMenu = menuBar->createDropDown("Edit");
   editMenu->push_back("Undo", "Redo", "Cut", "Copy", "Paste");

   auto scrollArea = vlayoutl->make_child<ScrollArea>("scrollArea");
   auto themeExplorer = scrollArea->make_child<ThemeExplorer>("themeExplorer");
   auto colorPicker = vlayoutl->make_child<ColorPicker>("colorPicker");


   //widgets
   auto pushbutton = make_child<PushButton>(vlayoutm1, "pushbutton");
   auto toggleButton = make_child<ToggleButton>(vlayoutm1, "toggleButton");
   auto lineEditHLayout = make_child<Layout>(vlayoutm1, "lineEditHLayout", Layout::LayoutDir::HORIZONTAL);
   auto lineEdit = make_child<LineEdit>(lineEditHLayout, "lineedit", "LineEdit");
   auto checkbox = make_child<CheckBox>(lineEditHLayout, "checkbox", "Enabled");
   checkbox->setChecked(true);
   auto comboHLayout = make_child<Layout>(vlayoutm1, "comboHLayout", Layout::LayoutDir::HORIZONTAL);
   auto combobox = make_child<ComboBox<int>>(comboHLayout, "combobox");
   combobox->addItems({"First item", "Second item", "Third item", "Fourth item"});
   auto uncheckedBox = make_child<CheckBox>(comboHLayout, "uncheckedBox", "Unchecked");
   auto disabledHLayout = make_child<Layout>(vlayoutm1, "disabledHLayout", Layout::LayoutDir::HORIZONTAL);
   auto disabledButton = make_child<PushButton>(disabledHLayout, "disabledButton", "Disabled");
   disabledButton->setEnabled(false);
   auto disabledCombo = make_child<ComboBox<int>>(disabledHLayout, "disabledCombo");
   disabledCombo->addItems({"Disabled"});
   disabledCombo->setEnabled(false);

   //rows of widgets: as tall as the theme's rows want, with room around them (the native theme's grow with the DPI)
   const float ROW_HEIGHT = std::max(30.0f, std::round(root->getTheme().metrics.rowHeight * 1.4f));
   for (auto& child : vlayoutm1->getChildren()){
      child->as<Widget>().value()->setMaxHeight(ROW_HEIGHT);
   }

   //a scroll area with content too big both ways, for both scroll bars and their corner
   auto bothWaysScroll = make_child<ScrollArea>(vlayoutm1, "bothWaysScroll");
   bothWaysScroll->setMaxHeight(200);
   auto bigButton = bothWaysScroll->make_child<PushButton>("bigButton", "Content bigger than its scroll area");
   bigButton->setRect(10, 10, 700, 400);

   //extra functionality for widgets
   auto cbLineEditDisabled = [lineEdit](const CheckBox::ButtonToggleEvent& e){
      lineEdit->setEnabled(e.button().getDown());
   };
   lineEdit->subscribe<CheckBox::ButtonToggleEvent>(checkbox, cbLineEditDisabled);

   //selecting a theme member loads its color into the color picker (without publishing,
   // so loading a color doesn't immediately write it back)
   colorPicker->subscribe<ThemeExplorer::EventSelectionChanged>(themeExplorer, [colorPicker](const ThemeExplorer::EventSelectionChanged& e){
      if (e.member && e.member->getColorSource()){
         colorPicker->setColor(*e.member->getColorSource(), false);
      }
   });
   //changing the color in the picker writes through to the selected style role's color,
   // which every widget sharing the theme reflects on the next frame
   themeExplorer->subscribe<ColorPicker::EventColorChanged>(colorPicker, [themeExplorer](const ColorPicker::EventColorChanged& e){
      if (auto selected = themeExplorer->getSelected()){
         if (auto color = selected->getColorSource()){
            *color = e.color;
         }
      }
   });


   auto nowSteady = [](){return std::chrono::steady_clock::now();};

   //tabs: a tree in columns on one, a group and a text editor on the other
   auto tabs = make_child<TabContainer>(vlayoutm2, "tabs");
   auto filesTree = make_child<Tree>(tabs, "Files");
   filesTree->setColumns({{.title = "Name", .stretch = true}, {.title = "Size", .width = 80, .align = Tree::Column::Align::RIGHT}, {.title = "Type", .width = 100}});
   {
      auto filesRoot = filesTree->setRoot(Tree::createItem("files"));
      filesTree->setHideRoot(true);
      auto addFile = [](TreeItem* parent, const std::string& name, const std::string& size, const std::string& type){
         auto item = parent->push_back(Tree::createItem(name));
         item->setCell(1, size);
         item->setCell(2, type);
         return item;
      };
      auto src = addFile(filesRoot, "src", "", "Folder");
      src->setExpanded(true);
      addFile(src, "main.cpp", "4 KB", "C++ source");
      addFile(src, "theme.h", "2 KB", "C++ header");
      auto docs = addFile(filesRoot, "docs", "", "Folder");
      addFile(docs, "readme.md", "1 KB", "Markdown");
      addFile(filesRoot, "notes.txt", "12 KB", "Text");
      filesTree->setSort(0, Tree::SortOrder::ASCENDING);
   }
   auto optionsLayout = make_child<Layout>(tabs, "Options", Layout::LayoutDir::VERTICAL);
   auto optionsGroup = make_child<Group>(optionsLayout, "optionsGroup", "Options");
   optionsGroup->setMaxHeight(110);
   make_child<CheckBox>(optionsGroup, "wrapCheck", "Wrap lines")->setChecked(true);
   make_child<CheckBox>(optionsGroup, "spellCheck", "Check spelling");
   auto editor = make_child<RichTextEditor>(optionsLayout, "editor", std::make_shared<TrString>());
   editor->setText("A text editor.\nIt draws its field from the theme too.");

   //tree test
   auto populate = vlayoutr->make_child<PushButton>("populate");
   populate->setMaxHeight(ROW_HEIGHT);
   constexpr size_t ITEM_COUNT = 100000;
   auto treeTest = vlayoutr->make_child<Tree>("tree");
   auto treeRoot = treeTest->setRoot(Tree::createItem("root"));
   //a few levels to open and shut, the first open
   for (auto folder : {"Documents", "Pictures", "Music"}) {
      auto item = Tree::createItem(folder);
      for (auto sub : {"2025", "2026"}) {
         auto year = Tree::createItem(sub);
         for (auto leaf : {"notes.txt", "draft.txt"}) year->push_back(Tree::createItem(leaf));
         item->push_back(std::move(year));
      }
      item->setExpanded(treeRoot->getChildren().empty());
      treeRoot->push_back(std::move(item));
   }
   treeRoot->setExpanded(true);

   auto work = [&](const auto& e) {
      for (int i=0; i<ITEM_COUNT; i++) {
         auto start = nowSteady();
         auto txt = "item" + to_string(i);
         {
            auto item = Tree::createItem(txt);
            treeRoot->push_back(std::move(item));
         }
         auto dt = nowSteady() - start;
         // Logger::info() << "Adding item " << txt << " took "  << std::chrono::duration_cast<std::chrono::microseconds>(dt).count() << " us" << endl;
      }
   };

   populate->subscribe<PushButton::ButtonPressEvent>(populate, work);



   //the file browser, opened from File > Open file...: made last so it draws over everything, and modal while open
   auto fileBrowser = make_child<FileBrowser>(root, "fileBrowser");
   auto placeFileBrowser = [fileBrowser, root](){
      Size<float> size = {std::min(900.0f, root->getWidth() - 40), std::min(640.0f, root->getHeight() - 40)};
      fileBrowser->setRect({std::round((root->getWidth() - size.x) / 2), std::round((root->getHeight() - size.y) / 2), size.x, size.y});
   };
   fileBrowser->subscribe<DropDownMenu::EventItemSelected>(fileMenu, [fileBrowser, placeFileBrowser](const DropDownMenu::EventItemSelected& e){
      if (e.item->getText() != "Open file...") return;
      placeFileBrowser();
      fileBrowser->open();
   });
   fileBrowser->subscribe<FileBrowser::EventOk>(fileBrowser, [](const FileBrowser::EventOk& e){
      if (auto path = e.getPath()) Logger::info() << "File browser: chose " << path->str() << endl;
   });

   // replays (F9 saves one), and with --test-port a test port, with "theme" to read and set the colors
   if (auto server = TestHarness::setup(window, testOptions, "themeTest")) {
      server->addCommand("theme", "theme [<color> [#RRGGBB[AA]]]: every palette color, or one, or set one", [root](const std::vector<std::string>& args) {
         auto colors = paletteColors(root->getTheme());
         auto hex = [](const ColorRGBA& c){
            char text[16];
            snprintf(text, sizeof(text), "#%02X%02X%02X%02X", c.r, c.g, c.b, c.a);
            return std::string(text);
         };
         std::string out;
         for (auto& [name, color] : colors) {
            if (!args.empty() && args[0] != name) continue;
            if (args.size() == 2) {
               auto text = args[1].starts_with("#") ? args[1].substr(1) : args[1];
               if (text.size() != 6 && text.size() != 8) throw std::runtime_error("expected #RRGGBB or #RRGGBBAA");
               auto value = std::stoul(text, nullptr, 16);
               if (text.size() == 6) value = (value << 8) | 0xFF;
               *color = ColorRGBA((int)(value >> 24) & 0xFF, (int)(value >> 16) & 0xFF, (int)(value >> 8) & 0xFF, (int)value & 0xFF);
            }
            out += name + " " + hex(*color) + "\n";
         }
         if (out.empty()) throw std::runtime_error("no color named " + args[0]);
         return out;
      });
#ifdef REY_NATIVE_THEME_WIN32
      server->addCommand("partcache", "partcache: how many painted parts the native theme holds as textures", [root](const std::vector<std::string>&) {
         auto native = dynamic_cast<const NativeWindowsTheme*>(&root->getTheme());
         if (!native) throw std::runtime_error("not using the native theme (start with --native-theme)");
         return std::to_string(native->texturesHeld()) + "\n";
      });
#endif
   }

   //exec
   window.exec();

}