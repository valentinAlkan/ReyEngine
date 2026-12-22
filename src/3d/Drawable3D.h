#pragma once
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <vector>
#include "Positionable3D.h"
#include "Resources3D.h"
#include "Shapes3D.h"
#include "Frustum3D.h"

namespace ReyEngine {
   class Canvas3D;
   class RenderContext3D;

   /// a corner of a triangle drawn straight, without a mesh (see TriangleBatch3D)
   struct ColoredVertex3D {
      Vec3<float> pos;
      ColorRGBA color;
   };

   struct TriangleOptions {
      bool cullBackFaces = true; //false: each triangle is seen from both sides
      bool depthTest = true;     //false: drawn over whatever's been drawn already, near or far (a handle, say: drawn see-through, as Blend3D::ALPHA, it comes after everything opaque, so over all of it)
   };

   /// How a node's drawing goes over what's behind it. Anything but OPAQUE is see-through: Canvas3D draws those after
   /// everything opaque, furthest first, without writing depth (so they hide nothing drawn after them, and what's
   /// behind them shows through), each blended by its alpha, or added (light: a flash, a glow).
   /// DECAL is for what lies flat on surfaces, one over another at the same height (stains): drawn after everything opaque
   /// and before the rest, hidden by what's in front of it, but each thing it draws over whatever it's drawn already,
   /// so they don't fight over which is on top.
   enum class Blend3D {OPAQUE, ALPHA, ADDITIVE, DECAL};

   /// Triangles drawn straight to the screen, for what changes too often to be worth a mesh. Made by
   /// RenderContext3D::beginTriangles; vertices go in three to a triangle, in the context's current local space. All of
   /// them are drawn when the batch goes out of scope, with its options, and then the settings before it are put back.
   class TriangleBatch3D {
   public:
      TriangleBatch3D(const TriangleBatch3D&) = delete;
      TriangleBatch3D& operator=(const TriangleBatch3D&) = delete;
      ~TriangleBatch3D();
      void add(const ColoredVertex3D&);
      void add(std::span<const ColoredVertex3D>);
      /// a sphere: rings + 2 bands from pole to pole, slices pieces around
      void addSphere(const Vec3<float>& center, float radius, const ColorRGBA& color, int rings = 8, int slices = 10);
      /// a box, square to the axes
      void addBox(const Vec3<float>& center, const Size3<float>& size, const ColorRGBA& color);
      /// a cylinder, or a cone's frustum, from a (radius ra) to b (radius rb), capped
      void addCylinder(const Vec3<float>& a, const Vec3<float>& b, float ra, float rb, const ColorRGBA& color, int slices = 8);
   private:
      friend class RenderContext3D;
      TriangleBatch3D(const Transform3D& transform, const TriangleOptions& options);
      TriangleOptions _options;
   };

   /// Lines drawn straight to the screen, a pixel wide, for what changes too often for a LineMesh3D. Made by
   /// RenderContext3D::beginLines; in the context's current local space; drawn when the batch goes out of scope.
   class LineBatch3D {
   public:
      LineBatch3D(const LineBatch3D&) = delete;
      LineBatch3D& operator=(const LineBatch3D&) = delete;
      ~LineBatch3D();
      void add(const Vec3<float>& a, const Vec3<float>& b, const ColorRGBA& color);
      /// lines given as points, two to a line
      void add(std::span<const Vec3<float>> points, const ColorRGBA& color);
      /// a box's edges: about center, along three unit axes, half its size along each
      void addBoxEdges(const Vec3<float>& center, const std::array<Vec3<float>, 3>& axes, const Vec3<float>& half, const ColorRGBA& color);
      /// a capsule's outline: rings about its ends, lines down its sides, arcs over its ends
      void addCapsuleEdges(const Vec3<float>& a, const Vec3<float>& b, float radius, const ColorRGBA& color, int slices = 8, int rings = 3);
   private:
      friend class RenderContext3D;
      explicit LineBatch3D(const Transform3D& transform);
   };

