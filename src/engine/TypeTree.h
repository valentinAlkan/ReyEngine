#pragma once
#include "ReyEngine.h"
#include <memory>
#include <vector>
#include <map>
#include <string>
#include <typeinfo>
#include <typeindex>
#include <set>
#include <atomic>
#include <cstdint>
#include "MapValueRefView.h"
#include "Logger.h"
#include <unordered_set>
#include "ProcessList.h"
#include "Easings.h"
#include "DeferredCallList.h"

namespace ReyEngine{class Window;}
namespace ReyEngine::Internal::Tree {
   class TypeNode;
   template <typename T>
   using MakeNodeReturnType = std::pair<std::shared_ptr<T>, std::unique_ptr<TypeNode>>;

   struct Windowable {
      virtual ~Windowable(){
         //Deactivate calls
         if (_deferredCallList){
            _deferredCallList->removeCalls(this);
         }
      }
      Window* _window = nullptr;
      DeferredCallList* _deferredCallList = nullptr;  // Set by Window when attached
      template <typename... Args>
      void defer(std::function<void()>&& func, Args&&... args) {
         if (_deferredCallList) {
            _deferredCallList->add(this, std::move(func), std::forward<Args>(args)...);
         }
      }
      void updateTree() const;
      friend class Window;
   };

   class TypeNode;
   struct TreeStorable {
      static constexpr char TYPE_NAME[] = "TreeCallable";
      virtual void _process(R_FLOAT delta_ms){};
      virtual void __init(){}; //added to tree for first time
      virtual void __on_made(){}; // when the node is built. A constructor of sorts, but the associated Node is valid.
      virtual void __on_added_to_tree(){}; //every time when added to tree
      virtual void __on_removed_from_tree(){}; //every time when removed from the tree
      virtual void __on_child_added_to_tree(TypeNode *n) {}; // direct children only
      virtual void __on_descendant_added_to_tree(TypeNode *n) {};
      virtual void __on_child_removed_from_tree(TypeNode*){}; // direct children only
      virtual void __on_descendant_removed_from_tree(TypeNode*){};
      virtual void __on_ancestor_removed_from_tree(TypeNode*){};
      virtual void __on_orphaned(TypeNode*){}; //when the node has been orphaned (ancestor removed from tree)
      virtual void __on_renamed(const std::string& oldName){}; //the associated node was renamed via TypeNode::rename
      /// Run __init() exactly once, the first time this storable enters a tree. Callers that
      /// install a node into a tree must go through this rather than calling __init() directly.
      /// Children get here via TypeNode::addChild; a root node has no addChild to pass through,
      /// so Window::initialize calls it for the root instead.
      void __initIfNeeded(){
         if (_has_inited) return;
         __init();
         _has_inited = true;
      }
      TypeNode* getNode(){return _node;}
      [[nodiscard]] const TypeNode* getNode() const {return _node;}
      /// Where make_child() actually puts children. Defaults to this node.
      ///
      /// Containers that keep an internal content area (ScrollArea's scrolling viewport,
      /// say) override this so callers can keep writing make_child<X>(container, ...)
      /// without knowing about the internal structure.
      ///
      /// Only make_child() consults this - TypeNode::addChild is always literal, which is
      /// how a container adds its *own* internal children (pass getNode() explicitly).
      virtual TypeNode* getChildInsertionNode(){return _node;}
   protected:
      TreeStorable(){} //cant create directly
      TreeStorable(const TreeStorable& other) = delete; //nocopy
      TreeStorable& operator=(const TreeStorable& other) = delete; //nocopy
      TypeNode* _node = nullptr;
      bool _has_inited = false;
   private:
      friend class TypeNode;
   };


   // Type-erased base class for TypeWrapper
   class TypeBase {
   public:
      virtual ~TypeBase() = default;
      [[nodiscard]] virtual std::type_index getTypeIndex() const = 0;
      [[nodiscard]] virtual std::string getTypeName() const = 0;
      /// The wrapped object, as the one base every stored type shares.
      /// Virtual so the compiler applies the derived-to-base offset for us - the caller
      /// has only a TypeBase* and cannot know what T was, so it cannot adjust the pointer
      /// itself. This is the single entry point from type-erased storage back to a real
      /// object; as<T>() dynamic_casts from here.
      [[nodiscard]] virtual TreeStorable* getStorable() = 0;
      [[nodiscard]] virtual const TreeStorable* getStorable() const = 0;
   };

