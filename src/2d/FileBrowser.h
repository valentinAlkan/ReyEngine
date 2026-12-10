#pragma once

#include "Tree.h"
#include "FileSystem.h"
#include "Button.h"
#include "LineEdit.h"  
#include "ComboBox.h"
#include "Label.h"
#include "ScrollArea.h"
#include "History.h"

namespace ReyEngine {
   /// A file picker laid out like the system's Open dialog: back/forward/up and the address on top, places down the
   /// left, the folder's contents in columns (name, date modified, type, size; folders first), and the file name,
   /// file type and Open/Cancel along the bottom. Drawn entirely from its theme, so it looks native with a native theme.
   class FileBrowser : public Widget {
   public:
      enum class SelectMode {SINGLE_FILE, SINGLE_DIR, MULTIPLE_DIR, MULTIPLE_FILE, ANY_SINGLE, ANY_MULTIPLE, NONE};
      EVENT(EventCancelled, 287346538943581){}};
      EVENT_ARGS(EventOk, 287346538943582, TreeItem* selectedItem), _selectedItem(selectedItem)
         {}
         TreeItem* _selectedItem;
         [[nodiscard]] std::optional<FileSystem::Path> getPath() const {return _selectedItem->getMetaData<FileSystem::Path>(VAR_PATH);}
      };
      FileBrowser()
      : _dir("/")
      {
      }
      //updates history
      inline void setCurrentDirectory(auto arg){
         auto newDir = FileSystem::Directory(arg);
         if (!newDir.exists()) return;
         if (newDir != _dir) {
            _history.add(newDir);
         }
         _setCurrentDirectory(newDir);
      }
      inline void setDirectoryAndClearHistory(auto arg) {
         _history.clear();
         _setCurrentDirectory(FileSystem::Directory(arg));
         _history.add(arg);
      }
      auto getCurrentDirectory() const {return _dir;}
      void open();
      void open(const ReyEngine::FileSystem::Directory&);
      void close();
      std::vector<FileSystem::Directory> getSystemDirs();
      std::optional<FileSystem::Path> extractPathFromItem(const TreeItem*) const;
      auto getFileTypesFilter(){return _fileTypesFilter;}
      void addFileTypesFilter(const std::string& ext){_fileTypesFilter.push_back(ext); if (_typeCombo) _refreshTypeCombo();}
      void clearFileTypesFilter(){_fileTypesFilter.clear(); if (_typeCombo) _refreshTypeCombo();}
      /// the text across its top ("Open" unless set)
      void setTitle(const std::string& title){_title = title;}
      [[nodiscard]] const std::string& getTitle() const {return _title;}
      /// whether the title row can be grabbed to drag the dialog about its parent (on by default)
      void setDraggable(bool draggable){_draggable = draggable; if (!draggable) _dragGrab.reset();}
      [[nodiscard]] bool getDraggable() const {return _draggable;}
      /// whether the file list's column edges can be dragged to resize them (on by default)
      void setColumnsResizable(bool resizable){_directoryTree->setColumnsResizable(resizable);}
      [[nodiscard]] bool getColumnsResizable() const {return _directoryTree->getColumnsResizable();}
   protected:
      class AddrBar;
      class NavButton;
      static constexpr char VAR_PATH[] = "PATH";
      //does not update history
      void _setCurrentDirectory(const FileSystem::Directory& newDir) {
         if (!newDir.exists()) return;
         _dir = newDir;
         refreshDirectoryContents();
         _addrBar->setDir(_dir);
         _btnFwd->setEnabled(_history.hasFwd());
         _btnBack->setEnabled(_history.hasBack());
         auto parentDir = _dir.getParentDirectory();
         _btnUp->setEnabled(parentDir.has_value() && parentDir != _dir);
         //highlight system dir when we are in that directory
         for (const auto& item : _systemBrowserTree->getRoot().value()->getChildren()) {
            if (auto path = item->getMetaData<FileSystem::Path>(VAR_PATH)) {
               if (path->isDirectory() && path == _dir) {
                  _systemBrowserTree->setSelected(item.get());
                  return;
               }
            }
         }
         //otherwise clear selection
         _systemBrowserTree->clearSelection();
      }
      bool _modMultiSelectRange = false;
      bool _modMultiSelect = false;
      bool _enableFilter = true;
      void refreshDirectoryContents();
      void render2D(RenderContext&) const override;
      void _init() override;
      void _on_rect_changed() override;
      FileSystem::Directory _dir;
      std::string _title = "Open";
      std::shared_ptr<Tree> _systemBrowserTree;  //the places down the left
      std::shared_ptr<Tree> _directoryTree;      //the folder's contents
      std::shared_ptr<PushButton> _btnOk;
      std::shared_ptr<PushButton> _btnCancel;
      std::shared_ptr<NavButton> _btnBack;
      std::shared_ptr<NavButton> _btnFwd;
      std::shared_ptr<NavButton> _btnUp;
      std::shared_ptr<AddrBar> _addrBar;
      std::shared_ptr<Label> _fileNameLabel;
      std::shared_ptr<LineEdit> _fileName;       //the chosen file's name; typing one and pressing Enter opens it
      std::shared_ptr<ComboBox<int>> _typeCombo; //the filter's types, or all files
      std::vector<std::string> _fileTypesFilter;
      void _refreshTypeCombo();
      void _on_file_name_entered();
      void _accept(TreeItem*); //Open
      Rect<float> _titleRect;
      bool _draggable = true;
      std::optional<Pos<float>> _dragGrab; //where in the dialog the title was grabbed, while it's dragged
      float _columnWidthsRow = 0;         //the row height the column widths were set for: they're the user's after
      Handled _processInput(const InputEvent&) override;
      Rect<float> _footerRect;

      History<FileSystem::Directory> _history;
      class AddrBar : public LineEdit {
      protected:
         struct DirectoryToken;
      public:
         AddrBar(FileSystem::Directory& dir): _currentDir(dir){setDir(dir);}
         void _init() override;
         void setDir(FileSystem::Directory& dir);
         EVENT_ARGS(EventTokenClicked, 287346538947589, DirectoryToken* token), token(token){}
            DirectoryToken* token;
         };
         EVENT_ARGS(EventAddrEntered, 287346538947590, std::string addr), addr(addr){}
            std::string addr;
         };
      protected:
         Handled _unhandled_input(const InputEvent&) override;
         void render2D(RenderContext&) const override;
         std::vector<DirectoryToken> _dirTokens;
         std::optional<DirectoryToken*> _hoveredDirToken;
         FileSystem::Directory _currentDir;

         struct DirectoryToken {
            std::string text;
            int index;
            Rect<float> highlightRect;
            bool hovered;
         };
      };
      void _on_addr_entered(const AddrBar::EventAddrEntered&);
      void _on_up(const PushButton::ButtonPressEvent&);
      void _on_back(const PushButton::ButtonPressEvent&);
      void _on_fwd(const PushButton::ButtonPressEvent&);
      void _on_ok(const PushButton::ButtonPressEvent&);
      void _on_cancel(const PushButton::ButtonPressEvent&);
      /// a flat toolbar button with an arrow on it
      class NavButton : public PushButton {
      public:
         REYENGINE_OBJECT(NavButton)
         enum class Arrow {BACK, FORWARD, UP};
         NavButton(Arrow arrow): PushButton(""), _arrow(arrow){}
      protected:
         void render2D(RenderContext&) const override;
         void _init() override {PushButton::_init(); setMinSize(0, 0);}
         Arrow _arrow;
      };
      void _on_directory_item_doubleClicked(const Tree::EventItemDoubleClicked&);
      void _on_directory_item_selected(const Tree::EventItemSelected&);
      void _on_directory_item_deselected(const Tree::EventItemDeselected&);
      void _on_system_item_doubleClicked(const Tree::EventItemDoubleClicked&);
      void _on_system_item_selected(const Tree::EventItemSelected&);
      void _on_system_item_deselected(const Tree::EventItemDeselected&);
   };
}
