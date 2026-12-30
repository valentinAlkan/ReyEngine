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
         if (_depthOnly && !material.getShader() && mesh.getMesh().vaoId) {drawDepthOnly(mesh, material); return;}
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
      /// A lattice a skinned mesh is bent by (a vehicle crumpled), in its own space as bound (before the bones move it):
      /// grid points step apart from origin, nx by ny by nz of them, each's move a texel of a float texture (RGB, nx wide
      /// and ny * nz high: grid point (x, y, z) at (x, y + ny * z)). Each vertex is moved as the 8 grid points about it
      /// are (trilinearly; off the grid, as its nearest cell's), and shaded as the lattice is bent there.
      struct SkinLattice {
         Vector3 origin{};
         Vector3 step{1, 1, 1};
         int nx = 0, ny = 0, nz = 0;
         unsigned int texture = 0;
      };
      /// the texture unit a skinned mesh's lattice is bound to while it's drawn (the canvas's shadows and occlusion use 12 to 14)
      static constexpr int SKIN_LATTICE_SLOT = 15;
      void drawSkinnedMesh(const ReyMesh& mesh, const ReyMaterial& material, std::span<const Matrix> skinning, const SkinLattice* lattice = nullptr) const {
         if (!_defaultSkinnedShader && !material.getShader()) return; //nothing to skin it with
         PolygonOffsetScope offset(material, _reversedZ);
         Mesh m = mesh.getMesh();
         m.boneMatrices = const_cast<Matrix*>(skinning.data()); //only read, by DrawMesh
         m.boneCount = (int)skinning.size();
         Material resolved = material.getMaterial();
         const bool skinnedDefault = !material.getShader();
         if (skinnedDefault) {
            resolved.shader = _defaultSkinnedShader->getShader();
            setLattice(lattice);
            setPartColors({});
         }
         DrawMesh(m, resolved, getTransform().matrix);
         if (skinnedDefault) unbindPartColors();
         if (lattice && lattice->texture) unbindLattice();
      }
      /// The most parts a skinned mesh drawn with drawSkinnedParts can have (the skinning shaders' partColors).
      static constexpr size_t MAX_SKINNED_PARTS = 512; //(a part is its vertices' colour's red and green channels, red the low byte)
      /// Draw a skinned mesh of several parts at once, with the default skinned shader: each vertex's part is its colour's
      /// red and green channels (red + 256 green, 0 to MAX_SKINNED_PARTS - 1), and partColors gives each part's colour (multiplying the material's),
      /// or a negative alpha for a part not drawn. A vertex whose colour names no part (white: 65535) is drawn white.
      /// Only the runs of its indices given (first, how many; at most 64, or all), if any: the vertices of the rest aren't
      /// worked through at all.
      void drawSkinnedParts(const ReyMesh& mesh, const ReyMaterial& material, std::span<const Matrix> skinning, std::span<const Vector4> partColors, const SkinLattice* lattice = nullptr,
                            std::span<const std::array<int, 2>> runs = {}) const {
         if (!_defaultSkinnedShader || partColors.size() > MAX_SKINNED_PARTS) return;
         PolygonOffsetScope offset(material, _reversedZ);
         Mesh m = mesh.getMesh();
         m.boneMatrices = const_cast<Matrix*>(skinning.data()); //only read, by DrawMesh
         m.boneCount = (int)skinning.size();
         Material resolved = material.getMaterial();
         resolved.shader = _defaultSkinnedShader->getShader();
         setPartColors(partColors);
         setLattice(lattice);
         if (!runs.empty() && runs.size() <= 64) rlSetNextElementRanges(&runs.front()[0], (int)runs.size());
         DrawMesh(m, resolved, getTransform().matrix);
         unbindPartColors();
         if (lattice && lattice->texture) unbindLattice();
      }
      /// the default skinned shader's lattice, for the next draw (every draw sets it: none, for most)
      void setLattice(const SkinLattice* lattice) const;
      static void unbindLattice();
      /// the texture unit the default skinned shader's part colours are bound to while it draws
      static constexpr int SKIN_PARTS_SLOT = 16;
      /// The default skinned shader's part colours, for the next draw: a texel each of a float texture (a uniform array
      /// of MAX_SKINNED_PARTS, with the bones, was past the 1024 vectors NVIDIA allows a vertex shader, so the shader
      /// didn't link there). None: every vertex white.
      void setPartColors(std::span<const Vector4> partColors) const;
      static void unbindPartColors();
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
      /// A depth pass (Canvas3D's shadow maps and occlusion depth): meshes without a shader of their own are drawn with
      /// the default shader, bound once and left bound, only their matrices set, not through raylib's DrawMesh, which
      /// sets up the whole material and unbinds the shader each draw (on NVIDIA's driver several microseconds a draw,
      /// thousands a frame). The default shader may only read the matrices and vertex positions. endDepthOnly() unbinds it.
      void setDepthOnly(bool depthOnly){_depthOnly = depthOnly;}
      static void endDepthOnly();
      /// the nodes drawn, and those left out as the camera couldn't see them (Canvas3D counts them)
      struct Counts {unsigned drawn = 0, culled = 0;};
      Counts counts;
      /// The polygon offset (depth bias) OpenGL has: kept here, as only the 3D canvas changes it, so it's never asked
      /// for (a glGet makes a threaded driver, NVIDIA's, catch up with all that's been sent first: a stall each time).
      /// Change it only through setPolygonOffset.
      struct PolygonOffset {bool on = false; float factor = 0, units = 0;};
      static PolygonOffset polygonOffset;
      static void setPolygonOffset(const PolygonOffset& offset);
   private:
      struct PolygonOffsetScope {
         PolygonOffsetScope(const ReyMaterial& material, bool reversedZ);
         ~PolygonOffsetScope();
         PolygonOffsetScope(const PolygonOffsetScope&) = delete;
         PolygonOffsetScope& operator=(const PolygonOffsetScope&) = delete;
      private:
         bool _active = false;
         PolygonOffset _before;
      };
      void drawDepthOnly(const ReyMesh& mesh, const ReyMaterial& material) const;
      bool _depthOnly = false;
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
         /// Whether what it draws itself (not its children) goes into the depth passes: the sun's shadow maps and the
         /// depth ambient occlusion is worked out from. Off for things too small for their shadow to show (debris,
         /// crumbs), each a draw in each of those passes.
         [[nodiscard]] inline bool getCastsShadow() const {return _castsShadow;}
         inline void setCastsShadow(bool casts){_castsShadow = casts;}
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
         bool _castsShadow = true;
      private:
         Canvas3D* _canvas3D = nullptr;
      friend class ReyEngine::Canvas3D;
      };
   }
}