   //Wrappable types interface
   template<typename T>
   concept NamedType = std::is_base_of_v<TreeStorable, T> && requires {
      { T::TYPE_NAME } -> std::convertible_to<const char*>;
      requires std::is_array_v<decltype(T::TYPE_NAME)> &&
               std::is_same_v<std::remove_extent_t<decltype(T::TYPE_NAME)>, const char>;
   };

   //Type tagging interface - nodes can inherit from typetags to extend their functionality
   // this is useful to avoid the diamond problem. TypeTags CANNOT inherit from TreeStorable,
   // so one single object type can serve as the base for being stored in the tree,
   // with all additional functionality resulting from typetags.
   // Node data can be cast to base storables OR applicable typetags
   // Always use virtual inheritence when inheriting from typetag, or the tag() cast will silently fail
   struct TypeTag{
   protected:
      TypeNode* selfNode; //allows TypeTag system to communicate with underlying TypeNode system. TypeNodes MUST inherit
                           // from TreeStorable, so this should always be valid. It is assigned in make_node.
      template<typename T, typename InstanceName, typename... Args>
      friend MakeNodeReturnType<T> _make_node(InstanceName&&, Args&&...);
      template<typename U, typename InstanceName, typename... Args>
      friend MakeNodeReturnType<U> _make_node(InstanceName&&, Args&&...);
   };
   template<typename T>
   concept TypeTagged = std::is_base_of_v<TypeTag, T> && !std::is_base_of_v<T, TreeStorable>;

   struct Processable : public virtual TypeTag {
      virtual ~Processable();
      virtual void _process(float dt){if (_processCB) _processCB();} //by default, we call the processCB
      void setProcess(bool);
      void setProcess(std::function<void()> fx){_processCB = fx; setProcess(true);}
      [[nodiscard]] bool isProcessed() const {return _isProcessed;}

      /// Physics processing: called at a fixed rate (see getPhysicsStep, FixedStep), however fast frames come, so
      /// whatever moves things and checks for collisions does just the same at any frame rate. A frame can have none
      /// of these calls or several. They come before the frame's _process calls, in the order nodes asked for them.
      /// Draw what moves here between where it was and where it is, by getPhysicsInterpolation.
      virtual void _physics_process(float step){if (_physicsProcessCB) _physicsProcessCB(step);} //by default, we call the physicsProcessCB
      void setPhysicsProcess(bool);
      void setPhysicsProcess(std::function<void(float step)> fx){_physicsProcessCB = fx; setPhysicsProcess(true);}
      [[nodiscard]] bool isPhysicsProcessed() const {return _isPhysicsProcessed;}
      /// what's on the physics process list: one to a Processable, handing the step on to it
      struct PhysicsProcessor {
         Processable* owner;
         void _process(float step){owner->_physics_process(step);}
      };
   protected:
      std::function<void()> _processCB;
      bool _wantsProcess = false;
      bool _isProcessed = false;
      std::function<void(float)> _physicsProcessCB;
      bool _isPhysicsProcessed = false;
   private:
      PhysicsProcessor _physicsProcessor{this};
   };

   static std::unique_ptr<ProcessList<Processable>> _processList;

   // Type erase wrapper. T must inherit from TreeCallable
   template<NamedType T>
   class TypeWrapper : public TypeBase {
   protected:
      TypeWrapper(T* ptr): _value(ptr){}
      template <typename... Args>
      explicit TypeWrapper(Args&&... args)
      : _value(std::forward<Args>(args)...)
      {}
   public:

      [[nodiscard]] std::type_index getTypeIndex() const override {
         return std::type_index(typeid(T));
      }

      [[nodiscard]] std::string getTypeName() const override {
         return T::TYPE_NAME;
      }

      [[nodiscard]] TreeStorable* getStorable() override { return _value.get(); }
      [[nodiscard]] const TreeStorable* getStorable() const override { return _value.get(); }