   /// 3D counterpart of RenderContext. Tracks the global transform of whatever is currently being drawn
   /// as Canvas3D walks the tree, so nodes can draw in their own local space.
   class RenderContext3D {
   public:
      /// defaultShader is used for any material that hasn't been given a shader of its own (Canvas3D passes its
      /// lighting shader when there are lights). Null means raylib's default, unlit, shader.
      /// defaultSkinnedShader likewise, for skinned meshes (it must skin: see drawSkinnedMesh).
      explicit RenderContext3D(const std::shared_ptr<ReyShader>& defaultShader = nullptr, const std::shared_ptr<ReyShader>& defaultSkinnedShader = nullptr)
      : _defaultShader(defaultShader)
      , _defaultSkinnedShader(defaultSkinnedShader)
      {}
      void push(const Transform3D& local){_stack.push_back(_stack.empty() ? local : local * _stack.back());}
      //doesn't check for empty!
      void pop(){_stack.pop_back();}
      [[nodiscard]] Transform3D getTransform() const {return _stack.empty() ? Transform3D() : _stack.back();}
      /// draw a mesh in the current local space
      void drawMesh(const ReyMesh& mesh, const ReyMaterial& material) const {
         PolygonOffsetScope offset(material, _reversedZ);
         DrawMesh(mesh.getMesh(), resolve(material.getMaterial(), material.getShader() != nullptr), getTransform().matrix);
      }
      /// draw a mesh in the current local space unlit, as its material has it (as triangles drawn straight are: its
      /// colours as they are, whatever the lights)
      void drawMeshUnlit(const ReyMesh& mesh, const ReyMaterial& material) const {
         PolygonOffsetScope offset(material, _reversedZ);
         DrawMesh(mesh.getMesh(), material.getMaterial(), getTransform().matrix);
      }
      /// Draw a skinned mesh in the current local space, its vertices moved by bones: each its model transform times its
      /// inverse bind (Animation3D's skinningFromModel), as raylib matrices. A material without a shader of its own gets
      /// the default skinned shader; one with its own must skin (take boneMatrices, vertexBoneIds and vertexBoneWeights).
      /// The most dents a skinned mesh can be drawn with (the skinning shaders' dentAt, dentPush).
      static constexpr size_t MAX_SKINNED_DENTS = 16;
      /// A dent in a skinned mesh, in its own space as bound (before the bones move it): what's within radius of at is
      /// pushed by push at the middle, less further out ((1 - u²)² of it, u the distance over the radius), and shaded so.
      struct SkinDent {
         Vector3 at{};
         float radius = 0;
         Vector3 push{};
      };
      void drawSkinnedMesh(const ReyMesh& mesh, const ReyMaterial& material, std::span<const Matrix> skinning, std::span<const SkinDent> dents = {}) const {
         if (!_defaultSkinnedShader && !material.getShader()) return; //nothing to skin it with
         PolygonOffsetScope offset(material, _reversedZ);
         Mesh m = mesh.getMesh();
         m.boneMatrices = const_cast<Matrix*>(skinning.data()); //only read, by DrawMesh
         m.boneCount = (int)skinning.size();
         Material resolved = material.getMaterial();
         if (!material.getShader()) {
            resolved.shader = _defaultSkinnedShader->getShader();
            setDents(dents);
         }
         DrawMesh(m, resolved, getTransform().matrix);
      }
      /// The most parts a skinned mesh drawn with drawSkinnedParts can have (the skinning shaders' partColors).
      static constexpr size_t MAX_SKINNED_PARTS = 64;
      /// Draw a skinned mesh of several parts at once, with the default skinned shader: each vertex's part is its colour's
      /// red channel (0 to MAX_SKINNED_PARTS - 1), and partColors gives each part's colour (multiplying the material's),
      /// or a negative alpha for a part not drawn. A vertex whose colour names no part (255) is drawn white.
      void drawSkinnedParts(const ReyMesh& mesh, const ReyMaterial& material, std::span<const Matrix> skinning, std::span<const Vector4> partColors, std::span<const SkinDent> dents = {}) const {
         if (!_defaultSkinnedShader || partColors.size() > MAX_SKINNED_PARTS) return;
         PolygonOffsetScope offset(material, _reversedZ);
         Mesh m = mesh.getMesh();
         m.boneMatrices = const_cast<Matrix*>(skinning.data()); //only read, by DrawMesh
         m.boneCount = (int)skinning.size();
         Material resolved = material.getMaterial();
         resolved.shader = _defaultSkinnedShader->getShader();
         const int colors = _defaultSkinnedShader->location("partColors");
         if (colors >= 0 && !partColors.empty()) SetShaderValueV(resolved.shader, colors, partColors.data(), SHADER_UNIFORM_VEC4, (int)partColors.size());
         setDents(dents);
         DrawMesh(m, resolved, getTransform().matrix);
      }
      /// the default skinned shader's dents, for the next draw (every draw sets them: none, for most)
      void setDents(std::span<const SkinDent> dents) const {
         const Shader shader = _defaultSkinnedShader->getShader();
         const int count = (int)std::min(dents.size(), MAX_SKINNED_DENTS);
         const int countAt = _defaultSkinnedShader->location("dentCount");
         if (countAt >= 0) SetShaderValue(shader, countAt, &count, SHADER_UNIFORM_INT);
         if (count == 0) return;
         std::array<Vector4, MAX_SKINNED_DENTS> at{}, push{};
         for (int i = 0; i < count; i++) {
            at[i] = {dents[i].at.x, dents[i].at.y, dents[i].at.z, dents[i].radius};
            push[i] = {dents[i].push.x, dents[i].push.y, dents[i].push.z, 0};
         }
         const int atAt = _defaultSkinnedShader->location("dentAt"), pushAt = _defaultSkinnedShader->location("dentPush");
         if (atAt >= 0) SetShaderValueV(shader, atAt, at.data(), SHADER_UNIFORM_VEC4, count);
         if (pushAt >= 0) SetShaderValueV(shader, pushAt, push.data(), SHADER_UNIFORM_VEC4, count);
      }
      /// draw a model in the current local space, tinting all its materials
      void drawModel(const ReyModel& reyModel, const ColorRGBA& tint = Colors::white) const {
         const auto& model = reyModel.getModel();
         auto xform = MatrixMultiply(model.transform, getTransform().matrix);
         for (int i = 0; i < model.meshCount; i++) {
            auto material = model.materials[model.meshMaterial[i]];
            Color& color = material.maps[MATERIAL_MAP_DIFFUSE].color;
            Color original = color;
            color = ColorTint(color, (Color)tint);
            DrawMesh(model.meshes[i], resolve(material, false), xform);
            color = original;
         }
      }
      /// draw triangles without a mesh, in the current local space, until the batch goes out of scope
      [[nodiscard]] TriangleBatch3D beginTriangles(const TriangleOptions& options = {}) const {return {getTransform(), options};}
      /// draw lines without a mesh, in the current local space, until the batch goes out of scope
      [[nodiscard]] LineBatch3D beginLines() const {return LineBatch3D(getTransform());}
      /// where the camera is, in the scene (to sort what's see-through, nearest last)
      [[nodiscard]] const Vec3<float>& getEye() const {return _eye;}
      void setEye(const Vec3<float>& eye){_eye = eye;}
      /// what the camera sees, if what's drawn is to be culled to it (Canvas3D sets it; none: everything's drawn)
      [[nodiscard]] const std::optional<Frustum3D>& getFrustum() const {return _frustum;}
      void setFrustum(const std::optional<Frustum3D>& frustum){_frustum = frustum;}
      /// whether any of a box in the current local space can be seen (with no frustum: yes)
      [[nodiscard]] bool mayShow(const Box<float>& local) const {
         return !_frustum || _frustum->mayShow(local, getTransform().matrix);
      }
      /// whether this pass uses Reversed-Z [0, 1] clip depth (near = 1, far = 0)
      [[nodiscard]] bool isReversedZ() const {return _reversedZ;}
      void setReversedZ(bool reversedZ){_reversedZ = reversedZ;}
      /// the nodes drawn, and those left out as the camera couldn't see them (Canvas3D counts them)
      struct Counts {unsigned drawn = 0, culled = 0;};
      Counts counts;
   private:
      struct PolygonOffsetScope {
         PolygonOffsetScope(const ReyMaterial& material, bool reversedZ);
         ~PolygonOffsetScope();
         PolygonOffsetScope(const PolygonOffsetScope&) = delete;
         PolygonOffsetScope& operator=(const PolygonOffsetScope&) = delete;
      private:
         bool _active = false;
         bool _wasEnabled = false;
         float _prevFactor = 0, _prevUnits = 0;
      };
      [[nodiscard]] Material resolve(Material material, bool hasOwnShader) const {
         if (!hasOwnShader && _defaultShader) material.shader = _defaultShader->getShader();
         return material;
      }
      std::shared_ptr<ReyShader> _defaultShader, _defaultSkinnedShader;
      std::vector<Transform3D> _stack;
      Vec3<float> _eye;
      std::optional<Frustum3D> _frustum;
      bool _reversedZ = false;
   };

