#pragma once

/* the CORE-MATH functions (core-math/: src/binary32 of https://gitlab.inria.fr/core-math/core-math, master as of
   2026-10-24, unchanged; MIT licence, see core-math/LICENSE) */
extern "C" {
   float cr_sinf(float x);
   float cr_cosf(float x);
   float cr_atanf(float x);
   float cr_atan2f(float y, float x);
   float cr_hypotf(float x, float y);
}

namespace ReyEngine {
   /// Maths for a simulation that gives the same bits on every platform, so what's played on one plays the same on
   /// another (replays, and one day multiplayer). The C libraries' sin, atan2 and the rest are each a little off, and
   /// not by the same amount everywhere: glibc and MinGW give different answers to the same atan2, and a simulation
   /// goes its own way from there. These are correctly rounded (CORE-MATH): the float nearest the true answer, which
   /// can only be one thing.
   ///
   /// Anything that changes a simulation (physics, a game's rules) uses these instead of std::sin and the rest, and is
   /// built with -ffp-contract=off; rey_dmath_guard (cmake/DMathGuard.cmake) fails the build if it doesn't. Drawing
   /// needn't. +, -, *, /, std::sqrt, std::floor and std::fmod are exact by IEEE already, so they're the same everywhere
   /// as they are. Only floats: a double would be quietly narrowed, so passing one doesn't compile.
   ///
   /// From fob's src/dmath, where it was first written.
   namespace DMath {
      inline float sin(float x) {return cr_sinf(x);}
      inline float cos(float x) {return cr_cosf(x);}
      inline float atan(float x) {return cr_atanf(x);}
      inline float atan2(float y, float x) {return cr_atan2f(y, x);}
      inline float hypot(float x, float y) {return cr_hypotf(x, y);}
      double sin(double) = delete;
      double cos(double) = delete;
      double atan(double) = delete;
      double atan2(double, double) = delete;
      double hypot(double, double) = delete;
   }
}
