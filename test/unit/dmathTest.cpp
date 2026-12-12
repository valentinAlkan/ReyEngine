// DMath gives the same bits everywhere: each function's answers over a million inputs, hashed, must match the hashes
// recorded when this was written (on Linux, glibc, x86-64). On another platform, a mismatch means it doesn't. The
// recorded answers are checked against the double precision C library rounded to float, which is all but always the
// correctly rounded answer too, so what's recorded is the right answer, not just this machine's.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include "DMath.h"
#include "UnitTest.h"

using namespace ReyEngine;

namespace {
   uint64_t state = 0x9E3779B97F4A7C15ull;
   uint64_t next() { //splitmix64
      uint64_t z = (state += 0x9E3779B97F4A7C15ull);
      z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
      z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
      return z ^ (z >> 31);
   }
   /// a float a simulation might see: mostly within a few thousand of zero, sometimes anything at all
   float input() {
      uint64_t r = next();
      if ((r & 7) == 0) {
         uint32_t bits = (uint32_t)(r >> 32);
         float f;
         std::memcpy(&f, &bits, 4);
         return f;
      }
      double unit = (double)(r >> 11) / (double)(1ull << 53);
      double scale = (r & 8) ? 4 : (r & 16) ? 100 : 5000;
      return (float)((unit * 2 - 1) * scale);
   }
   struct Hash {
      uint64_t value = 14695981039346656037ull; //FNV-1a
      void add(float f) {
         uint32_t bits;
         std::memcpy(&bits, &f, 4);
         if (f != f) bits = 0x7fc00000; //every NaN alike
         for (int i = 0; i < 4; i++) value = (value ^ ((bits >> (8 * i)) & 0xff)) * 1099511628211ull;
      }
   };
   bool same(float a, float b) {return a == b || (a != a && b != b);}
}

int main() {
   {  // a few exact answers
      CHECK(DMath::sin(0.f) == 0 && DMath::cos(0.f) == 1 && DMath::hypot(3.f, 4.f) == 5);
      CHECK(DMath::atan2(1.f, 1.f) == std::numbers::pi_v<float> / 4 && DMath::atan2(0.f, -1.f) == std::numbers::pi_v<float>);
      CHECK(DMath::atan(1.f) == std::numbers::pi_v<float> / 4);
   }
   {  // the same bits as when recorded, and the correctly rounded ones
      constexpr int COUNT = 1000000;
      constexpr const char* NAMES[5] = {"sin", "cos", "atan", "atan2", "hypot"};
      constexpr uint64_t RECORDED[5] = {0x88ca10722d5733aeull, 0x5b392bd1818eeeaeull, 0x40399c5932b9d323ull, 0x0ce9917368d50599ull, 0xda7f4ba5fbe6b9a7ull}; //also fob's own build's
      Hash hashes[5];
      long wrong[5] = {};
      for (int i = 0; i < COUNT; i++) {
         const float x = input(), y = input();
         const float ours[5] = {DMath::sin(x), DMath::cos(x), DMath::atan(x), DMath::atan2(y, x), DMath::hypot(x, y)};
         const double dx = x, dy = y;
         const float rounded[5] = {(float)std::sin(dx), (float)std::cos(dx), (float)std::atan(dx), (float)std::atan2(dy, dx), (float)std::hypot(dx, dy)};
#if defined(__MINGW32__)
         //MinGW's sin and cos (double and long double alike) are wrong from about 1e8 up: at -3e25 it says sin is 0.525,
         //where it's -0.803 (as ours, and glibc's, have it). Below that they agree with ours throughout; past it, only
         //the hash is checked here.
         const bool crtTrusted = std::fabs(dx) < 1e8;
#else
         const bool crtTrusted = true;
#endif
         for (int f = 0; f < 5; f++) {
            hashes[f].add(ours[f]);
            if ((f > 1 || crtTrusted) && !same(ours[f], rounded[f])) wrong[f]++;
         }
      }
      for (int f = 0; f < 5; f++) {
         if (hashes[f].value != RECORDED[f]) std::printf("%s: hash %016llx, recorded %016llx\n", NAMES[f], (unsigned long long)hashes[f].value, (unsigned long long)RECORDED[f]);
         if (wrong[f] > 2) std::printf("%s: %ld of %d differ from the double precision answer rounded\n", NAMES[f], wrong[f], COUNT);
         CHECK(hashes[f].value == RECORDED[f]);
         CHECK(wrong[f] <= 2); //double rounding: once in a great while the double's answer rounds the wrong way
      }
   }
   return UnitTest::result();
}