   namespace Internal {
      /// 3D counterpart of Drawable2D: something in the tree that has a transform and can be drawn by a Canvas3D.
      class Drawable3D
         : public ReyObject
         , public Positionable3D {
      public:
         REYENGINE_OBJECT(Drawable3D)
         [[nodiscard]] inline std::optional<Canvas3D*> getCanvas3D(){if (_canvas3D) { return _canvas3D; } else {return std::nullopt;}}
         [[nodiscard]] inline std::optional<const Canvas3D*> getCanvas3D() const {return const_cast<Drawable3D*>(this)->getCanvas3D();}
         [[nodiscard]] inline bool getVisible() const {return _visible;}
         inline void setVisible(bool newValue){ _visible = newValue; __on_visibility_changed();}
         /// how what it draws goes over what's behind it (its children each have their own): see Blend3D
         [[nodiscard]] inline Blend3D getBlend() const {return _blend;}
         inline void setBlend(Blend3D blend){_blend = blend;}
         /// Seen only through its own canvas's camera: left out (with its children) when another canvas shows the scene
         /// (Canvas3D::setSceneSource), as a first person view's held gun is, which is drawn at the eye.
         [[nodiscard]] inline bool getOwnViewOnly() const {return _ownViewOnly;}
         inline void setOwnViewOnly(bool only){_ownViewOnly = only;}
         /// Drawn in a separate depth-cleared foreground pass after the world, with Canvas3D's foreground clip planes
         /// (so close viewmodels never force a tiny world near plane or clip into walls). Excluded from shadows and AO.
         [[nodiscard]] inline bool getForeground() const {return _foreground;}
         inline void setForeground(bool foreground){_foreground = foreground;}
         /// Around whatever this draws itself (not its children), in its local space; none if it can't say. Canvas3D
         /// doesn't draw one whose box the camera can't see (its children it still asks); one without is always drawn.
         /// Nodes the mouse picks are hit by it too (Node3D::intersectRay).
         [[nodiscard]] virtual std::optional<Box<R_FLOAT>> getLocalBounds() const {return {};}
      protected:
         virtual void render3D(RenderContext3D&) const = 0;
         virtual void render3DBegin(RenderContext3D&){}
         virtual void render3DEnd(RenderContext3D&){}
         virtual void __on_visibility_changed(){}
         bool _visible = true;
         Blend3D _blend = Blend3D::OPAQUE;
         bool _ownViewOnly = false;
         bool _foreground = false;
      private:
         Canvas3D* _canvas3D = nullptr;
      friend class ReyEngine::Canvas3D;
      };
   }
}
