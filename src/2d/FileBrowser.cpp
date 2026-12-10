#include "FileBrowser.h"
#include "MiscTools.h"
#include "Label.h"

using namespace std;
using namespace ReyEngine;
using namespace FileSystem;

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::open() {
   setVisible(true);
   setModal(true);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::open(const ReyEngine::FileSystem::Directory& d) {
   open();
   if (d.isDirectory() && d.exists()) {
      setDirectoryAndClearHistory(d);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::close() {
   setVisible(false);
   setModal(false);
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<FileSystem::Directory> FileBrowser::getSystemDirs() {
   vector<Directory> retval;
   for (const auto& item : _systemBrowserTree->getRoot().value()->getChildren()){
      if (auto path = item->getMetaData<Path>(VAR_PATH)){
         if (path->isDirectory()){
            retval.push_back(path.value());
         }
      }
   }
   return retval;
}

namespace {
   /// "12 KB", the way Explorer shows sizes: whole kilobytes, rounded up
   std::string sizeText(uintmax_t bytes) {
      auto kb = (bytes + 1023) / 1024;
      std::string digits = std::to_string(kb);
      //thousands separators
      for (int i = (int)digits.size() - 3; i > 0; i -= 3) digits.insert((size_t)i, ",");
      return digits + " KB";
   }
   /// when a path was last written, as local time, and as seconds for sorting
   std::pair<std::string, int64_t> modifiedText(const std::filesystem::path& path) {
      std::error_code ec;
      auto written = std::filesystem::last_write_time(path, ec);
      if (ec) return {"", 0};
      auto asSystem = std::chrono::time_point_cast<std::chrono::system_clock::duration>(written - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
      auto time = std::chrono::system_clock::to_time_t(asSystem);
      std::tm local{};
      #ifdef _WIN32
      localtime_s(&local, &time);
      #else
      localtime_r(&time, &local);
      #endif
      char text[32];
      std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
      return {text, (int64_t)time};
   }
   /// what Explorer would call a file without a registered type: its extension, then "File"
   std::string typeText(const std::string& name) {
      auto dot = name.find_last_of('.');
      if (dot == std::string::npos || dot == 0 || dot + 1 == name.size()) return "File";
      auto ext = name.substr(dot + 1);
      for (auto& c : ext) c = (char)std::toupper((unsigned char)c);
      return ext + " File";
   }
   enum Column {NAME, MODIFIED, TYPE, SIZE};
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   //a dialog: the window color, an edge, and its title across the top
   drawRectangle(getSizeRect(), palette.window);
   drawRectangleLines(getSizeRect(), 1, palette.borderStrong);
   //the footer a shade apart from the body, as the system's dialogs have it
   drawRectangle(_footerRect, palette.surface);
   drawLine({{_footerRect.x, _footerRect.y}, {_footerRect.x + _footerRect.width, _footerRect.y}}, 1, palette.border);
   auto& font = theme->font;
   drawText(_title, {_titleRect.x, _titleRect.y + (_titleRect.height - font->size) / 2}, font, palette.text, font->size, font->spacing);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::NavButton::render2D(RenderContext&) const {
   const auto& palette = theme->palette;
   auto rect = getSizeRect();
   Style::PartState state;
   state.disabled = !getIsEnabled();
   state.hot = isHovered();
   state.pressed = getDown(); //held down (a nav button never toggles)
   if (!theme->drawPart(Style::Part::ToolButton, state, rect) && !state.disabled && (state.hot || state.pressed)) {
      drawRectangleRounded(rect, Theme::roundness(rect, theme->metrics.radius), theme->metrics.segments, state.pressed ? palette.controlActive : palette.hoverRow);
   }
   //the arrow: a shaft and a head, like the system's
   auto color = state.disabled ? palette.textDisabled : palette.text;
   auto c = rect.center();
   float len = std::round(std::min(rect.width, rect.height) * 0.22f);
   float head = std::round(len * 0.6f);
   float thick = std::max(1.0f, std::round(theme->metrics.borderWidth));
   switch (_arrow) {
      case Arrow::BACK:
         drawLine({{c.x - len, c.y}, {c.x + len, c.y}}, thick, color);
         drawLine({{c.x - len, c.y}, {c.x - len + head, c.y - head}}, thick, color);
         drawLine({{c.x - len, c.y}, {c.x - len + head, c.y + head}}, thick, color);
         break;
      case Arrow::FORWARD:
         drawLine({{c.x - len, c.y}, {c.x + len, c.y}}, thick, color);
         drawLine({{c.x + len, c.y}, {c.x + len - head, c.y - head}}, thick, color);
         drawLine({{c.x + len, c.y}, {c.x + len - head, c.y + head}}, thick, color);
         break;
      case Arrow::UP:
         drawLine({{c.x, c.y - len}, {c.x, c.y + len}}, thick, color);
         drawLine({{c.x, c.y - len}, {c.x - head, c.y - len + head}}, thick, color);
         drawLine({{c.x, c.y - len}, {c.x + head, c.y - len + head}}, thick, color);
         break;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_rect_changed(){
   if (!_directoryTree) return; //before _init
   //everything sized from the theme, so it grows with the font (and the DPI, with a native theme)
   const auto& metrics = theme->metrics;
   const float pad = std::round(metrics.padX * 1.5f);
   const float row = std::round(std::max(metrics.rowHeight, theme->font->size + metrics.padY * 2) * 1.2f);
   const auto size = getSize();

   //whole pixels throughout: a theme's parts are bitmaps, and one drawn half a pixel off loses rows of itself
   _titleRect = {pad, 0, std::round(size.x - pad * 2), row + std::round(pad / 2)};
   float y = _titleRect.y + _titleRect.height;

   //back, forward, up, then the address
   float x = pad;
   for (auto& btn : {_btnBack, _btnFwd, _btnUp}) {
      btn->setRect({x, y, row, row});
      x += row + 2;
   }
   _addrBar->setRect({x + pad / 2, y, size.x - pad - (x + pad / 2), row});
   y += row + pad;

   //the footer: file name and type, then the buttons
   const float buttonWidth = std::round(std::max(row * 3.4f, measureText("Cancel", theme->font).x + pad * 4));
   const float footerHeight = pad + row + pad + row + pad;
   _footerRect = {1, size.y - footerHeight, size.x - 2, footerHeight - 1};
   float fy = _footerRect.y + pad;
   auto labelWidth = std::ceil(measureText(_fileNameLabel->getText(), theme->font).x);
   const float typeWidth = std::round(std::min(size.x * 0.35f, buttonWidth * 2.6f));
   _fileNameLabel->setRect({pad, fy + std::round((row - theme->font->size) / 2), labelWidth, theme->font->size});
   float nameX = pad + labelWidth + pad;
   _fileName->setRect({nameX, fy, size.x - pad - typeWidth - pad - nameX, row});
   _typeCombo->setRect({size.x - pad - typeWidth, fy, typeWidth, row});
   fy += row + pad;
   _btnCancel->setRect({size.x - pad - buttonWidth, fy, buttonWidth, row});
   _btnOk->setRect({size.x - pad - buttonWidth - pad - buttonWidth, fy, buttonWidth, row});

   //the panes: places on the left, the folder's contents filling the rest
   const float bodyBottom = _footerRect.y - pad;
   const float placesWidth = std::round(std::clamp(size.x * 0.22f, row * 6, row * 9));
   _systemBrowserTree->setRect({pad, y, placesWidth, bodyBottom - y});
   _directoryTree->setRect({pad + placesWidth + pad, y, size.x - pad - (pad + placesWidth + pad), bodyBottom - y});
   //Name takes what the others leave. Their widths follow the font, but together they leave Name at least 40% of
   // the list, however large the font; once the user has dragged an edge, the widths are theirs.
   if (!_columnsUserSized) {
      const float wanted[] = {row * 5.4f, row * 4.2f, row * 3.4f};
      const float total = wanted[0] + wanted[1] + wanted[2];
      const float room = _directoryTree->getWidth() * 0.6f;
      const float scale = total > room && room > 0 ? room / total : 1;
      _directoryTree->setColumnWidth(MODIFIED, std::round(wanted[0] * scale));
      _directoryTree->setColumnWidth(TYPE, std::round(wanted[1] * scale));
      _directoryTree->setColumnWidth(SIZE, std::round(wanted[2] * scale));
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_init() {
   _btnBack = make_child<NavButton>(getNode(), "btnBack", NavButton::Arrow::BACK);
   _btnFwd = make_child<NavButton>(getNode(), "btnForward", NavButton::Arrow::FORWARD);
   _btnUp = make_child<NavButton>(getNode(), "btnUp", NavButton::Arrow::UP);
   _addrBar = make_child<AddrBar>(getNode(), "addrBar", _dir);

   _systemBrowserTree = make_child<Tree>(getNode(), "systemBrowserTree");
   _systemBrowserTree->setHideRoot(true);
   _systemBrowserTree->setAllowSelect(true);
   _systemBrowserTree->setSizeToContents(false); //we size the panes; they scroll what doesn't fit

   _directoryTree = make_child<Tree>(getNode(), "directoryTree");
   _directoryTree->setAllowSelect(true);
   _directoryTree->setHideRoot(true);
   _directoryTree->setSizeToContents(false);
   //folders first, whichever way a column sorts
   auto foldersFirst = [this](auto byKey){
      return [this, byKey](const TreeItem& a, const TreeItem& b){
         auto aPath = a.getMetaData<Path>(VAR_PATH), bPath = b.getMetaData<Path>(VAR_PATH);
         bool aDir = aPath && aPath->isDirectory(), bDir = bPath && bPath->isDirectory();
         if (aDir != bDir) return aDir;
         return byKey(a, b);
      };
   };
   auto byText = [](size_t column){
      return [column](const TreeItem& a, const TreeItem& b){
         auto at = a.getCellText(column), bt = b.getCellText(column);
         for (auto& c : at) c = (char)std::tolower((unsigned char)c);
         for (auto& c : bt) c = (char)std::tolower((unsigned char)c);
         return at < bt;
      };
   };
   auto byKey = [](size_t column){
      return [column](const TreeItem& a, const TreeItem& b){return a.getSortKey(column) < b.getSortKey(column);};
   };
   _directoryTree->setColumns({
      {.title = "Name", .stretch = true, .compare = foldersFirst(byText(NAME))},
      {.title = "Date modified", .width = 130, .compare = foldersFirst(byKey(MODIFIED))},
      {.title = "Type", .width = 100, .compare = foldersFirst(byText(TYPE))},
      {.title = "Size", .width = 80, .align = Tree::Column::Align::RIGHT, .compare = foldersFirst(byKey(SIZE))},
   });
   _directoryTree->setSort(NAME, Tree::SortOrder::ASCENDING);
   _directoryTree->subscribe<Tree::EventColumnResized>(_directoryTree, [this](const Tree::EventColumnResized&){_columnsUserSized = true;});

   _fileNameLabel = make_child<Label>(getNode(), "fileNameLabel", "File name:");
   _fileName = make_child<LineEdit>(getNode(), "fileName", "");
   _typeCombo = make_child<ComboBox<int>>(getNode(), "typeCombo");
   _refreshTypeCombo();
   _btnOk = make_child<PushButton>(getNode(), "btnOk", "Open");
   _btnCancel = make_child<PushButton>(getNode(), "btnCancel", "Cancel");
   _btnOk->setEnabled(false);

   _directoryTree->subscribe<Tree::EventItemSelected>(_directoryTree, [this](const Tree::EventItemSelected& e){_on_directory_item_selected(e);});
   _directoryTree->subscribe<Tree::EventItemDeselected>(_directoryTree, [this](const Tree::EventItemDeselected& e){_on_directory_item_deselected(e);});
   _directoryTree->subscribe<Tree::EventItemDoubleClicked>(_directoryTree, [this](const Tree::EventItemDoubleClicked& e){_on_directory_item_doubleClicked(e);});
   _systemBrowserTree->subscribe<Tree::EventItemSelected>(_systemBrowserTree, [this](const Tree::EventItemSelected& e){_on_system_item_selected(e);});
   _systemBrowserTree->subscribe<Tree::EventItemDeselected>(_systemBrowserTree, [this](const Tree::EventItemDeselected& e){_on_system_item_deselected(e);});
   _systemBrowserTree->subscribe<Tree::EventItemDoubleClicked>(_systemBrowserTree, [this](const Tree::EventItemDoubleClicked& e){_on_system_item_doubleClicked(e);});
   _addrBar->subscribe<AddrBar::EventAddrEntered>(_addrBar, [&](const AddrBar::EventAddrEntered& e){_on_addr_entered(e);});
   _btnOk->subscribe<PushButton::ButtonPressEvent>(_btnOk, [&](const PushButton::ButtonPressEvent& e){ _on_ok(e);});
   _btnCancel->subscribe<PushButton::ButtonPressEvent>(_btnCancel, [&](const PushButton::ButtonPressEvent& e){ _on_cancel(e);});
   _btnUp->subscribe<PushButton::ButtonPressEvent>(_btnUp, [&](const PushButton::ButtonPressEvent& e){ _on_up(e);});
   _btnFwd->subscribe<PushButton::ButtonPressEvent>(_btnFwd, [&](const PushButton::ButtonPressEvent& e){ _on_fwd(e);});
   _btnBack->subscribe<PushButton::ButtonPressEvent>(_btnBack, [&](const PushButton::ButtonPressEvent& e){ _on_back(e);});
   subscribe<LineEdit::EventTextEntered>(_fileName, [this](const LineEdit::EventTextEntered&){_on_file_name_entered();});
   subscribe<LineEdit::EventTextChanged>(_fileName, [this](const LineEdit::EventTextChanged& e){_btnOk->setEnabled(!e.newText.empty());});
   subscribe<ComboBox<int>::EventComboBoxItemSelected>(_typeCombo, [this](const ComboBox<int>::EventComboBoxItemSelected& e){
      //the first entry is the filter's types, when there is a filter; "All files" shows everything
      _enableFilter = !_fileTypesFilter.empty() && e.itemIndex == 0;
      refreshDirectoryContents();
   });

   //the places: the user's own folders, then the drives (or / elsewhere)
   {
      auto treeRoot = _systemBrowserTree->setRoot("places");
      auto addPlace = [&](const std::string& text, const std::string& dir){
         if (dir.empty() || !Directory(dir).exists()) return;
         auto item = treeRoot->push_back(text);
         item->setMetaData<Path>(VAR_PATH, dir);
      };
      auto home = CrossPlatform::getUserDir();
      for (const auto& folder : {"Desktop", "Documents", "Downloads", "Pictures", "Music", "Videos"}) {
         auto path = Path(home);
         path /= std::string(folder);
         addPlace(folder, path.str());
      }
      addPlace(Path(home).tail(), home);
      for (const auto& root : CrossPlatform::getRootFolders()) {
         auto text = root;
         #ifdef _WIN32
         //"C:\" as Explorer names a drive it doesn't know the label of
         if (text.size() >= 2 && text[1] == ':') text = "Drive (" + text.substr(0, 2) + ")";
         #endif
         addPlace(text, root);
      }
   }

   //try to set a default directory
   auto defaultDir = Directory(CrossPlatform::getUserLocalConfigDirApp());
   if (defaultDir.exists()) {
      _setCurrentDirectory(defaultDir);
   } else {
      _setCurrentDirectory(Directory(CrossPlatform::getUserDir()));
   }

   setMinSize(640, 420);
   setVisible(false);
   _on_rect_changed();
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled FileBrowser::_processInput(const InputEvent& event) {
   if (!getVisible()) return nullptr;
   auto mouse = event.isMouse();
   //while the title is held the dialog follows the mouse, ahead of anything under it, until the button comes up
   if (_dragGrab && mouse) {
      if (event.isEvent<InputEventMouseButton>() && !event.toEvent<InputEventMouseButton>().isDown) {
         _dragGrab.reset();
         return this;
      }
      //the mouse is where the grab point should be: move by the difference, in whole pixels
      auto delta = mouse.value()->getLocalPos() - _dragGrab.value();
      Pos<float> pos = getPos() + Pos<float>(std::round(delta.x), std::round(delta.y));
      //keep the title in reach: inside the parent, if there is one
      if (auto parent = getParentWidget()) {
         auto room = parent.value()->getSize();
         pos.x = std::clamp(pos.x, std::min(0.0f, room.x - getWidth()), std::max(0.0f, room.x - getWidth()));
         pos.y = std::clamp(pos.y, 0.0f, std::max(0.0f, room.y - _titleRect.height));
      }
      setPosition(pos);
      return this;
   }
   if (auto handled = Widget::_processInput(event)) return handled;
   //a press on the title (its row, wherever no child took it) grabs the dialog
   if (_draggable && mouse && mouse.value()->isInside() && event.isEvent<InputEventMouseButton>()) {
      const auto& button = event.toEvent<InputEventMouseButton>();
      auto local = mouse.value()->getLocalPos();
      if (button.button == InputInterface::MouseButton::LEFT && button.isDown && local.y < _titleRect.y + _titleRect.height) {
         _dragGrab = local;
         return this;
      }
   }
   return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_refreshTypeCombo() {
   _typeCombo->clear();
   if (!_fileTypesFilter.empty()) {
      std::string types;
      for (const auto& ext : _fileTypesFilter) {
         if (!types.empty()) types += ";";
         types += "*" + (ext.starts_with(".") ? ext : "." + ext);
      }
      _typeCombo->addItem("Files (" + types + ")");
   }
   _typeCombo->addItem("All files (*.*)");
   _typeCombo->setCurrentIndex(_enableFilter || _fileTypesFilter.empty() ? 0 : 1);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::refreshDirectoryContents() {
   _directoryTree->setRoot(_directoryTree->createItem(_dir.str(), std::make_optional(std::pair<std::string, Path>(VAR_PATH, _dir))));
   auto parentItem = _directoryTree->getRoot().value();
   auto contents = Directory(_dir).listContents();
   if (!contents.second.empty()) Directory::logfsError(Logger::error(), contents.second); //log errors
   for (const auto& entry : contents.first) {
      bool isDir = entry.isDirectory();
      if (!isDir && !entry.isRegularFile()) continue;
      auto name = entry.tail();
      //apply type filter
      if (!isDir && _enableFilter && !_fileTypesFilter.empty() && _fileTypesFilter[0] != "*") {
         bool showFile = false;
         for (const auto& ext: _fileTypesFilter) {
            if (name.ends_with(ext)) {
               showFile = true;
               break;
            }
         }
         if (!showFile) continue;
      }
      auto item = parentItem->push_back(_directoryTree->createItem(name));
      item->setMetaData<Path>(VAR_PATH, entry);
      auto [modified, modifiedSeconds] = modifiedText(entry.str());
      item->setCell(MODIFIED, modified, modifiedSeconds);
      if (isDir) {
         item->setCell(TYPE, "File folder");
      } else {
         item->setCell(TYPE, typeText(name));
         std::error_code ec;
         auto bytes = std::filesystem::file_size(entry.str(), ec);
         if (!ec) item->setCell(SIZE, sizeText(bytes), (int64_t)bytes);
      }
   }
   _directoryTree->resort();
   _fileName->setText("");
   _btnOk->setEnabled(false);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_directory_item_selected(const Tree::EventItemSelected& event) {
   //a file's name goes in the file name field; a folder is opened by a double click or Open
   auto path = event.item->getMetaData<Path>(VAR_PATH);
   if (path && path->isRegularFile()) _fileName->setText(event.item->getText());
   _btnOk->setEnabled(true);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_directory_item_deselected(const Tree::EventItemDeselected&) {
   _btnOk->setEnabled(!_fileName->getText().empty());
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_directory_item_doubleClicked(const Tree::EventItemDoubleClicked& e) {
   if (auto metaData = e.item->getMetaData<Path>(VAR_PATH)){
      auto dir = metaData.value();
      if (dir.isDirectory()){
         setCurrentDirectory(dir);
      } else {
         _accept(e.item);
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_system_item_selected(const Tree::EventItemSelected& event) {
   //a place opens with one click, as in the system's dialog
   if (auto path = event.item->getMetaData<Path>(VAR_PATH); path && path->isDirectory() && Directory(path.value()) != _dir) {
      setCurrentDirectory(path.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_system_item_deselected(const Tree::EventItemDeselected& event) {
//   Logger::info() << "Deselected item " << *event.item << endl;
//   _btnOk->setEnabled(false);
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_system_item_doubleClicked(const Tree::EventItemDoubleClicked& e) {
   if (auto metaData = e.item->getMetaData<Path>(VAR_PATH)){
      auto dir = metaData.value();
      if (dir.isDirectory()){
         setCurrentDirectory(dir);
      }
   }
}
/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_addr_entered(const AddrBar::EventAddrEntered& e) {
   Logger::info() << "Addr entered : " << e.addr << endl;
   //validate the addr
   auto newDir = FileSystem::Directory(e.addr);
   if (newDir.exists() && newDir.isDirectory()) {
      setCurrentDirectory(newDir);
   } else {
      setCurrentDirectory(_dir);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_up(const PushButton::ButtonPressEvent&) {
   if (auto parent = _dir.getParentDirectory()){
      setCurrentDirectory(parent.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_back(const PushButton::ButtonPressEvent&) {
   if (auto back = _history.back()){
      _setCurrentDirectory(back.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_fwd(const PushButton::ButtonPressEvent&) {
   if (auto fwd = _history.fwd()){
      _setCurrentDirectory(fwd.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_ok(const PushButton::ButtonPressEvent &) {
   //a typed name wins over the selection (they're the same when the name came from selecting)
   if (!_fileName->getText().empty()) {
      _on_file_name_entered();
      return;
   }
   if (auto selected = _directoryTree->getSelected()) {
      auto path = selected.value()->getMetaData<Path>(VAR_PATH);
      if (path && path->isDirectory()) setCurrentDirectory(path.value()); //Open on a folder goes into it
      else _accept(selected.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_accept(TreeItem* item) {
   close();
   publish(EventOk(this, item));
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_file_name_entered() {
   auto name = _fileName->getText();
   if (name.empty()) return;
   //a path of its own (a folder to go to), or a name in this folder
   Path typed(name);
   if (typed.isDirectory()) {
      setCurrentDirectory(typed);
      return;
   }
   for (const auto& item : _directoryTree->getRoot().value()->getChildren()) {
      if (item->getText() != name) continue;
      auto path = item->getMetaData<Path>(VAR_PATH);
      if (path && path->isDirectory()) setCurrentDirectory(path.value());
      else _accept(item.get());
      return;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::_on_cancel(const PushButton::ButtonPressEvent &) {
   close();
   publish(EventCancelled(this));
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::AddrBar::_init() {
   subscribe<LineEdit::EventTextEntered>(this, [&](const LineEdit::EventTextEntered& e){
      EventAddrEntered event(this, getText());
      publish(event);
   });
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::AddrBar::setDir(FileSystem::Directory& dir) {
   _currentDir = dir;
   setText(_currentDir.canonical());
}

/////////////////////////////////////////////////////////////////////////////////////////
void FileBrowser::AddrBar::render2D(RenderContext& ctx) const {
   LineEdit::render2D(ctx);
   if (_hoveredDirToken){
      auto& token = _hoveredDirToken.value();
      theme->drawOutline(token->highlightRect, theme->palette.borderStrong);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled FileBrowser::AddrBar::_unhandled_input(const ReyEngine::InputEvent& event) {
   auto handled = LineEdit::_unhandled_input(event);
   if (handled) return handled;

   switch (event.eventId){
      case InputEventKey::ID:
         auto keyEvent = event.toEvent<InputEventKey>();
         if (!keyEvent.isDown) return nullptr;
         switch (keyEvent.key){
            case InputInterface::KeyCode::KEY_ENTER:{
               if (isEditing()){
                  EventAddrEntered addrEntered(this, getText());
                  publish(addrEntered);
                  return this;}
               }
            default:
               break;
         }
   }
   //clicking on a directory token highlights it
   return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<FileSystem::Path> FileBrowser::extractPathFromItem(const ReyEngine::TreeItem* item) const {
   if (!item) return {};
   return item->getMetaData<Path>(VAR_PATH);
}