      T& getValue() { return *_value; }
      [[nodiscard]] const T& getValue() const { return *_value; }
   private:
      std::unique_ptr<T> _value;

      // Declare make_node as a friend
      template<typename U, typename InstanceName, typename... Args>
      friend MakeNodeReturnType<U> _make_node(InstanceName&&, Args&&...);
   };

   /// A small number for each type nodes are cast to (as<T>), given out the first time it's asked for: the key
   /// a node keeps its casts under, compared as an integer (comparing type_infos is a strcmp under MinGW).
   inline std::atomic<uint32_t> nextCastSlot{0};
   template<typename T> uint32_t castSlot() {
      static const uint32_t slot = nextCastSlot++;
      return slot;
   }

   // Convert type-erased data to a format that can be stored in the tree
   struct ProtectedFunctionAccessor;
   class TypeNode : public Windowable {
   protected:
      explicit TypeNode(std::unique_ptr<TypeBase> data, const std::string& instanceName, const std::string& typeName)
      : name(instanceName)
      , typeName(typeName)
      , _data(std::move(data))
      {
         //link the type with the node
         as<TreeStorable>().value()->_node = this;
         _scenePath = "\\" + name;
      }
   public:
      virtual ~TypeNode(){
         if (_data) {
            //(not logged: a line is flushed as it is written, and a game deletes nodes by the dozen mid-frame,
            //so a console slow to read them held the frame up)
            //A held ref<T> keeps the data alive past this node, so the back-pointer would
            //outlive what it points at. Clear it: getNode() then answers nullptr instead of
            //handing out a dangling TypeNode.
            if (auto storable = as<TreeStorable>()) storable.value()->_node = nullptr;
         }
      }
      [[nodiscard]] TypeBase* getData() const { return _data.get(); }
      inline TypeNode* getParent(){return _parent;}
      inline const TypeNode* getParent() const {return _parent;}
      inline TypeNode* getRoot(){return _root;}
      inline const TypeNode* getRoot() const {return _root;}
      inline std::string getName() const {return name;}
      //rename this node. re-keys the parent's _childMap, recomputes the scene paths of
      //this node and its descendants, then dispatches __on_renamed to the storable.
      //returns false (leaving everything untouched) if a sibling already uses newName.
      bool rename(const std::string& newName){
         if (newName == name) return true;
         if (_parent){
            auto handle = _parent->_childMap.extract(name);
            if (handle.empty()){
               Logger::error() << "Rename failed : " << getScenePath() << " is not keyed in its parent's child map" << std::endl;
               return false;
            }
            if (_parent->_childMap.contains(newName)){
               _parent->_childMap.insert(std::move(handle)); //put it back under the old key
               Logger::error() << "Cannot rename " << getScenePath() << " to " << newName << " : a sibling with that name already exists" << std::endl;
               return false;
            }
            handle.key() = newName;
            _parent->_childMap.insert(std::move(handle)); //node address is unchanged, so _childOrder stays valid
         }
         auto oldName = name;
         name = newName;
         std::function<void(TypeNode*)> fixScenePath = [&](TypeNode* n){
            n->_scenePath = n->_parent ? n->_parent->_scenePath + "\\" + n->name : "\\" + n->name;
            for (auto& [key, child] : n->_childMap)
               fixScenePath(child.get());
         };
         fixScenePath(this);
         if (auto isStorable = as<TreeStorable>()) isStorable.value()->__on_renamed(oldName);
         return true;
      }
      inline std::string getScenePath() const {return _scenePath;}
      inline size_t getIndex(){return _index;}
      // Add child with a name for lookup
      TypeNode* addChild(std::unique_ptr<TypeNode>&& child, std::optional<size_t> index={}) {
         if (!child){
            Logger::error() << "Null child cannot be added to " << name << std::endl;
            return nullptr;
         }
         if (child.get() == this){
            Logger::error() << "Child " << name << " cannot be added to itself " << name << std::endl;
            return nullptr; //child still valid at this point
         }
         const auto childName = child->name;
         auto[it, success] = _childMap.try_emplace(childName, std::move(child));
         if (!success) {
             // Handle duplicate name case if needed
            Logger::error() << "Child " << childName << " already exists for parent " << name << std::endl;
            throw std::runtime_error(name + " cannot have two children with the same name: " + childName);
         }
         auto childptr = it->second.get();
         auto addedStorable = childptr->as<TreeStorable>().value();
         // update child order vector to correct index (if applicable)
         if (index){
            _childOrder.insert(_childOrder.begin() + index.value(), childptr);
            childptr->_index = index.value();
         } else {
            _childOrder.push_back(childptr);
            childptr->_index = _childOrder.size()-1;
         }

         //set the window and associated information
         childptr->_window = _window;                     //must be initially set by window on canvas root
         childptr->_deferredCallList = _deferredCallList; //must be initially set by window on canvas root

         // Set parent
         childptr->_parent = this;

         //set the root
         childptr->_root = _root;
         childptr->_scenePath = _scenePath + "\\" + childName;

         //////callbacks
         // this order is really important, particularly for layouts.
         if (auto thisStorable = as<TreeStorable>()) {
//            std::cout << thisStorable.value()->getNode()->name << std::endl;
            thisStorable.value()->__on_child_added_to_tree(childptr);
            addedStorable->__on_added_to_tree();
            auto ancestor = this;
            while (ancestor) {
               //call on all that child's descendents
               std::function<void(TypeNode *)> callOnDesc = [&](TypeNode *currentNode) {
                  ancestor->as<TreeStorable>().value()->__on_descendant_added_to_tree(currentNode);
                  for (auto &child: currentNode->getChildren()) {
                     callOnDesc(child);
                  }
               };
               callOnDesc(childptr);
               ancestor = ancestor->_parent;
            }
         }
         //init, if needed
         addedStorable->__initIfNeeded();
         //tell the window to refresh the DAG
         updateTree();
         return childptr;
      }

