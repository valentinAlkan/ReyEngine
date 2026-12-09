#pragma once
// The engine's 3D maths types (Vec3, UnitVector3, Pos3, Size3, Box, Ray3D), with nothing of raylib: so code that only
// does maths (physics, say: see ReyEngineComponentPhysics3D) can use them without pulling in a renderer.
//
// They convert to and from raylib's types (Vector3, BoundingBox, Ray) and transform by its Matrix, but those are only
// declared here: they're defined in ReyEngine.h, which includes raylib. Include that to use them.
#include <cmath>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <limits>
#include "StringTools.h"
#include "StrongUnits.h"

#ifndef R_FLOAT
#define R_FLOAT float //float or double?
#endif

// raylib's, declared only (see above)
struct Vector3;
struct Matrix;
struct BoundingBox;
struct Ray;

namespace ReyEngine {
   namespace Math {
      template <typename T> T min(T a, T b){return a <= b ? a : b;}
      template <typename T> T max(T a, T b){return a >= b ? a : b;}
      /// whether two floats are equal, give or take a relative epsilon (as raymath's FloatEquals)
      inline bool floatEquals(float a, float b){
         constexpr float FLOAT_EQUALS_EPSILON = 0.000001f; //not EPSILON: raymath defines that as a macro
         return std::fabs(a - b) <= FLOAT_EQUALS_EPSILON * std::fmax(1.0f, std::fmax(std::fabs(a), std::fabs(b)));
      }
   }

   template <typename T, uint32_t SIZE>
   struct Vec {
   protected:
      template<typename R>
      inline static std::optional<R> fromString(const std::string &s) {
         std::string sanitized;
         for (const auto &c: s) {
            if (::isdigit(c) || c == '-' || c == ',' || c == '.') {
               sanitized += c;
            }
         }

         auto split = string_tools::split(sanitized, ",");
         if (split.size() != SIZE) {
            return {};
         }

         try {
            return makeFromStrings<R>(split, std::make_index_sequence<SIZE>{});
         } catch (const std::exception&) {
            return {}; // Parse error
         }
      }

      template<typename ...Args>
      [[nodiscard]] static inline std::string _toString(Args &&... args) {
         std::string retval = "{";
         auto addToString = [&retval](const auto &arg) {
            retval += std::to_string(arg);
            retval += ", ";
         };

         (addToString(args), ...);

         //remove trailing space and comma if needed
         if (sizeof...(args) > 0) {
            retval.pop_back();
            retval.pop_back();
         }
         retval += "}";
         return retval;
      }

   private:
      template<typename R, size_t... Is>
      static R makeFromStrings(const std::vector<std::string>& strings, std::index_sequence<Is...>) {
         return R{parseValue(strings[Is])...};
      }

      static T parseValue(const std::string& str) {
         if constexpr (std::is_same_v<T, float>) {
            return std::stof(str);
         } else if constexpr (std::is_same_v<T, double>) {
            return std::stod(str);
         } else if constexpr (std::is_integral_v<T>) {
            return static_cast<T>(std::stoll(str));
         } else {
            static_assert(std::is_arithmetic_v<T>, "Unsupported type for parsing");
         }
      }
   };

