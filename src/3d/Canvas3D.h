#pragma once
#include <array>
#include <vector>
#include "Canvas.h"
#include "Light3D.h"

namespace ReyEngine {

   class Canvas3D : public Canvas {
   public:
      static constexpr size_t MAX_LIGHTS = 8;
      // A 2D Canvas that is the child of a 3D node is drawn as a flat panel in that node's local XY plane, facing +Z,
      // and is offered input wherever the mouse falls on it. Within the plane, the canvas is placed by its own 2D
      // transform, in pixels, with PIXELS_PER_UNIT pixels to a unit and y pointing down as in 2D (so by default its top
      // left corner is at the node's origin). Scale or move the node to size or place the panel.
      static constexpr R_FLOAT PIXELS_PER_UNIT = 100;
      // where a point on such a panel (in the canvas's space) lies in the space of its node, and vice versa
      [[nodiscard]] static Pos3<R_FLOAT> panelToNodePos(const Canvas* panel, const Pos<R_FLOAT>& panelPos);
      [[nodiscard]] static Pos<R_FLOAT> nodeToPanelPos(const Canvas* panel, const Pos3<R_FLOAT>& nodePos); //ignores z
      REYENGINE_OBJECT(Canvas3D)
      Canvas3D()
      : _camera3D({{0,0,5}, {0,0,0}, {0,1,0}, 45.0f, CAMERA_PERSPECTIVE})
      {}
      /// where the camera is, what it looks at and which way is up, in scene space
      struct CameraPose {
         Pos3<float> position, target;
         Vec3<float> up;
      };
      void setCameraPose(const CameraPose& pose){_camera3D.position = pose.position; _camera3D.target = pose.target; _camera3D.up = pose.up;}
      [[nodiscard]] CameraPose getCameraPose() const {return {Pos3<float>(_camera3D.position), Pos3<float>(_camera3D.target), Vec3<float>(_camera3D.up)};}
      /// the vertical field of view, in degrees (perspective cameras)
      void setFieldOfView(float degrees){_camera3D.fovy = degrees;}
      [[nodiscard]] float getFieldOfView() const {return _camera3D.fovy;}
      /// Clip planes for the main 3D scene pass (0 or negative falls back to rlgl's global clip planes).
      void setClipPlanes(float nearPlane, float farPlane){_nearPlane = nearPlane; _farPlane = farPlane;}
      [[nodiscard]] float getNearClip() const {return _nearPlane;}
      [[nodiscard]] float getFarClip() const {return _farPlane;}
      /// Clip planes for the depth-cleared foreground pass (nodes with Drawable3D::setForeground(true)).
      void setForegroundClipPlanes(float nearPlane, float farPlane){_foregroundNear = nearPlane; _foregroundFar = farPlane;}
      /// Use 32-bit float Reversed-Z depth when the GL context supports glClipControl (on by default).
      void setReversedZ(bool enabled){_reversedZ = enabled;}
      [[nodiscard]] bool getReversedZ() const {return _reversedZ;}
      // The camera the 3D scene is viewed through. Like Canvas::getCamera (which still applies to any 2D widgets
      // in the background layer), this is the raylib camera itself.
      Camera3D& getCamera3D(){return _camera3D;}
      const Camera3D& getCamera3D() const {return _camera3D;}
      // 3D counterparts of toBackgroundPos/toForegroundPos.
      // The ray from the camera through a point in canvas space, in scene space
      [[nodiscard]] Ray3D toBackgroundRay(const Pos<float>& canvasPos) const;
      // Where a point in scene space appears on the canvas
      [[nodiscard]] Pos<float> toForegroundPos(const Pos3<float>& scenePos) const;
      using Canvas::toForegroundPos;

      // the nearest pickable, visible node under a point on the canvas (or along a scene space ray)
      [[nodiscard]] std::optional<Hit3D> pick(const Pos<float>& canvasPos) const {return pick(toBackgroundRay(canvasPos));}
      [[nodiscard]] std::optional<Hit3D> pick(const Ray3D& sceneRay) const;

      // lighting comes from Light3D nodes in the scene (at most MAX_LIGHTS are used). With none, everything is drawn unlit.
      // Optional outdoor lighting. Shadow distances are half-widths in world units, zero disables them.
      struct Environment {
         ColorRGBA ground{0,0,0,255}, haze{0,0,0,255};
         bool hemispheric = false;
         float fogDensity = 0, nearShadow = 0, farShadow = 0;
         int resolution = 2048;
         bool occlusion = false; // half-size depth buffer, radius in scene units
         float occlusionRadius = .7f;
         float contrast = 1, saturation = 1;
      };
      void setEnvironment(const Environment& environment){_environment = environment;}
      void setAmbientLight(const ColorRGBA& color){_ambient = color;}
      const ColorRGBA& getAmbientLight() const {return _ambient;}

