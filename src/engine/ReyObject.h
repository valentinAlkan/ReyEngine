#pragma once
#include "TypeTree.h"
#include "Event.h"
#include <memory>
#include <string_view>
#include <type_traits>
#include "Application.h"

namespace ReyEngine{
   // promote node making functions to ReyEngine namespace
   template<typename T, typename InstanceName, typename... Args>
   Internal::Tree::MakeNodeReturnType<T> make_node(InstanceName&& instanceName, Args&&... args){
      return Internal::Tree::_make_node<T>(instanceName, std::forward<Args>(args)...);
   }

   //accept either TypeNode* directly, or assume it has a getNode() function that returns same
   //instanceName defaults to the type's own name (T::TYPE_NAME) if not supplied, disambiguated with
   // _0, _1, _2... against existing siblings if that name is already taken
   template<typename T, typename N, typename... Args>
   std::shared_ptr<T> make_child(N parent, std::string_view instanceName = {}, Args&&... args){
      if constexpr (std::is_same_v<Internal::Tree::TypeNode*, N>) {
         return Internal::Tree::_make_child<T>(parent, Internal::Tree::resolveChildName(parent, instanceName, T::TYPE_NAME), std::forward<Args>(args)...);
      } else {
         auto insertion = parent->getChildInsertionNode();
         return Internal::Tree::_make_child<T>(insertion, Internal::Tree::resolveChildName(insertion, instanceName, T::TYPE_NAME), std::forward<Args>(args)...);
      }
   }

   template<typename T, typename N, typename InstanceName, typename... Args>
   std::shared_ptr<T> replace_child(N parent, InstanceName&& instanceName, Args&&... args){
      std::optional<size_t> index;
      {
         if (auto oldChild = parent->removeChild(instanceName, true)) {
            index = oldChild.value()->getIndex();
         }
      }
      auto [_newChildPtr, _newChildNode] = Internal::Tree::_make_node<T>(instanceName, std::forward<Args>(args)...);
      (void)parent->addChild(std::move(_newChildNode), index)->getData();
      return _newChildPtr;
   }

   template<typename T, typename InstanceName>
   Internal::Tree::MakeNodeReturnType<T> make_node(InstanceName&& instanceName, std::unique_ptr<T>&& ptr){
      return Internal::Tree::_make_node(instanceName, std::move(ptr));
   }
   using TypeNode = Internal::Tree::TypeNode;
   using TreeStorable = Internal::Tree::TreeStorable;
   using TypeTag = Internal::Tree::TypeTag;
   #define TYPENAME(CLASSNAME) \
   static constexpr char TYPE_NAME[] = #CLASSNAME; \

   #define REYENGINE_OBJECT(CLASSNAME) \
   TYPENAME(CLASSNAME) \
   [[nodiscard]] std::string getTypeName() const override {return TYPE_NAME;}
   //satisfies typewrappable
   namespace Internal{
      struct ReyObject : public TreeStorable
      {
         TYPENAME(ReyObject)
         [[nodiscard]] virtual std::string getTypeName() const {return TYPE_NAME;}
         [[nodiscard]] std::string getName() const {return _node ? _node->name : "";}
         bool setName(const std::string& newName){return _node ? _node->rename(newName) : false;}
         [[nodiscard]] auto getChildren(){return _node ? _node->getChildren() : std::vector<TypeNode*>();}
         [[nodiscard]] auto getChildren() const {return const_cast<ReyObject*>(this)->getChildren();}
         [[nodiscard]] auto getChild(const std::string& name){return _node ? _node->getChild(name) : std::nullopt;}
         [[nodiscard]] auto findChild(const std::string& searchTerm){return _node ? _node->findChild(searchTerm) : std::nullopt;}

