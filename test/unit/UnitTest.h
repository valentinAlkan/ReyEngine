#pragma once
// A very small harness for the headless unit tests: CHECK(condition) prints what failed and where, and a test program
// returns UnitTest::result(), the number of failed checks (so 0 passes, for ctest).
#include <cmath>
#include <cstdio>

namespace UnitTest {
   inline int& failures(){static int count = 0; return count;}
   inline void check(bool ok, const char* what, const char* file, int line){
      if (!ok) {std::printf("FAIL %s:%d: %s\n", file, line, what); failures()++;}
   }
   inline bool near(double a, double b, double eps = 1e-4){return std::fabs(a - b) <= eps;}
   inline int result(){
      if (failures()) std::printf("%d failed\n", failures());
      else std::printf("all passed\n");
      return failures();
   }
}
#define CHECK(condition) UnitTest::check((condition), #condition, __FILE__, __LINE__)