   template <typename T>
   struct Vec3 : protected Vec<T, 3> {
      constexpr inline Vec3(): Vec<T, 3>(), x(0), y(0), z(0){}
      constexpr inline operator Vector3() const; //(ReyEngine.h)
      constexpr inline Vec3(const T& _x, const T& y, const T& _z) : Vec<T, 3>(), x(_x), y(y),z(_z) {}
      constexpr inline Vec3(const Vector3& v); //(ReyEngine.h)
      constexpr inline Vec3(const Vec3& v): Vec<T, 3>(), x((T)v.x), y((T)v.y), z((T)v.z){}
      template <typename R>
      constexpr inline Vec3(const Vec3<R>& v): Vec<T, 3>(), x((T)v.x), y((T)v.y), z((T)v.z){}
      constexpr inline Vec3& operator=(const Vec3& rhs){x = rhs.x; y=rhs.y; z=rhs.z; return *this;}
      constexpr inline explicit operator bool() const {return x || y || z;}
      constexpr inline Vec3 operator-() const {return {-x, -y, -z};}
      constexpr inline Vec3 operator-(const Vec3& rhs) const {Vec3 retval; retval.x=x-rhs.x; retval.y=y-rhs.y; retval.z=z-rhs.z; return retval;}
      constexpr inline Vec3 operator+(const Vec3& rhs) const {Vec3 retval; retval.x=x+rhs.x; retval.y=y+rhs.y; retval.z=z+rhs.z; return retval;}
      constexpr inline Vec3& operator-=(const Vec3& rhs){x-=rhs.x; y-=rhs.y; z-=rhs.z; return *this;}
      constexpr inline Vec3& operator+=(const Vec3& rhs){x+=rhs.x; y+=rhs.y; z+=rhs.z; return *this;}
      constexpr inline Vec3 operator*(float rhs) const {Vec3 retval(*this); retval.x *= rhs; retval.y *= rhs; retval.z *= rhs; return retval;}
      constexpr inline Vec3& operator*=(float rhs){x *= rhs; y *= rhs; z *= rhs; return *this;}
      constexpr inline Vec3 operator/(float rhs) const {Vec3 retval(*this); retval.x /= rhs; retval.y /= rhs; retval.z /= rhs; return retval;}
      constexpr inline Vec3& operator/=(float rhs){x /= rhs; y /= rhs; z /= rhs; return *this;}
      constexpr inline bool operator==(const Vec3& rhs) const {return x==rhs.x && y==rhs.y && z==rhs.z;}
      constexpr inline bool operator!=(const Vec3& rhs) const {return !(*this == rhs);}
      inline std::optional<Vec3<T>> normalize() const {return normalize(*this);}
      constexpr inline static std::optional<Vec3<T>> normalize(const Vec3& other) {
         auto len = other.magnitude();
         if (len == T(0)) return {};
         return Vec3(other.x / len, other.y / len, other.z / len);
      }
      inline T magnitude() const {return std::sqrt(x * x + y * y + z * z);}
      [[nodiscard]] inline float distanceTo(const Vec3& other) const {return (*this - other).magnitude();}
      inline T dot(const Vec3& rhs) const {return x * rhs.x + y * rhs.y + z * rhs.z;}
      inline static T dot(const Vec3& a, const Vec3& b){return a.dot(b);}
      inline Vec3<T> cross(const Vec3& rhs) const {return {y * rhs.z - z * rhs.y,z * rhs.x - x * rhs.z,x * rhs.y - y * rhs.x};}
      inline static Vec3<T> cross(const Vec3& a, const Vec3& b){return a.cross(b);}
      [[nodiscard]] constexpr inline Vec3 min(const Vec3& other) const {return {Math::min(x, other.x), Math::min(y, other.y), Math::min(z, other.z)};}
      [[nodiscard]] constexpr inline Vec3 max(const Vec3& other) const {return {Math::max(x, other.x), Math::max(y, other.y), Math::max(z, other.z)};}
      [[nodiscard]] constexpr inline Vec3 lerp(const Vec3& otherPoint, Fraction f) const {return *this + (otherPoint - *this) * f.get();}
      [[nodiscard]] inline Vec3 transform(const Matrix& m) const; //(ReyEngine.h)
      inline std::string toString() const {return Vec<T, 3>::_toString(x, y, z);}
      inline static std::optional<Vec3<T>> fromString(const std::string& s){return Vec<T,3>::template fromString<Vec3<T>>(s);};
      friend std::ostream& operator<<(std::ostream& os, const Vec3& v) {os << v.toString(); return os;}
      T x;
      T y;
      T z;
   };

   struct UnitVector3 {
      constexpr UnitVector3()=default;
      constexpr UnitVector3(const Vec3<R_FLOAT>& v): UnitVector3(v.x, v.y, v.z){}
      constexpr UnitVector3(R_FLOAT x, R_FLOAT y, R_FLOAT z){
         //a zero length vector has no direction, so it stays zero (and reports !valid())
         if (auto normalized = Vec3<R_FLOAT>::normalize(Vec3<R_FLOAT>(x, y, z))) {
            _x = normalized->x;
            _y = normalized->y;
            _z = normalized->z;
         }
      }
      constexpr Vec3<R_FLOAT> operator*(R_FLOAT distance) const {return {_x*distance, _y*distance, _z*distance};}
      constexpr UnitVector3& operator=(const Vec3<R_FLOAT>& v){*this = UnitVector3(v); return *this;}
      constexpr operator Vec3<R_FLOAT>() const {return {_x, _y, _z};}
      constexpr Vec3<R_FLOAT> toVec3() const {return (Vec3<R_FLOAT>)(*this);}
      bool valid() const {return Math::floatEquals(toVec3().magnitude(), 1.0);}
      constexpr R_FLOAT x() const {return _x;}
      constexpr R_FLOAT y() const {return _y;}
      constexpr R_FLOAT z() const {return _z;}