         //create a child of this object - it goes where make_child(this, ...) would put it: this object's
         // getChildInsertionNode() (a ScrollArea's scrolling content, say), which is this object's own node
         // unless it says otherwise. To add to the node itself, pass getNode().
         //instanceName defaults to the type's own name (T::TYPE_NAME) if not supplied, disambiguated
         // with _0, _1, _2... against existing siblings if that name is already taken
         template<typename T, typename... Args>
         std::shared_ptr<T> make_child(std::string_view instanceName = {}, Args&&... args){
            if (!_node) throw std::runtime_error("make_child called on an object with no node (called from a constructor? Use _init() or __on_made() instead)");
            auto insertion = getChildInsertionNode();
            return Internal::Tree::_make_child<T>(insertion, Internal::Tree::resolveChildName(insertion, instanceName, T::TYPE_NAME), std::forward<Args>(args)...);
         }
         //explicit-parent form. This member hides the free function ReyEngine::make_child inside
         // member functions of derived types, so it must accept the same arguments.
         //the (!is_convertible_v<N, string_view>) guard keeps this disjoint from the implicit-parent
         // overload above - without it, a lone string argument would be ambiguous between "this is
         // the name" (implicit parent) and "this is the parent" (explicit parent, deduced as a string type)
         template<typename T, typename N, typename... Args>
         requires (!std::is_convertible_v<N, std::string_view>)
         std::shared_ptr<T> make_child(N parent, std::string_view instanceName = {}, Args&&... args){
            if constexpr (std::is_same_v<Internal::Tree::TypeNode*, N>) {
               return Internal::Tree::_make_child<T>(parent, Internal::Tree::resolveChildName(parent, instanceName, T::TYPE_NAME), std::forward<Args>(args)...);
            } else {
               auto insertion = parent->getChildInsertionNode();
               return Internal::Tree::_make_child<T>(insertion, Internal::Tree::resolveChildName(insertion, instanceName, T::TYPE_NAME), std::forward<Args>(args)...);
            }
         }

         //the children that are Ts, in order. Reads the node's own list rather than a copy of it (see getChildren): nothing
         //here adds or removes children
         template <typename T>
         std::vector<T*> getChildrenAs(){
            std::vector<T*> retval;
            if (!_node) return retval;
            for (auto child : _node->getChildren()){
               if (auto isT = child->as<T>()){
                  retval.push_back(isT.value());
               }
            }
            return retval;
         }

         template <typename T>
         std::vector<const T*> getChildrenAs() const {
            std::vector<const T*> retval;
            if (!_node) return retval;
            for (auto child : _node->getChildren()){
               if (auto isT = child->as<T>()){
                  retval.push_back(isT.value());
               }
            }
            return retval;
         }

         //reserved for internal functionality.
         //   GOOD FREND FOR IESVS SAKE FORBEARE
         //   TO DIGG THE DVST ENCLOASED HEARE
         //   BLESE BE Ye MAN Yt SPARES THES NODES
         //   AND CVRST BE HE Yt MOVES MY CODES
         // Seriously. don't override these unless you
         // really know what you're doing.
         // (for real though, the intention here is internal engine
         // functionality can override them but then they should explicitly
         // call this version of the function so that the calls can be dispatched
         // correctly. The problem if you override them is you might not know
         // all the places they are being overridden, which could cause some
         // calls to be missed if you don't call them explicitly)
         void __init() override {_init();}
         void __on_added_to_tree() override {_on_added_to_tree();}
         void __on_child_added_to_tree(TypeNode *n) override { _on_child_added_to_tree(n);}
         void __on_descendant_added_to_tree(TypeNode *n) override { _on_descendant_added_to_tree(n);}
         void __on_child_removed_from_tree(TypeNode* n) override { _on_child_removed_from_tree(n);}
         void __on_descendant_removed_from_tree(TypeNode* n) override { _on_descendant_removed_from_tree(n);}
         void __on_renamed(const std::string& oldName) override { _on_renamed(oldName);}
         // these are the functions you should override for your nodes
         virtual void _init(){}; //added to tree for first time
         virtual void _on_added_to_tree(){}; //happens every time the node is added to the tree
         virtual void _on_child_added_to_tree(TypeNode *n) {};
         virtual void _on_descendant_added_to_tree(TypeNode *n) {};
         virtual void _on_child_removed_from_tree(TypeNode*){};
         virtual void _on_descendant_removed_from_tree(TypeNode*){};
         virtual void _on_renamed(const std::string& oldName){}; //this object's node was renamed; oldName is the previous name
         virtual inline bool operator==(const ReyObject& rhs){return uniqueValue == rhs.uniqueValue;}
         [[nodiscard]] inline std::optional<Window*> getWindow(){if (_node && _node->_window) { return _node->_window; } else {return std::nullopt;}}
         [[nodiscard]] inline std::optional<const Window*> getWindow() const {return const_cast<ReyObject&>(*this).getWindow();}
         template <typename... Args>
         void defer(std::function<void()>&& func, Args&&... args) {_node->defer(std::move(func), std::forward<Args>(args)...);}
      protected:
         ReyObject(){
            uniqueValue = Application::generateUniqueValue();
         }
      private:
         UniqueValue uniqueValue;
      };
   }
}