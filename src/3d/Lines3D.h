#pragma once
#include <vector>
#include "Node3D.h"

namespace ReyEngine {
   /// Lines that come and go each frame (tracers, outlines of what's moving), a pixel wide, each its own color: drawn in
   /// one batch. Fill getLines() each frame (in its local space). Opaque by default; setBlend(ALPHA) for ones that fade.
   /// (For many lines that don't change, LineMesh3D keeps them on the GPU.)
   class Lines3D : public Node3D {
   public:
      REYENGINE_OBJECT(Lines3D)
      struct Line {
         Vec3<float> a, b;
         ColorRGBA color;
      };
      explicit Lines3D(Blend3D blend = Blend3D::OPAQUE){setBlend(blend);}
      [[nodiscard]] std::vector<Line>& getLines(){return _lines;}
      [[nodiscard]] const std::vector<Line>& getLines() const {return _lines;}
      void clear(){_lines.clear();}
      void add(const Vec3<float>& a, const Vec3<float>& b, const ColorRGBA& color){_lines.push_back({a, b, color});}
      /// a box's edges: about center, along three unit axes, half its size along each
      void addBoxEdges(const Vec3<float>& center, const std::array<Vec3<float>, 3>& axes, const Vec3<float>& half, const ColorRGBA& color);
      /// a capsule's outline
      void addCapsuleEdges(const Vec3<float>& a, const Vec3<float>& b, float radius, const ColorRGBA& color, int slices = 8, int rings = 3);
   protected:
      void render3D(RenderContext3D&) const override;
   private:
      std::vector<Line> _lines;
   };
}
