#include "Canvas.h"

using namespace std;
using namespace ReyEngine;
using namespace Internal;

////////////////////////////////////////////////////////////////////////////////////////
void Canvas::_init() {

}

////////////////////////////////////////////////////////////////////////////////////////
void Canvas::__on_child_added_to_tree(TypeNode *child) {
   //move all nodes to background by default
   _background.add(child);
   ReyObject::__on_child_added_to_tree(child);
}

////////////////////////////////////////////////////////////////////////////////////////
void Canvas::__on_child_removed_from_tree(TypeNode *n) {
   _foreground.remove(n);
   _background.remove(n);
   ReyObject::__on_child_removed_from_tree(n);
}


////////////////////////////////////////////////////////////////////////////////////////
void Canvas::__on_rect_changed(const Rect<float> &oldRect, const Rect<float> &newRect, bool allowsAnchor, bool byLayout) {
   Widget::__on_rect_changed(oldRect, newRect, allowsAnchor, byLayout);
   //compare against the render target rather than oldRect/newRect - anchoring resizes us via
   // applyRect, so the rects passed in here can be stale
   Size<int> wantSize = getSize();
   if (wantSize.x > 0 && wantSize.y > 0 && (!_renderTarget.ready() || _renderTarget.getSize() != wantSize)) {
      _renderTarget.setSize(wantSize);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::__on_descendant_added_to_tree(TypeNode *n) {
   static constexpr char INDENT = '-';
   string indent;
   function<void(TypeNode*)> catTree = [&](TypeNode* n){
      cout << indent << n->name << "" << endl;
      indent += INDENT;
      for (const auto& child : n->getChildren()){
         catTree(child);
      }
      indent.resize(indent.length() - sizeof(INDENT)/sizeof(char));
   };
//   cout << "------------------------" << endl;
//   catTree(_node);
   //assign the object to its owning canvas (if not done so already)
   if (auto isDrawable = n->as<Drawable2D>()){
      if (!isDrawable.value()->canvas) {
         isDrawable.value()->canvas = this;
      }
   }
   //make sure to call dispatchers
   ReyObject::__on_descendant_added_to_tree(n);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::__on_descendant_removed_from_tree(TypeNode *n) {
   //remove all statuses from widgets
   if (auto widget = n->as<Widget>()){
      _removeAllStatus(widget.value());
   }
   ReyObject::__on_descendant_removed_from_tree(n);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::doRender(RenderContext& context, Widget* widget, bool isModalRenderChain) {
   if (!widget->_visible) return;
   context.push(widget->transform2D);
   if (auto canvas = widget->as<Canvas>()) {
      auto subCanvas = canvas.value();
      renderOffscreen(context, subCanvas);
      //draw the render target
      drawRenderTargetRect(subCanvas->readRenderTarget(), subCanvas->getSizeRect(), subCanvas->getSizeRect(), Colors::none);
   } else {
      if (widget->_modal && !isModalRenderChain) {
         context.recordModal();
      } else {
         widget->render2DBegin(context);
         widget->render2D(context);
         widget->render2DEnd(context);
      }
      //Clip the child subtree if the widget asks for it. Scissor regions are in canvas
      //(render target) space and are unaffected by the matrix stack, so the rect gets
      //transformed explicitly rather than relying on context.push above.
      std::optional<ScopeScissor> childClip;
      if (auto clipRect = widget->getChildClipRect()) {
         childClip.emplace(widget->getGlobalTransform(), clipRect.value());
      }
      for (auto& child : widget->getChildrenAs<Widget>()) {
         doRender(context, child);
      }
   }
   context.pop();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::renderOffscreen(RenderContext& context, Canvas* canvas) {
   //freeze the render context and switch to the canvas's texture
   auto frozenContext = context.freeze();
   //destroyed before frozenContext, which then reverts to the original render context
   RenderContext newContext(canvas->_renderTarget);
   canvas->renderProcess(newContext);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::doRenderModal(RenderContext& context, Widget* widget) {
   context.push(context.getModalTransform());
   widget->render2DBegin(context);
   widget->render2D(context);
   widget->render2DEnd(context);
   //Same child clipping as doRender, but a modal is drawn at its recorded transform rather
   //than its position in the tree, so the clip region has to be derived from that instead
   //of from getGlobalTransform().
   std::optional<ScopeScissor> childClip;
   if (auto clipRect = widget->getChildClipRect()) {
      childClip.emplace(context.getModalTransform(), clipRect.value());
   }
   for (auto& child : widget->getChildrenAs<Widget>()) {
      doRender(context, child, true);
   }
   context.pop();
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::render2D(RenderContext&) const {
   drawRectangle(getSizeRect(), _overrideColor ? _overrideColor.value() : getTheme().palette.window);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::renderProcess(RenderContext& renderContext) {
   if (!_visible) return;
   if (!_retained) {
      ClearBackground(getTheme().palette.window);
   }

   render2DBegin(renderContext);
   render2D(renderContext);
   render2DEnd(renderContext);

   renderBackgroundLayer(renderContext);

   //draw foreground elements
   for (auto& child : _foreground.getValues()){
      if (auto widget = child->as<Widget>()) {
         doRender(renderContext, widget.value());
      }
   }

   //draw the modal widget and place it where it needs to go
   if (auto modal = getModal()){
      if (auto modalDrawable = modal->_node->as<Widget>()) {
         //find the canvas transform of the modal widget
         doRenderModal(renderContext, modalDrawable.value());
      }
   }

   //finally, draw tooltip
   if (auto toolTip = getToolTip()){
      auto toolTipText = toolTip->getToolTipText();
      auto& font = theme->font;
      auto textSize = measureText(toolTipText, font);
      static constexpr float PAD_X = 8;
      static constexpr float PAD_Y = 5;
      Rect<float> toolTipRect = Rect<float>(_toolTipPos + Pos<float>(20,20), textSize + Size<float>(PAD_X * 2, PAD_Y * 2));
      drawRectangleRounded(toolTipRect, Theme::roundness(toolTipRect, theme->metrics.radius), theme->metrics.segments, theme->palette.tooltip);
      drawText(toolTipText, toolTipRect.topLeft() + Pos<float>(PAD_X, PAD_Y), font, theme->palette.onAccent, font->size, font->spacing);
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::renderBackgroundLayer(RenderContext& renderContext) {
   //render background elements, which are affected by camera transform
   auto cameraMode = renderContext.cameraContext(camera);
   for (auto& child : _background.getValues()){
      if (auto widget = child->as<Widget>()) {
         doRender(renderContext, widget.value());
      }
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled Canvas::_processBackgroundInput(const InputEvent& event) {
   for (auto& child : _background.getValues() | std::views::reverse) {
      if (auto isWidget= child->as<Widget>()) {
         std::unique_ptr<MouseEvent::ScopeTransformer> xformer;
         if (event.isMouse()){
            xformer = make_unique<MouseEvent::ScopeTransformer>(*event.isMouse().value(), isWidget.value()->getLocalTransform(), isWidget.value()->size, getCameraTransform());
         }
         if (auto handled = isWidget.value()->_processInput(event)) return handled;
      }
   }
   return nullptr;
}

/////////////////////////////////////////////////////////////////////////////////////////
CanvasSpace<Pos<float>> Canvas::getMousePos() {
   return InputManager::getMousePos().get();
}

/////////////////////////////////////////////////////////////////////////////////////////
//the camera over a widget of this canvas, however deep it is: none over what's in the foreground
static std::optional<Transform2D> cameraOver(const Canvas& canvas, const Widget* widget) {
   while (widget) {
      if (canvas.isInForeground(widget)) return {};
      if (canvas.isInBackground(widget)) break;
      widget = widget->getParentWidget().value_or(nullptr);
   }
   return canvas.getCameraTransform();
}

/////////////////////////////////////////////////////////////////////////////////////////
Handled Canvas::_processInput(const InputEvent& event) {
   if (!_visible) return nullptr;
   // if (_inputContext) {
   //    auto handled = _inputContext->handleInput(event);
   //    if (handled) return handled;
   // }

   auto isMouse = event.isMouse(); //cache this for speed

   //remember where the tooltip was asked for. The mouse is already in our space here, however we're placed (nested in
   // another canvas, behind its camera, or on a panel in a 3D scene), and that's where the tooltip will be drawn.
   if (event.eventId == InputEventMouseToolTip::ID && !event.toEvent<InputEventMouseToolTip>().isCancel) {
      _toolTipPos = isMouse.value()->getLocalPos();
   }

   //lets us catch and do stuff with unhandled input on the canvas level
   // only reacts to handled input, after it has fallen out of scope
   struct HandledInputInterceptor {
      HandledInputInterceptor(Canvas* canvas, const InputEvent& event)
      : canvas(canvas)
      , event(event)
      , cachedMouseData(event.isMouse() ? *event.isMouse().value() : decltype(cachedMouseData)())
      {}
      ~HandledInputInterceptor(){
         if (!handled) return;
         switch (event.eventId){
            case InputEventMouseToolTip::ID:{
               auto& ttEvent = event.toEvent<InputEventMouseToolTip>();
               if (ttEvent.isCancel) {
                  canvas->setToolTip(nullptr);
               } else if (!handled.handler->getToolTipText().empty()) {
                  // Set tooltip on the handler's own canvas, fallback to interceptor's canvas
                  if (auto handlerCanvas = handled.handler->getInputCanvas()) {
                     handlerCanvas.value()->setToolTip(handled.handler);
                  } else {
                     canvas->setToolTip(handled.handler);
                  }
               }
               break;}
            case InputEventMouseMotion::ID:{
               canvas->setToolTip(nullptr);
               break;}
            case InputEventMouseHover::ID:{
               // if the canvas took the hover itself, nothing inside it is under the mouse any more
               if (handled.handler == canvas) canvas->setHover(nullptr);
               // Set hover on the handler's own canvas, fallback to interceptor's canvas
               if (auto handlerCanvas = handled.handler->getInputCanvas()) {
                  handlerCanvas.value()->setHover(handled.handler);
               } else {
                  canvas->setHover(handled.handler);
               }
               break;}
         }
         //return mouse data to its original state
         if (auto mouseData = event.isMouse()) {
            *mouseData.value() = cachedMouseData.value();
         }
      }
      HandledInputInterceptor& operator=(const Handled& h){handled = h; return *this;}
      operator bool(){return handled;}
      operator Handled&(){return handled;}

   private:
      Handled handled = nullptr;
      Canvas* canvas = nullptr;
      std::optional<const MouseEvent> cachedMouseData;
      const InputEvent& event;
   };

   HandledInputInterceptor handled(this, event);

   //query modal widgets first. A modal widget consumes input even if unhandled and prevents anyone else from getting it.
   if (auto modal = getModal()){
      std::unique_ptr<MouseEvent::ScopeTransformer> scopeXformer;
      if (event.isMouse()) {
         //subtract off the modal widget's transform to avoid double-apply
         auto modalXform = modal->getCanvasTransform().get();
         scopeXformer = make_unique<MouseEvent::ScopeTransformer>(*event.isMouse().value(), modalXform, modal->size, cameraOver(*this, modal));
      }
      handled = modal->_processInput(event);
      // A modal can delegate hover to its children. Empty space leaves no row hovered.
      if (!handled && modal->_handleAllModalInput && event.eventId == InputEventMouseHover::ID)
         setHover(nullptr);
      if (modal->_handleAllModalInput || handled) return handled;
   }

   //then focused widgets (not one hidden, by its own visibility or an ancestor's: it can't be clicked, or typed into)
   if (auto focused = getFocus(); focused && focused->getIsRendering()){
      std::unique_ptr<MouseEvent::ScopeTransformer> scopeXformer;
      if (event.isMouse()) {
         //subtract off the focus widget's transform to avoid double-apply
         auto focusTransform = focused->getCanvasTransform().get();
         scopeXformer = make_unique<MouseEvent::ScopeTransformer>(*event.isMouse().value(), focusTransform, focused->size, cameraOver(*this, focused));
      }
      handled = focused->_processInput(event);
      if (handled) return handled;
   }

   //outside input should still propogate to focused, modal, and foreground widgets
   if (_ignoreOutsideInput && !isFocused() && !isModal()) {
      if (isMouse && !isMouse.value()->isInside()){
         return nullptr;
      }
   }

   //then foreground (which is unaffected by camera transform)
   for (auto& child : _foreground.getValues() | std::views::reverse) {
      if (auto widget = child->as<Widget>()){
         //transform mouse input into our own coordinate space
         std::unique_ptr<MouseEvent::ScopeTransformer> xformer;
         if (event.isMouse()) {
            // Logger::debug() << w->getName() << " local pos before = " << e.isMouse().value()->getLocalPos() << (e.isMouse().value()->isInside() ? " inside " : "")  << endl;
            xformer = make_unique<MouseEvent::ScopeTransformer>(*event.isMouse().value(), widget.value()->getLocalTransform(), widget.value()->getSize());
         }
         handled = widget.value()->_processInput(event);
         if (handled) return handled;
      }
   }

   //then background (which is affected by camera transorm)
   // this here is "normal" input
   handled = _processBackgroundInput(event);
   if (handled) return handled;

   //penultimately, we attempt to handle it ourselves as foreground input
   handled = __process_unhandled_input(event);
   if (handled) return handled;

   //finally we publish the input
   UnhandledInputEvent unhandledInputEvent(this, event);
   publishMutable(unhandledInputEvent);
   return unhandledInputEvent.handled;
}

/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////
optional<TypeNode*> moveLayerSafetyChecks(Canvas* canvas, Widget* widget, const std::string& fxName){
   //check canvas is in good state
   if (!canvas){
      Logger::error() << "Canvas: " << fxName << " - Null canvas!" << endl;
      return {};
   }

   //check null widget
   if (!widget) {
      Logger::error() << "Canvas: " << fxName << " - Null widget!" << endl;
      return {};
   }

   //check null node
   auto node = widget->getNode();
   if (!node) {
      Logger::error() << "Canvas: " << fxName << " - Null node!" << endl;
      return {};
   }

   //ensure the widget is a child of the canvas
   TypeNode* parent = node->getParent();
   if (!parent){
      Logger::error() << "Canvas (" << canvas->getName() << "): " << fxName << " - widget " << node->getName() << " must be a child of this canvas at this time" << endl;
      return {};
   } else if (node->getParent() != canvas->getNode()){
      Logger::error() << "Canvas (" << canvas->getName() <<  "): " << fxName << " - widget " << node->getName() << " must be a child of this canvas" << endl;
      return {};
   }
   return node;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::moveToForeground(Widget* widget) {
   if (auto node = moveLayerSafetyChecks(this, widget, "moveToForeground")) {
      _background.remove(node.value());
      _foreground.add(node.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Canvas::moveToBackground(Widget* widget) {
   if (auto node = moveLayerSafetyChecks(this, widget, "moveToBackground")) {
      _foreground.remove(node.value());
      _background.add(node.value());
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
Canvas::BackgroundSpace Canvas::toBackgroundPos(const Pos<float>& p) const {
   return (Pos<float>)GetScreenToWorld2D(Vector2(p), getCamera());
}

/////////////////////////////////////////////////////////////////////////////////////////
Pos<float> Canvas::toForegroundPos(const BackgroundSpace& p) const {
   return (Pos<float>)GetWorldToScreen2D(Vector2(p.get()), getCamera());
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Pos<float>> Canvas::toChildPos(const Widget* child, const Pos<float>& p) const {
   if (auto xform = getChildXform(child)) return Pos<float>(xform->inverse().transform(p));
   return {};
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<Transform2D> Canvas::getChildXform(const Widget* child) const {
   if (isInBackground(child)) {
      //its place on the canvas first, then the camera over that
      Transform2D xform = child->getLocalTransform();
      return xform *= getCameraTransform();
   }
   if (isInForeground(child)) {
      return child->getLocalTransform();
   }
   return {};
}