      // Project to primary axes (similar to ortho4 in 2D)
      Vec3<int> ortho6() const {
         float absX = std::abs(_x);
         float absY = std::abs(_y);
         float absZ = std::abs(_z);

         if (absX >= absY && absX >= absZ) {
            return {_x > 0 ? 1 : -1, 0, 0};
         } else if (absY >= absX && absY >= absZ) {
            return {0, _y > 0 ? 1 : -1, 0};
         } else {
            return {0, 0, _z > 0 ? 1 : -1};
         }
      }

      // Project to primary axes or diagonals (similar to ortho8 in 2D, but in 3D it's ortho26)
      // This is a simplified version that only handles primary axes and main diagonals (8 directions)
      Vec3<int> ortho26() const {
         constexpr float DIAGONAL_THRESHOLD = 0.7071f; // 45 degrees
         float absX = std::abs(_x);
         float absY = std::abs(_y);
         float absZ = std::abs(_z);

         bool strongX = absX > DIAGONAL_THRESHOLD;
         bool strongY = absY > DIAGONAL_THRESHOLD;
         bool strongZ = absZ > DIAGONAL_THRESHOLD;

         return {
               strongX ? (_x > 0 ? 1 : -1) : 0,
               strongY ? (_y > 0 ? 1 : -1) : 0,
               strongZ ? (_z > 0 ? 1 : -1) : 0
         };
      }

      // Rotate around an arbitrary axis
      // This is a placeholder - implementation would depend on your rotation system
      void rotate(const Vec3<R_FLOAT>& axis, const Radians& angle) {
         // Would need a proper 3D rotation implementation
         // This depends on how your Vec3 implements rotation
      }

      // Cross product with another unit vector (returns a unit vector)
      UnitVector3 cross(const UnitVector3& other) const {
         auto result = toVec3().cross(other.toVec3());
         return UnitVector3(result);
      }

      // Dot product with another unit vector
      R_FLOAT dot(const UnitVector3& other) const {
         return _x * other._x + _y * other._y + _z * other._z;
      }
      friend std::ostream& operator<<(std::ostream& os, const UnitVector3& v) {
         os << v.toVec3().toString();
         return os;
      }
   private:
      R_FLOAT _x=0;
      R_FLOAT _y=0;
      R_FLOAT _z=0;
   };

   // 3D counterparts of the 2D geometry types: Pos3 <-> Pos, Size3 <-> Size, Box <-> Rect, Ray3D <-> Line
   template <typename T> struct Box;

   template <typename T=R_FLOAT>
   struct Pos3 : public Vec3<T> {
      constexpr inline Pos3(): Vec3<T>(){}
      constexpr inline Pos3(const T& x, const T& y, const T& z) : Vec3<T>(x, y, z){}
      constexpr inline Pos3(const Vector3& v); //(ReyEngine.h)
      template <typename R>
      constexpr explicit inline Pos3(const Vec3<R>& v) : Vec3<T>(v){}
      constexpr inline Pos3 operator+(const Pos3& rhs) const {return Pos3(Vec3<T>::operator+(rhs));}
      //a position moved by an offset (without these, that went round through raylib's Vector3)
      constexpr inline Pos3 operator+(const Vec3<T>& offset) const {return Pos3(Vec3<T>::operator+(offset));}
      constexpr inline Pos3 operator-(const Vec3<T>& offset) const {return Pos3(Vec3<T>::operator-(offset));}
      constexpr inline Pos3 operator-(const Pos3& rhs) const {return Pos3(Vec3<T>::operator-(rhs));}
      constexpr inline Pos3 operator-() const {return Pos3(Vec3<T>::operator-());}
      constexpr inline Pos3 operator*(float amt) const {return Pos3(Vec3<T>::operator*(amt));}
      constexpr inline Pos3 operator/(float amt) const {return Pos3(Vec3<T>::operator/(amt));}
      [[nodiscard]] inline Pos3 transform(const Matrix& m) const {return Pos3(Vec3<T>::transform(m));}
      [[nodiscard]] inline Box<T> toBox(const Vec3<T>& size) const;
      inline static std::optional<Pos3<T>> fromString(const std::string& s){
         if (auto optVec3 = Vec3<T>::fromString(s)) return Pos3<T>(optVec3.value());
         return {};
      }
      inline operator std::string() const {return Vec3<T>::toString();}
   };