      // Only call callbacks that get called when a node leaves the tree. Do not call
      // callbacks specific to a child or parent being removed, or anything of that nature.
      void cleanupRemoveFromTree(){
         //when a node is removed from the tree, we have to call a bunch of callbacks
         //notify ancestors that we were removed
         {
            auto ancestor = getParent();
            while (ancestor) {
               ancestor->as<TreeStorable>().value()->__on_descendant_removed_from_tree(this);
               ancestor = ancestor->_parent;
            }
         }
         //notify descendents that we were removed
         for (auto& descendent : getChildren()) {
            std::function<void(TypeNode *)> callOnDescendent = [&](TypeNode* removedNode) {
               descendent->as<TreeStorable>().value()->__on_ancestor_removed_from_tree(removedNode);
               //descendent must do its own cleanup too at this point too since it is also being removed from the tree
               descendent->_root = nullptr;
               descendent->cleanupRemoveFromTree();
            };
            callOnDescendent(this);
         }

         //stop processing
         if (auto processable = tag<Processable>()){
            processable.value()->setProcess(false);
            processable.value()->setPhysicsProcess(false);
         }

         //call our own cleanup
         as<TreeStorable>().value()->__on_removed_from_tree();
      }

      /**
       * removes the node with the given name from the _childMap
       * @param name : name of the wanted node
       * @return : the unique_ptr of the node if it existed, nullptr if it did not;
       */
      std::optional<std::unique_ptr<TypeNode>> removeChild (const std::string& _name, bool silent=false){
         //remove first from child order
         TypeNode* childNode = nullptr;
         auto thisStorable = as<TreeStorable>();
         for (auto it = _childOrder.begin(); it != _childOrder.end(); ++it){
            auto& ptr = *it;
            if (ptr->name == _name){
               childNode = *it;
               thisStorable.value()->__on_child_removed_from_tree(childNode);
               childNode->cleanupRemoveFromTree();
               _childOrder.erase(it);
               break;
            }
         }

         if (childNode) {
            //remove references
            childNode->_parent = nullptr;
            childNode->_scenePath.clear();
            childNode->_root = nullptr;
         }

         auto it = _childMap.find(_name);
         if(it != _childMap.end()){
            auto removedNode = std::move(it->second);
            _childMap.erase(it);
            return removedNode;
         }
         if (!silent) Logger::error() << "Unable to remove child " << _name << " from node " << getScenePath() << std::endl;
         return {};
      };

