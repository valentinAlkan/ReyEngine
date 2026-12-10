#include "Destructible3D.h"
#include <algorithm>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

/////////////////////////////////////////////////////////////////////////////////////////
ConvexPolyhedron Physics3D::jaggedLump(const V3& center, float radius, uint64_t seed, int cuts) {
   SplitMix64 rng(seed);
   // a box turned any way: x at random, y at right angles to it, z the third
   const V3 x = rng.direction();
   const V3 y = x.cross(rng.direction()).normalize().value_or(x.cross(V3(0, 1, 0)).normalize().value_or(V3(0, 0, 1)));
   const V3 z = x.cross(y);
   ConvexPolyhedron lump = ConvexPolyhedron::box(center, V3(radius, radius, radius), {x, y, z});
   for (int i = 0; i < cuts; i++) {
      const V3 n = rng.direction();
      const ConvexPolyhedron cut = lump.clipped(Plane::through(center + n * (radius * rng.range(0.55f, 0.95f)), n));
      if (!cut.empty()) lump = cut;
   }
   return lump;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> Physics3D::fracture(std::vector<ConvexPolyhedron> pieces, uint64_t seed, size_t count, float minVolume) {
   SplitMix64 rng(seed);
   std::erase_if(pieces, [](const ConvexPolyhedron& p){return p.empty();});
   std::vector<float> volumes;
   for (const auto& p : pieces) volumes.push_back(p.volume());
   while (pieces.size() < count) {
      const auto biggest = (size_t)(std::max_element(volumes.begin(), volumes.end()) - volumes.begin());
      if (pieces.empty() || volumes[biggest] <= minVolume) break;
      // through its middle, give or take, at random
      const ConvexPolyhedron& p = pieces[biggest];
      const V3 size = p.bounds().size();
      const V3 jitter(rng.range(-0.15f, 0.15f) * size.x, rng.range(-0.15f, 0.15f) * size.y, rng.range(-0.15f, 0.15f) * size.z);
      auto [a, b] = p.split(Plane::through(p.centroid() + jitter, rng.direction()));
      if (a.empty() || b.empty()) {
         volumes[biggest] = 0; //won't split (too thin that way): leave it be
         continue;
      }
      volumes[biggest] = a.volume();
      pieces[biggest] = std::move(a);
      volumes.push_back(b.volume());
      pieces.push_back(std::move(b));
   }
   return pieces;
}

/////////////////////////////////////////////////////////////////////////////////////////
DestructibleSolid3D::DestructibleSolid3D(ConvexPolyhedron solid, size_t maxCarves)
: _solid(std::move(solid))
, _maxCarves(maxCarves)
{
   for (const Polygon& f : _solid.faces()) _pieces.push_back({f, NONE});
   triangulatePieces();
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::carve(const ConvexPolyhedron& piece) {
   if (isFull() || piece.empty()) return false;
   // anything of the solid in it that isn't in a hole already?
   std::vector<ConvexPolyhedron> taken{_solid.intersection(piece)};
   for (const auto& c : _carves) {
      std::vector<ConvexPolyhedron> next;
      for (const auto& t : taken) for (auto& left : t.minus(c)) next.push_back(std::move(left));
      taken = std::move(next);
      if (taken.empty()) break;
   }
   std::erase_if(taken, [](const ConvexPolyhedron& p){return p.empty();});
   if (taken.empty()) return false;
   const size_t index = _carves.size();
   _carves.push_back(piece);

   // The surface so far, less what this carve takes away (it's the latest: a face it shares with an earlier carve is
   // the earlier one's)...
   std::vector<Piece> pieces;
   std::vector<Polygon> left;
   for (Piece& p : _pieces) {
      left.clear();
      subtractPolygon(p.polygon, piece, left, false);
      for (Polygon& l : left) pieces.push_back({std::move(l), p.owner});
   }
   // ...and its own faces inside the solid and outside every other carve, facing into the hole (turned round). One on
   // the solid's face is dropped: the solid's face there is either kept or carved away, and stands for both.
   for (const Polygon& f : piece.faces()) {
      Polygon inside(f.rbegin(), f.rend());
      for (const Plane& p : _solid.planes()) {
         inside = splitPolygon(inside, p).inside;
         if (inside.empty()) break;
      }
      if (inside.empty()) continue;
      std::vector<Polygon> outside{std::move(inside)};
      for (size_t c = 0; c < index && !outside.empty(); c++) {
         std::vector<Polygon> next;
         for (const Polygon& o : outside) subtractPolygon(o, _carves[c], next, true);
         outside = std::move(next);
      }
      for (Polygon& o : outside) pieces.push_back({std::move(o), index});
   }
   _pieces = std::move(pieces);
   triangulatePieces();
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void DestructibleSolid3D::triangulatePieces() {
   _surface.clear();
   std::vector<Triangle> triangles;
   for (const Piece& p : _pieces) {
      triangles.clear();
      triangulate(p.polygon, triangles);
      for (const Triangle& t : triangles) _surface.push_back({t, p.owner != NONE});
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<Triangle> DestructibleSolid3D::getTriangles() const {
   std::vector<Triangle> out;
   out.reserve(_surface.size());
   for (const auto& s : _surface) out.push_back(s.triangle);
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool DestructibleSolid3D::contains(const V3& p) const {
   if (!_solid.contains(p)) return false;
   return std::none_of(_carves.begin(), _carves.end(), [&p](const ConvexPolyhedron& c){return c.contains(p);});
}

/////////////////////////////////////////////////////////////////////////////////////////
std::vector<ConvexPolyhedron> DestructibleSolid3D::removedBy(size_t carve) const {
   if (carve >= _carves.size()) return {};
   std::vector<ConvexPolyhedron> taken{_solid.intersection(_carves[carve])};
   for (size_t c = 0; c < carve; c++) {
      std::vector<ConvexPolyhedron> next;
      for (const auto& t : taken) for (auto& left : t.minus(_carves[c])) next.push_back(std::move(left));
      taken = std::move(next);
   }
   std::erase_if(taken, [](const ConvexPolyhedron& p){return p.empty();});
   return taken;
}
