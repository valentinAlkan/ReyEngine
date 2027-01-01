#pragma once
// Put before every one of Lua's own sources as ReyEngineComponentScript builds them (-include): what in Lua would differ
// from run to run, or from platform to platform, made the same always.
#include "DMath.h"
#include <cmath>
#include <limits>

namespace ReyEngine {
   // x^y for whole powers and .5, worked out the same everywhere (C's pow isn't); anything else is not a number
   inline double scriptPower(double x, double y) {
      if (y == 0.5) return std::sqrt(x);
      if (y != std::floor(y) || std::fabs(y) > 1024) return std::numeric_limits<double>::quiet_NaN();
      double out = 1;
      for (int n = (int)std::fabs(y); n > 0; n >>= 1, x *= x) if (n & 1) out *= x;
      return y < 0 ? 1 / out : out;
   }
}
#define luai_numpow(L, a, b) ((void)L, ReyEngine::scriptPower(a, b))
// strings' hashes (so the order of pairs()), and which pivot a lopsided sort tries next
#define luai_makeseed(L) 0x5EEDu
#define l_randomizePivot() 0x5EEDu
