#pragma once
#include "Widget.h"

namespace ReyEngine{
   class MenuBar;
   class DropDownMenu;
   namespace Internal{
      template<typename T>
      concept StringLike = std::convertible_to<T, std::string>;
      struct MenuInterface{
         struct MenuEntry {
            MenuEntry(MenuInterface* interface, std::shared_ptr<ReyTexture> icon, const std::string& text)
            : _text(text)
            , _icon(icon)
            , _interface(interface)
            {}
            void setText(const std::string&);
            void setIcon(std::shared_ptr<ReyTexture>&);
            /// the key that does what it does, shown at its right ("Ctrl+Z"): only shown; what the key does is the
            /// owner's to see to
            void setShortcut(const std::string&);
            [[nodiscard]] const std::string& getShortcut() const {return _shortcut;}
            [[nodiscard]] const std::string& getText() const {return _text;}
            [[nodiscard]] const std::shared_ptr<ReyTexture>&  getIcon() const {return _icon;}
         protected:
            std::string _text;
            std::string _shortcut;
            std::shared_ptr<ReyTexture> _icon;
            MenuInterface* _interface;
            Rect<float> _area; //a physical area to represent where this option is - can be used for input detection
            friend class ReyEngine::MenuBar;
            friend class ReyEngine::DropDownMenu;
            friend class ReyEngine::Internal::MenuInterface;
         };
         MenuInterface(std::vector<std::unique_ptr<MenuEntry>>&& entries): _entries(std::move(entries)){}
         MenuInterface(){};
         MenuEntry* push_back(std::unique_ptr<MenuEntry>&&);
         /// Push back multiple strings at once and get back an array of the menu entries they converted to.
         template <StringLike... Args>
         const auto push_back(Args... args){
            constexpr size_t N = sizeof...(Args);
            std::array<MenuEntry*, N> retval;
            std::array<std::string, N> entryNames{args...};
            for (unsigned int i = 0; i < N; ++i) {
               auto& text = entryNames[i];
               _entries.emplace_back(std::make_unique<MenuEntry>(this, nullptr, text));
               retval[i] = _entries.back().get();
            }
            _on_change();
            return retval;
         }
         void clear(){_entries.clear(); _activeEntry.reset(); _on_change();} //drop all entries (e.g. to rebuild a context menu)
         MenuEntry* at(size_t index){return _entries.at(index).get();};
         std::optional<MenuEntry*> at(const Pos<float>&);
         std::optional<MenuEntry*> at(const Pos<float>&& p){return at(p);}
         MenuEntry* front(){return _entries.front().get();}
         void erase(int index){
            auto it = _entries.begin();
            _entries.erase(it);
         }
         MenuEntry take(int index){
            auto it = _entries.begin() + index;
            auto retval = std::move(*it);
            _entries.erase(it);
            return *retval;
         }
      protected:
         virtual void _on_change() = 0;
         std::optional<MenuEntry*> _activeEntry; //can be used to determine which event is currently active
         std::vector<std::unique_ptr<MenuEntry>> _entries;
      };
   }
   class DropDownMenu : public ReyEngine::Widget, public Internal::MenuInterface {
   public:
      EVENT(EventAboutToShow, 9823475983247958){}};
      EVENT(EventAboutToHide, 9823475983244565){}};
      DropDownMenu(std::vector<std::unique_ptr<MenuEntry>>&& items)
      : Internal::MenuInterface(std::move(items)){
         _on_change();
      }
      DropDownMenu(): Internal::MenuInterface(){}
      EVENT_ARGS(EventItemHovered, 98123475981, const MenuEntry* item), item(item){}
         const MenuEntry* item;
      };
      EVENT_ARGS(EventItemSelected, 981234759822, const MenuEntry* item), item(item){}
         const MenuEntry* item;
      };
      void open();
      void close();
      void addEntry(std::shared_ptr<ReyTexture> icon, const std::string& text);
      void addEntry(const std::string& text) {addEntry(std::shared_ptr<ReyTexture>(), text);}
      /// an entry, its shortcut shown at its right (see MenuEntry::setShortcut)
      void addEntry(const std::string& text, const std::string& shortcut);
      /// how much taller a row is than its text, split evenly above and below it
      void setRowSpacing(float spacing) {_rowSpacing = spacing; _on_change();}
      [[nodiscard]] float getRowSpacing() const {return _rowSpacing;}
   protected:
      Handled _unhandled_input(const InputEvent&) override;
      void render2D(RenderContext&) const override;
      void _init() override;
      void _on_change() override;
      void _on_rect_changed() override{_calculateSize();}
      virtual void _on_about_to_show(){}
      virtual void _on_about_to_hide(){}
      Size<float> _calculateSize();
      float _rowSpacing = 12;
   };

   class MenuBar : public ReyEngine::Widget, private Internal::MenuInterface {
   public:
      REYENGINE_OBJECT(MenuBar);
      MenuBar(std::vector<std::unique_ptr<MenuEntry>>& items): Internal::MenuInterface(std::move(items)){_on_change();}
      MenuBar(): Internal::MenuInterface(){}
      std::shared_ptr<DropDownMenu> createDropDown(const std::string& name);
      void removeDropDownMenu(const std::string& name);
      void hideAllDropDowns();
   protected:
      void render2D(RenderContext&) const override;
      void _init() override;
      void _on_change() override;
      void _on_rect_changed() override{_on_change();}
      Handled _unhandled_input(const InputEvent&) override;
      std::optional<DropDownMenu*> getDropDown(const std::string& menu) const;
      void showDropDown(const std::string& menu, const Pos<float>&);
      void showDropDown(DropDownMenu* dropDown);
      void showDropDownAt(const Pos<float>&);
      DropDownMenu* getDropDownAt(const Pos<float>&);
      DropDownMenu* _lastDrop = nullptr;
      //the top-level entry whose dropdown is currently open (e.g. "File" while the File menu is up).
      //Distinct from _activeEntry, which is the merely-hovered entry. This is only a cache: the
      //highlight is gated on the dropdown actually being visible, so it can't outlive the menu.
      std::optional<MenuEntry*> _openEntry;
   private:
      static constexpr char DROP_DOWN_PREFIX[] = "DROPDOWN_";
      friend class DropDownMenu;
   };
}