   template <typename T=R_FLOAT>
   struct Size3 : public Vec3<T> {
      constexpr inline Size3(): Vec3<T>(){}
      constexpr inline Size3(const T& x, const T& y, const T& z) : Vec3<T>(x, y, z){}
      constexpr inline explicit Size3(const T& edge): Size3(edge, edge, edge){}
      constexpr inline Size3(const Vector3& v); //(ReyEngine.h)
      template <typename R>
      constexpr inline Size3(const Vec3<R>& v) : Vec3<T>(v){}
      constexpr inline Size3 operator+(const Size3& rhs) const {return Size3(Vec3<T>::operator+(rhs));}
      constexpr inline Size3 operator-(const Size3& rhs) const {return Size3(Vec3<T>::operator-(rhs));}
      constexpr inline Size3 operator*(float amt) const {return Size3(Vec3<T>::operator*(amt));}
      constexpr inline Size3 operator/(float amt) const {return Size3(Vec3<T>::operator/(amt));}
      [[nodiscard]] constexpr inline Pos3<T> center() const {return {this->x/2, this->y/2, this->z/2};}
      [[nodiscard]] constexpr inline Box<T> toBox() const;
      inline explicit operator std::string() const {return Vec3<T>::toString();}
   };

   // Axis aligned box. Like Rect, it is anchored at its minimum corner (x, y, z) and extends by (width, height, depth).
   template <typename T=R_FLOAT>
   struct Box {
      constexpr inline Box(): x(0), y(0), z(0), width(0), height(0), depth(0){}
      constexpr inline Box(T x, T y, T z, T width, T height, T depth): x(x), y(y), z(z), width(width), height(height), depth(depth){}
      constexpr inline Box(const Pos3<T>& pos, const Size3<T>& size): Box(pos.x, pos.y, pos.z, size.x, size.y, size.z){}
      constexpr inline explicit Box(const BoundingBox& b); //(ReyEngine.h)
      template <typename R>
      constexpr inline Box(const Box<R>& b): Box((T)b.x, (T)b.y, (T)b.z, (T)b.width, (T)b.height, (T)b.depth){}
      //construct from a center point rather than the minimum corner
      constexpr inline static Box fromCenter(const Pos3<T>& center, const Size3<T>& size){return {Pos3<T>(center - size.center()), size};}
      constexpr inline operator BoundingBox() const; //(ReyEngine.h)
      constexpr inline bool operator==(const Box& rhs) const {return pos() == rhs.pos() && size() == rhs.size();}
      constexpr inline bool operator!=(const Box& rhs) const {return !(*this == rhs);}
      constexpr inline Box operator+(const Pos3<T>& rhs) const {return {pos() + rhs, size()};}
      constexpr inline Box operator-(const Pos3<T>& rhs) const {return {pos() - rhs, size()};}
      [[nodiscard]] constexpr inline Pos3<T> pos() const {return {x, y, z};}
      [[nodiscard]] constexpr inline Size3<T> size() const {return {width, height, depth};}
      [[nodiscard]] constexpr inline Pos3<T> min() const {return pos();}
      [[nodiscard]] constexpr inline Pos3<T> max() const {return {x + width, y + height, z + depth};}
      [[nodiscard]] constexpr inline Pos3<T> center() const {return pos() + size().center();}
      [[nodiscard]] constexpr inline bool contains(const Vec3<T>& p) const {
         return p.x >= x && p.x <= x + width && p.y >= y && p.y <= y + height && p.z >= z && p.z <= z + depth;
      }
      [[nodiscard]] constexpr inline bool intersects(const Box& other) const {
         return x <= other.x + other.width && other.x <= x + width
             && y <= other.y + other.height && other.y <= y + height
             && z <= other.z + other.depth && other.z <= z + depth;
      }
      //smallest box that contains both boxes
      [[nodiscard]] constexpr inline Box merge(const Box& other) const {
         auto lo = Pos3<T>(min().min(other.min()));
         auto hi = Pos3<T>(max().max(other.max()));
         return {lo, Size3<T>(hi - lo)};
      }
      //the axis aligned box enclosing this box after it has been transformed
      [[nodiscard]] inline Box transform(const Matrix& m) const {
         auto lo = min(), hi = max();
         Vec3<T> newLo, newHi;
         for (int i = 0; i < 8; i++) {
            Vec3<T> corner(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z);
            corner = corner.transform(m);
            newLo = i ? newLo.min(corner) : corner;
            newHi = i ? newHi.max(corner) : corner;
         }
         return {Pos3<T>(newLo), Size3<T>(newHi - newLo)};
      }
      inline std::string toString() const {return "{" + pos().toString() + ", " + size().toString() + "}";}
      friend std::ostream& operator<<(std::ostream& os, const Box& b) {os << b.toString(); return os;}
      T x;
      T y;
      T z;
      T width;
      T height;
      T depth;
   };