      std::vector<std::unique_ptr<TypeNode>> removeAllChildren (){
         std::vector<std::unique_ptr<TypeNode>> retVector;
         while (_childOrder.size()) {
            if (auto removed = removeChild(_childOrder[0]->getName())){
               retVector.push_back(std::move(removed.value()));
            }
         }
         return retVector;
      };

      std::optional<TypeNode*> getChild(const std::string& _name) {
         auto it = _childMap.find(_name);
         if (it != _childMap.end()) return {it->second.get()};
         return std::nullopt;
      }

      //veeeeeery slow
      std::optional<std::vector<TypeNode*>> findChild(const std::string& searchTerm){
         std::vector<TypeNode*> retval;
         for (const auto& child : _childOrder){
            if (string_tools::contains(child->name, searchTerm)){
               retval.push_back(child);
            }
            if (auto found = child->findChild(searchTerm)){
               retval.insert(retval.begin(), found.value().begin(), found.value().end());
            }
         }
         if (retval.empty()) return {};
         return retval;
      }

      TypeNode& getChildByIndex(size_t index) {
         return *_childOrder.at(index);
      }

      /// A shared_ptr to this node's data, as T. Accepts base classes of the stored type,
      /// so a node holding a GameCanvas answers ref<Canvas>().
      ///
      /// Do NOT dynamic_cast the wrapper to find T: TypeWrapper<GameCanvas> and
      /// TypeWrapper<Canvas> are unrelated types (both derive straight from TypeBase),
      /// so that only ever matches the exact type the node was made with. as<T>() casts
      /// the wrapped object instead, which does know its own bases.
      ///
      /// The returned pointer aliases _data's control block, so the wrapper - and with it
      /// the object - stays alive for as long as any ref does.
      template<NamedType T>
      std::shared_ptr<T> ref() {
         if (auto value = as<T>()) {
            return std::shared_ptr<T>(_data, value.value());
         }
         return nullptr;
      }

      template<typename T>
      std::optional<T*> is() {
         if (_data->getTypeIndex() == std::type_index(typeid(T))) {
            return &static_cast<TypeWrapper<T>*>(_data.get())->getValue();
         }
         return {};
      }
      /// This node's data as T, where T may be the stored type or any base of it.
      ///
      /// Casting the *wrapper* would not work: TypeWrapper<GameCanvas> and
      /// TypeWrapper<Canvas> are unrelated types, so that only ever matches the exact
      /// stored type. Go through getStorable() to reach the object, which does know its
      /// own bases, and let dynamic_cast walk them.
      ///
      /// The answer is kept, for each T, as the first cast found it: a node's data is set once, when it's made, and
      /// what it is doesn't change after (the render walks ask each node every frame; a dynamic_cast each time cost
      /// a seventh of a frame). Not to be called on one node from two threads at once.
      template<NamedType T>
      std::optional<T*> as() {
         if (!_data) return {};
         const uint32_t slot = castSlot<T>();
         for (const auto& [s, value] : _casts) {
            if (s == slot) {
               if (value) return static_cast<T*>(value);
               return std::nullopt;
            }
         }
         T* value = dynamic_cast<T*>(_data->getStorable());
         _casts.emplace_back(slot, static_cast<void*>(value));
         if (value) return value;
         return std::nullopt;
      }

      template<NamedType T>
      [[nodiscard]] std::optional<const T*> tag() const{
         return (const_cast<TypeNode*>(this))->as<T>();
      }

      template<TypeTagged T> std::optional<T*> tag() {
         if (_data) {
            if (auto storable = as<TreeStorable>()){
               if (auto v = dynamic_cast<T*>(storable.value())) return v;
            }
         }
         return {};
      }
      template<TypeTagged T> [[nodiscard]] std::optional<const T*> tag() const {return const_cast<TypeNode*>(this)->as<T>();}

      [[nodiscard]] const std::vector<TypeNode*>& getChildren() const {return _childOrder;}
      std::vector<TypeNode*>& getChildren() {return _childOrder;}

