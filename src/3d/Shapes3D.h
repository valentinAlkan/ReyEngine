#pragma once
// Simple shapes as plain points, for drawing them without a mesh (TriangleBatch3D, LineBatch3D, Particles3D): nothing of
// raylib, so they can be checked without a window.
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <span>
#include <vector>
#include "ReyMath3D.h"

namespace ReyEngine::Shapes3D {
   using V3 = Vec3<float>;

   /// turn each triangle (three points to one) to face away from a point inside the (convex) shape: counterclockwise
   /// seen from outside, so they're drawn with back faces culled. Drops the ones with no area (at a sphere's poles).
   inline void orientOutward(std::vector<V3>& triangles, const V3& inside) {
      std::vector<V3> kept;
      kept.reserve(triangles.size());
      for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
         const V3 a = triangles[i], b = triangles[i + 1], c = triangles[i + 2];
         const V3 normal = (b - a).cross(c - a);
         if (normal.magnitude() < 1e-9f) continue;
         const V3 middle = (a + b + c) * (1.f / 3);
         kept.push_back(a);
         if (normal.dot(middle - inside) >= 0) {kept.push_back(b); kept.push_back(c);}
         else {kept.push_back(c); kept.push_back(b);}
      }
      triangles = std::move(kept);
   }

   /// a sphere of radius 1 about the origin, three points to a triangle, facing out: rings + 2 bands from pole to pole,
   /// each of slices pieces around (as raylib's DrawSphereEx makes it)
   inline std::vector<V3> sphere(int rings, int slices) {
      rings = std::max(rings, 1);
      slices = std::max(slices, 3);
      const int bands = rings + 2;
      constexpr float HALF_TURN = std::numbers::pi_v<float>;
      auto at = [](float lat, float lon){return V3(std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon));};
      std::vector<V3> out;
      out.reserve((size_t)bands * (size_t)slices * 6);
      for (int i = 0; i < bands; i++) {
         const float lat0 = -HALF_TURN / 2 + HALF_TURN * (float)i / (float)bands, lat1 = -HALF_TURN / 2 + HALF_TURN * (float)(i + 1) / (float)bands;
         for (int j = 0; j < slices; j++) {
            const float lon0 = 2 * HALF_TURN * (float)j / (float)slices, lon1 = 2 * HALF_TURN * (float)(j + 1) / (float)slices;
            V3 p00 = at(lat0, lon0), p01 = at(lat0, lon1), p10 = at(lat1, lon0), p11 = at(lat1, lon1);
            if (i == 0) p00 = p01 = V3(0, -1, 0);         //(the poles exactly: the triangles at them left with none
            if (i == bands - 1) p10 = p11 = V3(0, 1, 0);  // there, rather than slivers)
            out.insert(out.end(), {p00, p01, p11, p00, p11, p10});
         }
      }
      orientOutward(out, {});
      return out;
   }

   /// a box 1 on a side about the origin, three points to a triangle, facing out
   inline std::vector<V3> box() {
      std::vector<V3> out;
      for (int axis = 0; axis < 3; axis++) {
         for (float side : {-0.5f, 0.5f}) {
            auto corner = [&](float u, float v){
               float p[3];
               p[axis] = side; p[(axis + 1) % 3] = u; p[(axis + 2) % 3] = v;
               return V3(p[0], p[1], p[2]);
            };
            const V3 a = corner(-0.5f, -0.5f), b = corner(0.5f, -0.5f), c = corner(0.5f, 0.5f), d = corner(-0.5f, 0.5f);
            out.insert(out.end(), {a, b, c, a, c, d});
         }
      }
      orientOutward(out, {});
      return out;
   }

   /// two directions square to an axis (and each other)
   inline void across(const V3& axis, V3& u, V3& v) {
      const V3 dir = axis.normalize().value_or(V3(0, 1, 0));
      const V3 other = std::fabs(dir.y) < 0.9f ? V3(0, 1, 0) : V3(1, 0, 0);
      u = dir.cross(other).normalize().value_or(V3(1, 0, 0));
      v = dir.cross(u);
   }

   /// a cylinder (or a cone's frustum) from a, radius ra, to b, radius rb, capped, three points to a triangle, facing out
   inline std::vector<V3> cylinder(const V3& a, const V3& b, float ra, float rb, int slices) {
      slices = std::max(slices, 3);
      V3 u, v;
      across(b - a, u, v);
      constexpr float HALF_TURN = std::numbers::pi_v<float>;
      auto round = [&](float angle){return u * std::cos(angle) + v * std::sin(angle);};
      std::vector<V3> out;
      for (int j = 0; j < slices; j++) {
         const V3 d0 = round(2 * HALF_TURN * (float)j / (float)slices), d1 = round(2 * HALF_TURN * (float)(j + 1) / (float)slices);
         const V3 a0 = a + d0 * ra, a1 = a + d1 * ra, b0 = b + d0 * rb, b1 = b + d1 * rb;
         out.insert(out.end(), {a0, a1, b1, a0, b1, b0, a, a1, a0, b, b0, b1});
      }
      orientOutward(out, (a + b) * 0.5f);
      return out;
   }

   /// a box's twelve edges, two points to a line: about center, along three axes (each a unit direction), half its size
   /// along each
   inline std::vector<V3> boxEdges(const V3& center, const std::array<V3, 3>& axes, const V3& half) {
      std::vector<V3> out;
      const V3 x = axes[0] * half.x, y = axes[1] * half.y, z = axes[2] * half.z;
      const V3 sides[3] = {x, y, z};
      for (int axis = 0; axis < 3; axis++) {
         const V3 along = sides[axis], s = sides[(axis + 1) % 3], t = sides[(axis + 2) % 3];
         for (float i : {-1.f, 1.f}) for (float j : {-1.f, 1.f}) {
            const V3 off = center + s * i + t * j;
            out.push_back(off - along);
            out.push_back(off + along);
         }
      }
      return out;
   }

   /// a capsule's outline, two points to a line: a ring about each end, lines down its sides, and arcs over its ends
   inline std::vector<V3> capsuleEdges(const V3& a, const V3& b, float radius, int slices, int rings) {
      slices = std::max(slices, 3);
      rings = std::max(rings, 1);
      V3 u, v;
      across(b - a, u, v);
      const V3 dir = (b - a).normalize().value_or(V3(0, 1, 0));
      constexpr float HALF_TURN = std::numbers::pi_v<float>;
      std::vector<V3> out;
      for (int j = 0; j < slices; j++) {
         const float angle0 = 2 * HALF_TURN * (float)j / (float)slices, angle1 = 2 * HALF_TURN * (float)(j + 1) / (float)slices;
         const V3 d0 = u * std::cos(angle0) + v * std::sin(angle0), d1 = u * std::cos(angle1) + v * std::sin(angle1);
         out.insert(out.end(), {a + d0 * radius, a + d1 * radius, b + d0 * radius, b + d1 * radius, a + d0 * radius, b + d0 * radius});
         // over each end, from the ring to the tip
         for (int k = 0; k < rings; k++) {
            const float t0 = HALF_TURN / 2 * (float)k / (float)rings, t1 = HALF_TURN / 2 * (float)(k + 1) / (float)rings;
            auto arc = [&](const V3& end, const V3& out_, float t){return end + (d0 * std::cos(t) + out_ * std::sin(t)) * radius;};
            out.insert(out.end(), {arc(b, dir, t0), arc(b, dir, t1), arc(a, -dir, t0), arc(a, -dir, t1)});
         }
      }
      return out;
   }

   /// the order to draw things in so the nearest go last (blended over what's behind them): furthest from eye first,
   /// as indices into points; those the same way off keep their order
   inline std::vector<size_t> backToFront(std::span<const V3> points, const V3& eye) {
      std::vector<float> far(points.size());
      for (size_t i = 0; i < points.size(); i++) {
         const V3 d = points[i] - eye;
         far[i] = d.dot(d);
      }
      std::vector<size_t> order(points.size());
      std::iota(order.begin(), order.end(), 0);
      std::stable_sort(order.begin(), order.end(), [&far](size_t l, size_t r){return far[l] > far[r];});
      return order;
   }
}
