#pragma once
#include <vector>
#include "Node3D.h"

namespace ReyEngine {
   /// Many small round things that come and go each frame (smoke, dust, sparks, flashes, drops): balls, drawn in one
   /// batch, without a node or a mesh apiece. Fill getParticles() each frame (in its local space). See-through by
   /// default (Blend3D::ALPHA: drawn after everything opaque, and its particles furthest first); setBlend(OPAQUE) for
   /// solid ones, ADDITIVE for light.
   class Particles3D : public Node3D {
   public:
      REYENGINE_OBJECT(Particles3D)
      struct Particle {
         Vec3<float> at;
         float radius;
         ColorRGBA color;
      };
      /// how round they are: rings + 2 bands from pole to pole, slices pieces around
      explicit Particles3D(Blend3D blend = Blend3D::ALPHA, int rings = 5, int slices = 7)
      : _rings(rings), _slices(slices) {setBlend(blend);}
      [[nodiscard]] std::vector<Particle>& getParticles(){return _particles;}
      [[nodiscard]] const std::vector<Particle>& getParticles() const {return _particles;}
      void clear(){_particles.clear();}
      void add(const Particle& p){_particles.push_back(p);}
      void setDetail(int rings, int slices){_rings = rings; _slices = slices;}
   protected:
      void render3D(RenderContext3D&) const override;
   private:
      std::vector<Particle> _particles;
      int _rings, _slices;
   };
}