      std::string name; //mutable only through rename(), which keeps _childMap and _scenePath consistent
      const std::string typeName;
   protected:

      //direct, unsafe type conversion
      template<typename T>
      T* dangerousIs() {
         return &static_cast<TypeWrapper<T>*>(_data.get())->getValue();
      }

   private:
      std::string _scenePath;
      TypeNode* _parent = nullptr;
      TypeNode* _root = nullptr;
      std::shared_ptr<TypeBase> _data;
      std::vector<std::pair<uint32_t, void*>> _casts; //what as<T> found, by castSlot<T>: the object as T, or null
      std::map<std::string, std::unique_ptr<TypeNode>> _childMap; //parents own children
      std::vector<TypeNode*> _childOrder;         // Points to map entries
      size_t _index; //which numbered child this is - only valid if child has a parent (or was just removed)


      // Make make_node a friend so it can access the protected constructor
      template<typename T, typename InstanceName, typename... Args>
      friend MakeNodeReturnType<T> _make_node(InstanceName&&, Args&&...);

      friend struct ReyEngine::Internal::Tree::ProtectedFunctionAccessor;
   };

   //use this if you're damn sure you know what you're doing
   struct ProtectedFunctionAccessor{
      ProtectedFunctionAccessor(TypeNode* node)
      : protectee(node)
      {}
      template <typename T>T* dangerousIs(){return protectee->dangerousIs<T>();}
      TypeNode* protectee;
      friend class TypeNode;
   };

   // Primary template for when arguments are provided
   template<typename T, typename InstanceName, typename... Args>
   MakeNodeReturnType<T> _make_node(InstanceName&& instanceName, Args&&... args) {
      auto ptr = new T(std::forward<Args>(args)...);
      auto wrapper = std::unique_ptr<TypeWrapper<T>>(new TypeWrapper<T>(ptr));
      auto node = std::unique_ptr<TypeNode>(new TypeNode(std::move(wrapper), instanceName, T::TYPE_NAME));
      //assign typetag self if applicable
      if (auto isTagged = node->tag<TypeTag>()){
         isTagged.value()->selfNode = node.get();
      }
      node->as<TreeStorable>().value()->__on_made();
      return {node->ref<T>(), std::move(node)};
   }

   //secondary template with move semantics
   template<typename T, typename InstanceName>
   MakeNodeReturnType<T> _make_node(InstanceName&& instanceName, std::unique_ptr<T>&& ptr) {
      auto wrapper = std::make_unique<TypeWrapper<T>>(ptr);
      auto node = std::unique_ptr<TypeNode>(new TypeNode(std::move(wrapper), instanceName, T::TYPE_NAME));
      //assign typetag self if applicable
      if (auto isTagged = node->tag<TypeTag>()){
         isTagged.value()->selfNode = node.get();
      }
      node->as<TreeStorable>().value()->__on_made();
      return {node->ref<T>(), std::move(node)};
   }

   //finds a name that doesn't collide with an existing child of parent, appending _0, _1, _2... to baseName as needed
   inline std::string uniqueChildName(TypeNode* parent, std::string_view baseName) {
      std::string base(baseName);
      if (!parent->getChild(base)) return base;
      for (size_t i = 0; ; i++) {
         std::string candidate = base + "_" + std::to_string(i);
         if (!parent->getChild(candidate)) return candidate;
      }
   }

   //instanceName empty means the caller didn't supply one - fall back to the type's name, disambiguated
   // against existing siblings. An explicitly-supplied name is used as-is (conflicts still throw in addChild).
   inline std::string resolveChildName(TypeNode* parent, std::string_view instanceName, std::string_view typeName) {
      if (!instanceName.empty()) return std::string(instanceName);
      return uniqueChildName(parent, typeName);
   }

   //convenience function
   template<typename T, typename InstanceName, typename... Args>
   std::shared_ptr<T> _make_child(TypeNode* parent, InstanceName&& instanceName, Args&&... args) {
      auto [obj, node] = _make_node<T>(instanceName, std::forward<Args>(args)...);
      if (!node) throw std::runtime_error("Invalid node: " + std::string(instanceName));
      parent->addChild(std::move(node));
      return obj;
   }
}