   /// A half-line starting at origin and heading along direction. The 3D counterpart of Line, used for picking.
   struct Ray3D {
      constexpr inline Ray3D() = default;
      constexpr inline Ray3D(const Pos3<R_FLOAT>& origin, const Vec3<R_FLOAT>& direction): origin(origin), direction(direction){}
      inline Ray3D(const Ray& r); //(ReyEngine.h)
      inline operator Ray() const; //(ReyEngine.h)
      [[nodiscard]] constexpr inline Pos3<R_FLOAT> at(R_FLOAT distance) const {return Pos3<R_FLOAT>(origin + direction * distance);}
      /// the same ray, expressed in another space
      [[nodiscard]] inline Ray3D transform(const Matrix& m) const {
         auto newOrigin = origin.transform(m);
         auto newDirection = Vec3<R_FLOAT>(Pos3<R_FLOAT>(origin + direction).transform(m) - newOrigin);
         return {newOrigin, newDirection.normalize().value_or(direction)};
      }
      /// distance along the ray to where it enters the box, if it hits it; from inside, to where it leaves. Distances
      /// are in lengths of direction (as raylib's GetRayCollisionBox)
      [[nodiscard]] inline std::optional<R_FLOAT> intersects(const Box<R_FLOAT>& box) const {
         const auto lo = box.min(), hi = box.max();
         R_FLOAT tEnter = -std::numeric_limits<R_FLOAT>::infinity(), tExit = std::numeric_limits<R_FLOAT>::infinity();
         const R_FLOAT o[3] = {origin.x, origin.y, origin.z}, d[3] = {direction.x, direction.y, direction.z};
         const R_FLOAT l[3] = {lo.x, lo.y, lo.z}, h[3] = {hi.x, hi.y, hi.z};
         for (int i = 0; i < 3; i++) {
            if (d[i] == 0) {
               if (o[i] < l[i] || o[i] > h[i]) return {}; //parallel to this slab, and outside it
               continue;
            }
            R_FLOAT t0 = (l[i] - o[i]) / d[i], t1 = (h[i] - o[i]) / d[i];
            if (t0 > t1) std::swap(t0, t1);
            tEnter = std::max(tEnter, t0);
            tExit = std::min(tExit, t1);
         }
         if (tEnter > tExit || tExit < 0) return {};
         return box.contains(origin) ? tExit : tEnter;
      }
      friend std::ostream& operator<<(std::ostream& os, const Ray3D& r) {os << "{" << r.origin << " -> " << r.direction << "}"; return os;}
      Pos3<R_FLOAT> origin;
      Vec3<R_FLOAT> direction;
   };

   template <typename T>
   inline Box<T> Pos3<T>::toBox(const Vec3<T>& size) const {return {*this, Size3<T>(size)};}
   template <typename T>
   constexpr inline Box<T> Size3<T>::toBox() const {return {Pos3<T>(), *this};}
}
