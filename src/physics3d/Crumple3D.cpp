#include "Crumple3D.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace ReyEngine;
using namespace ReyEngine::Physics3D;

namespace {
   constexpr float FIT_SCALE = 0.02f; //metres off fitting at which a node counts half, fitting its rigid motion

   /// the rotation nearest a matrix (its polar decomposition's), by Higham's iteration; none if it's degenerate
   std::optional<Mat3> nearestRotation(const Mat3& m){
      Mat3 r = m;
      for (int i = 0; i < 30; i++) {
         const auto inv = r.inverse();
         if (!inv) return {};
         const Mat3 next = (r + inv->transposed()) * 0.5f;
         const Mat3 d = next - r;
         r = next;
         if (d.r0.dot(d.r0) + d.r1.dot(d.r1) + d.r2.dot(d.r2) < 1e-14f) break;
      }
      if (r.determinant() <= 0) return {};
      return r;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
CrumpleGrid CrumpleGrid::over(const std::vector<Aabb>& boxes, float spacing) {
   CrumpleGrid g;
   g.spacing = spacing;
   if (boxes.empty() || spacing <= 0) return g;
   V3 lo = boxes[0].lo, hi = boxes[0].hi;
   for (const Aabb& b : boxes) {
      lo = {std::min(lo.x, b.lo.x), std::min(lo.y, b.lo.y), std::min(lo.z, b.lo.z)};
      hi = {std::max(hi.x, b.hi.x), std::max(hi.y, b.hi.y), std::max(hi.z, b.hi.z)};
   }
   // grid points spread evenly over the boxes grown by half a spacing, as near the spacing apart as fits
   const V3 grow(spacing * 0.5f, spacing * 0.5f, spacing * 0.5f);
   lo = lo - grow;
   hi = hi + grow;
   const V3 size = hi - lo;
   g.nx = std::max(2, (int)std::lround(size.x / spacing) + 1);
   g.ny = std::max(2, (int)std::lround(size.y / spacing) + 1);
   g.nz = std::max(2, (int)std::lround(size.z / spacing) + 1);
   g.origin = lo;
   g.step = V3(size.x / (float)(g.nx - 1), size.y / (float)(g.ny - 1), size.z / (float)(g.nz - 1));
   const V3 step = g.step;
   auto place = [&](int x, int y, int z){return lo + V3(step.x * (float)x, step.y * (float)y, step.z * (float)z);};
   g.node.assign((size_t)g.nx * (size_t)g.ny * (size_t)g.nz, -1);
   // a grid point's a node if it's in a box (grown by a little under half a spacing, so a thin box still has a layer)
   const float slack = spacing * 0.45f;
   for (int z = 0; z < g.nz; z++) {
      for (int y = 0; y < g.ny; y++) {
         for (int x = 0; x < g.nx; x++) {
            const V3 p = place(x, y, z);
            const bool in = std::any_of(boxes.begin(), boxes.end(), [&](const Aabb& b){
               return p.x >= b.lo.x - slack && p.x <= b.hi.x + slack && p.y >= b.lo.y - slack && p.y <= b.hi.y + slack && p.z >= b.lo.z - slack && p.z <= b.hi.z + slack;
            });
            if (!in) continue;
            g.node[g.at(x, y, z)] = (int32_t)g.places.size();
            g.places.push_back(p);
         }
      }
   }
   // joined to each neighbour (of 26), each pair once
   for (int z = 0; z < g.nz; z++) {
      for (int y = 0; y < g.ny; y++) {
         for (int x = 0; x < g.nx; x++) {
            const int32_t a = g.node[g.at(x, y, z)];
            if (a < 0) continue;
            for (int dz = -1; dz <= 1; dz++) {
               for (int dy = -1; dy <= 1; dy++) {
                  for (int dx = -1; dx <= 1; dx++) {
                     const int ox = x + dx, oy = y + dy, oz = z + dz;
                     if (ox < 0 || oy < 0 || oz < 0 || ox >= g.nx || oy >= g.ny || oz >= g.nz) continue;
                     const int32_t b = g.node[g.at(ox, oy, oz)];
                     if (b > a) g.joins.emplace_back((uint32_t)a, (uint32_t)b);
                  }
               }
            }
         }
      }
   }
   // and to the one beyond each neighbour along each axis (so a part crushed flat still holds, rather than folding through
   // itself: its short beams can swing past each other, these can't without being squeezed)
   for (int z = 0; z < g.nz; z++) {
      for (int y = 0; y < g.ny; y++) {
         for (int x = 0; x < g.nx; x++) {
            const int32_t a = g.node[g.at(x, y, z)];
            if (a < 0) continue;
            if (x + 2 < g.nx && g.node[g.at(x + 2, y, z)] >= 0) g.joins.emplace_back((uint32_t)a, (uint32_t)g.node[g.at(x + 2, y, z)]);
            if (y + 2 < g.ny && g.node[g.at(x, y + 2, z)] >= 0) g.joins.emplace_back((uint32_t)a, (uint32_t)g.node[g.at(x, y + 2, z)]);
            if (z + 2 < g.nz && g.node[g.at(x, y, z + 2)] >= 0) g.joins.emplace_back((uint32_t)a, (uint32_t)g.node[g.at(x, y, z + 2)]);
         }
      }
   }
   // each grid point's nearest node
   g.near.assign(g.node.size(), 0);
   for (int z = 0; z < g.nz; z++) {
      for (int y = 0; y < g.ny; y++) {
         for (int x = 0; x < g.nx; x++) {
            const size_t i = g.at(x, y, z);
            if (g.node[i] >= 0) {g.near[i] = (uint32_t)g.node[i]; continue;}
            const V3 p = place(x, y, z);
            float best = FLT_MAX;
            for (size_t n = 0; n < g.places.size(); n++) {
               const V3 d = g.places[n] - p;
               const float far = d.dot(d);
               if (far < best) {best = far; g.near[i] = (uint32_t)n;}
            }
         }
      }
   }
   return g;
}

/////////////////////////////////////////////////////////////////////////////////////////
V3 CrumpleGrid::moved(const std::vector<V3>& bent, const V3& p) const {
   if (node.empty() || places.empty() || bent.size() != places.size()) return p;
   // the cell it's in (or the nearest), and where in it
   auto cellOf = [](float at, int count, int& cell, float& t){
      const float f = std::clamp(at, 0.f, (float)(count - 1));
      cell = std::min(count - 2, (int)f);
      t = f - (float)cell;
   };
   const V3 local = p - origin;
   int cx, cy, cz;
   float tx, ty, tz;
   cellOf(local.x / step.x, nx, cx, tx);
   cellOf(local.y / step.y, ny, cy, ty);
   cellOf(local.z / step.z, nz, cz, tz);
   V3 move;
   for (int k = 0; k < 8; k++) {
      const int dx = k & 1, dy = (k >> 1) & 1, dz = (k >> 2) & 1;
      const float w = (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty) * (dz ? tz : 1 - tz);
      if (w == 0) continue;
      const uint32_t n = near[at(cx + dx, cy + dy, cz + dz)];
      move = move + (bent[n] - places[n]) * w;
   }
   return p + move;
}

/////////////////////////////////////////////////////////////////////////////////////////
Crumple3D::Crumple3D(CrumpleDef def)
: _def(std::move(def))
{
   _def.masses.resize(_def.nodes.size(), 1);
   _shape = _def.nodes;
   for (float m : _def.masses) {
      _inverse.push_back(m > 0 ? 1 / m : 0);
      _totalMass += m;
   }
   for (const CrumpleBeam& b : _def.beams) {
      const V3 along = _def.nodes[b.b] - _def.nodes[b.a];
      const float length = along.magnitude();
      _made.push_back(length);
      _rest.push_back(length);
      _way.push_back(length > 0 ? along / length : V3());
   }
   _torn.assign(_def.beams.size(), false);
   _beamsAt.resize(_def.nodes.size());
   for (size_t j = 0; j < _def.beams.size(); j++) {
      _beamsAt[_def.beams[j].a].push_back((uint32_t)j);
      _beamsAt[_def.beams[j].b].push_back((uint32_t)j);
   }
   _loose.assign(_def.nodes.size(), false);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::findLoose() {
   _tornLooked = _tornCount;
   // the pieces its beams still hold together; all but the heaviest loose
   const size_t count = _def.nodes.size();
   std::vector<int> piece(count, -1);
   std::vector<float> weights;
   std::vector<uint32_t> todo;
   for (size_t start = 0; start < count; start++) {
      if (piece[start] >= 0 || _loose[start]) continue;
      const int id = (int)weights.size();
      weights.push_back(0);
      piece[start] = id;
      todo.assign(1, (uint32_t)start);
      while (!todo.empty()) {
         const uint32_t n = todo.back();
         todo.pop_back();
         weights[id] += _def.masses[n];
         for (const uint32_t j : _beamsAt[n]) {
            if (_torn[j]) continue;
            const uint32_t other = _def.beams[j].a == n ? _def.beams[j].b : _def.beams[j].a;
            if (piece[other] >= 0 || _loose[other]) continue;
            piece[other] = id;
            todo.push_back(other);
         }
      }
   }
   if (weights.size() < 2) return;
   const int kept = (int)(std::max_element(weights.begin(), weights.end()) - weights.begin());
   for (size_t i = 0; i < count; i++) {
      if (_loose[i] || piece[i] == kept) continue;
      _loose[i] = true;
      _looseCount++;
      // left where it was as the crash began (where it was torn off may already be far: what tears is what's flung)
      if (i < _v.size()) _v[i] = V3();
      if (i < _p.size() && i < _before.size()) _p[i] = _prev[i] = _before[i];
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::strike(const V3& into, float speed, std::vector<float> stops) {
   if (_crushing) finish();
   const auto way = into.normalize();
   if (!way || !(speed > 0) || _shape.empty()) return;
   _toward = *way * -1.f;
   _stops = std::move(stops);
   _stops.resize(_shape.size(), FLT_MAX);
   _before = _shape;
   _p = _shape;
   _prev = _shape;
   _v.assign(_shape.size(), _toward * speed);
   _energy = 0.5f * _totalMass * speed * speed;
   _elapsed = 0;
   _owed = 0;
   _crushing = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Crumple3D::step(float seconds) {
   if (!_crushing) return false;
   const float dt = _def.substep;
   _owed += seconds;
   const int substeps = (int)(_owed / dt + 1e-3f);
   _owed = std::max(0.f, _owed - (float)substeps * dt);
   for (int i = 0; i < substeps; i++) {
      substep(dt);
      _elapsed += dt;
      if (_tornCount != _tornLooked) findLoose();
      // done once the lattice as a whole no longer closes on what struck it (it's stopped, or coming back off it)
      float closing = 0;
      for (size_t n = 0; n < _v.size(); n++) if (!_loose[n]) closing += _def.masses[n] * _v[n].dot(_toward);
      if (closing <= 0 || _elapsed >= _def.longest) {
         settle();
         return false;
      }
   }
   fit();
   _revision++;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::finish() {
   while (_crushing) step(_def.longest);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::substep(float dt) {
   const size_t count = _p.size();
   for (size_t i = 0; i < count; i++) {
      _prev[i] = _p[i];
      if (!_loose[i]) _p[i] = _p[i] + _v[i] * dt;
   }
   // each beam: past its yield it gives way for good (its rest length moves till what it carries is its yield; crushed
   // solid, no further), stretched past tearing it tears; then it pulls or pushes its ends towards its rest length
   const float dt2 = dt * dt;
   for (size_t j = 0; j < _def.beams.size(); j++) {
      if (_torn[j]) continue;
      const CrumpleBeam& b = _def.beams[j];
      if (_loose[b.a] || _loose[b.b]) continue; //(what's torn off stays as it was torn off)
      const V3 d = _p[b.b] - _p[b.a];
      const float length = std::sqrt(d.dot(d));
      if (!(length > 1e-9f)) continue;
      float& rest = _rest[j];
      const float force = b.stiffness * (length - rest);
      if (std::fabs(force) > b.yield) {
         const float flow = (std::fabs(force) - b.yield) / b.stiffness;
         float now = force > 0 ? rest + flow : rest - flow;
         const float floor = _made[j] * _def.solid;
         if (now < floor) now = std::max(floor, std::min(rest, now));
         rest = now;
         if (rest > _made[j] * (1 + _def.tear)) {
            _torn[j] = true;
            _tornCount++;
            continue;
         }
      }
      const float wa = _inverse[b.a], wb = _inverse[b.b];
      const float compliance = 1 / (b.stiffness * dt2);
      const float lambda = -(length - rest) / (wa + wb + compliance);
      const V3 n = d / length;
      _p[b.a] = _p[b.a] - n * (wa * lambda);
      _p[b.b] = _p[b.b] + n * (wb * lambda);
      // and never shorter than crushed solid along the way it was made (so it can't turn inside out: one end passing
      // the other, which a length alone allows, would let what's behind it slip through it)
      const float span = (_p[b.b] - _p[b.a]).dot(_way[j]);
      const float least = _made[j] * _def.solid;
      if (span < least && wa + wb > 0) {
         const float push = (least - span) / (wa + wb);
         _p[b.a] = _p[b.a] - _way[j] * (wa * push);
         _p[b.b] = _p[b.b] + _way[j] * (wb * push);
      }
   }
   // what struck it: no node past its stop, and one against it held back from sliding along it
   for (size_t i = 0; i < count; i++) {
      const float stop = _stops[i];
      if (stop == FLT_MAX || _loose[i]) continue;
      const float along = _p[i].dot(_toward);
      if (along <= stop) continue;
      _p[i] = _p[i] + _toward * (stop - along);
      const V3 moved = _p[i] - _prev[i];
      const V3 sliding = moved - _toward * moved.dot(_toward);
      _p[i] = _p[i] - sliding * _def.friction;
   }
   for (size_t i = 0; i < count; i++) _v[i] = (_p[i] - _prev[i]) / dt;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::settle() {
   // what the crash took: the energy it came in with, less what it's left with (going back off what struck it)
   float left = 0;
   for (size_t i = 0; i < _v.size(); i++) left += 0.5f * _def.masses[i] * _v[i].dot(_v[i]);
   _absorbed += std::max(0.f, _energy - left);
   _crushing = false;
   fit();
   _v.clear();
   _p.clear();
   _prev.clear();
   _stops.clear();
   _revision++;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Crumple3D::fit() {
   // the rigid motion (a turn about its centre of mass, and a move) that best takes its shape as the crash began to
   // where its nodes are now, taken out: what's left is how it's bent
   if (_p.empty() || !(_totalMass > 0)) return;
   // Fitted again a few times, each node counting for less the further it's from fitting (as it's crushed), so the fit
   // follows what's whole, not where it's bent.
   const size_t count = _p.size();
   std::vector<float> weights(_def.masses.begin(), _def.masses.end());
   for (size_t i = 0; i < count; i++) if (_loose[i]) weights[i] = 0; //(where it was torn off: nothing to fit to)
   Mat3 back;
   V3 c, c0;
   for (int pass = 0; pass < 4; pass++) {
      float total = 0;
      c = V3();
      c0 = V3();
      for (size_t i = 0; i < count; i++) {
         c = c + _p[i] * weights[i];
         c0 = c0 + _before[i] * weights[i];
         total += weights[i];
      }
      if (!(total > 0)) return;
      c = c / total;
      c0 = c0 / total;
      Mat3 a = Mat3::zero();
      for (size_t i = 0; i < count; i++) a = a + Mat3::outer(_p[i] - c, _before[i] - c0) * weights[i];
      back = nearestRotation(a).value_or(Mat3{}).transposed();
      for (size_t i = 0; i < count; i++) {
         const V3 off = back * (_p[i] - c) + c0 - _before[i];
         const float far = off.dot(off) / (FIT_SCALE * FIT_SCALE);
         weights[i] = _def.masses[i] / (1 + far);
      }
   }
   for (size_t i = 0; i < count; i++) _shape[i] = back * (_p[i] - c) + c0;
}
/////////////////////////////////////////////////////////////////////////////////////////
float Crumple3D::deepest() const {
   float most = 0;
   for (size_t i = 0; i < _shape.size(); i++) if (!_loose[i]) most = std::max(most, (_shape[i] - _def.nodes[i]).magnitude());
   return most;
}