      // Another canvas's 3D scene to show instead of our own children, through our own camera: a second camera in the
      // same world, such as a security monitor that is itself a panel in that scene. Its lights, sky and ambient light
      // are used. Our own 2D widgets are still drawn over it. Null shows our own scene again. The source has to
      // outlive this canvas (it's simplest when this canvas is a panel somewhere in the source's scene).
      // While a borrowed scene is drawn, the panels in it are not redrawn (they keep their last picture), and this
      // canvas's own panel is left out, so monitors can't draw each other without end.
      void setSceneSource(Canvas3D* source){_sceneSource = source == this ? nullptr : source;}
      [[nodiscard]] Canvas3D* getSceneSource() const {return _sceneSource;}
      // As a panel, redraw only every n-th frame, keeping the last picture in between (1: every frame)
      void setRedrawEvery(int frames){_redrawEvery = frames < 1 ? 1 : frames;}
      [[nodiscard]] int getRedrawEvery() const {return _redrawEvery;}
      // Leave out nodes whose bounds (getLocalBounds) the camera can't see; on unless turned off (to compare). Their
      // children are still drawn, if seen; nodes without bounds always are.
      void setFrustumCulling(bool cull){_frustumCulling = cull;}
      [[nodiscard]] bool getFrustumCulling() const {return _frustumCulling;}
      // the nodes drawn and those culled, the last time this canvas drew its scene
      [[nodiscard]] RenderContext3D::Counts getDrawCounts() const {return _drawCounts;}

   protected:
      // the 3D scene is the background layer. 2D widgets (in either layer) are drawn over it, like a HUD.
      void renderBackgroundLayer(RenderContext&) override;
      // just the 3D scene, through the 3D camera, into whatever's being drawn to: without the 2D widgets, so a subclass
      // can also draw it into a render target of its own
      void renderScene3D(RenderContext&);
      void __on_descendant_added_to_tree(TypeNode* child) override;
      void __on_descendant_removed_from_tree(TypeNode* child) override;
      // draw a 3D node and its 3D descendants. The 3D counterpart of Canvas::doRender
      /// what's see-through, put off till everything opaque's drawn: with where it was, and how far from the eye
      struct Deferred3D {Internal::Drawable3D* drawable; Transform3D transform; float far;};
      /// a foreground subtree collected during the world pass to be drawn after a depth clear
      struct Foreground3D {Internal::Drawable3D* drawable; Transform3D parentTransform;};
      /// draws the opaque, and adds the see-through to deferred (null: draws them all as they come)
      static void doRender3D(RenderContext3D&, Internal::Drawable3D*, std::vector<Deferred3D>* deferred = nullptr,
                             std::vector<Foreground3D>* foreground = nullptr);
      /// then those, furthest first, blended, without writing depth
      static void renderDeferred(RenderContext3D&, std::vector<Deferred3D>& deferred);
      // find the visible lights in a 3D subtree
      static void collectLights(Internal::Drawable3D*, std::vector<const Light3D*>&);
      // draw the 2D canvases in a 3D subtree into their render targets, ready to be drawn as panels in the scene
      static void renderPanels(RenderContext&, Internal::Drawable3D*);
      // draw a panel in the current local space of the 3D context
      static void drawPanel(const RenderContext3D&, Canvas* panel);
      // the distance along a ray (in the space of a panel's node) to where it crosses the panel's plane, if it does
      [[nodiscard]] static std::optional<R_FLOAT> intersectPanelPlane(const Ray3D& nodeRay);
      // the 3D scene is the background layer for input too: 2D widgets in it get first refusal, then the 3D nodes,
      // which are offered input just as widgets are (see Node3D).
      Handled _processBackgroundInput(const InputEvent&) override;
      // nothing in the scene can be under the mouse once it has left the canvas
      void _on_mouse_exit() override {setHover(nullptr);}

   private:
      void loadGpuResources();
      void uploadLightUniforms(const std::vector<const Light3D*>& lights, const ColorRGBA& ambient);
      // as a panel: whether this frame is one to redraw on (counting the frames)
      bool dueForRedraw(){return _redrawCount++ % _redrawEvery == 0;}

      Camera3D _camera3D;
      Node3D* _mousePick = nullptr; //while input is being dispatched, the node under the mouse
      ColorRGBA _ambient = {40, 40, 40, 255};
      Canvas3D* _sceneSource = nullptr;
      int _redrawEvery = 1;
      unsigned _redrawCount = 0;
      bool _frustumCulling = true;
      RenderContext3D::Counts _drawCounts;
      static inline Canvas3D* _borrowing = nullptr; //the canvas drawing a borrowed scene just now, if one is

      // GPU resources, created lazily on first render since they need a GL context
      struct DepthMaps;
      std::shared_ptr<DepthMaps> _depthMaps;
      Environment _environment;
      void renderDepth(RenderContext3D&, Internal::Drawable3D*);
      void prepareEnvironment(Canvas3D& scene, const std::vector<const Light3D*>& lights,
                              const Matrix& view, const Matrix& baseProj, float nearPlane, float farPlane, bool reversedZ);
      float _nearPlane = 0, _farPlane = 0;
      float _foregroundNear = 0.01f, _foregroundFar = 10.f;
      bool _reversedZ = true;
      bool _gpuLoaded = false;
      std::shared_ptr<ReyShader> _lightShader;
      std::shared_ptr<ReyShader> _skinnedLightShader, _skinnedFlatShader; //for skinned meshes, lit and not
      template <typename T> using Uniform = ReyShader::ShaderValue<ReyShader::Uniform, T>;
      struct LightUniforms {
         Uniform<Vec3<float>> viewPos, ambient, lightVector, lightColor;
         Uniform<int> lightCount, lightType;
         Uniform<float> lightRange;
      };
      std::array<LightUniforms, 2> _uniforms; //the light shader's, and the skinned light shader's
      friend class Node3D;
   };
}
