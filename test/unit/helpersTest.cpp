// Small helpers: rectangles, vectors, circles, transforms, and splitting text.
#include "UnitTest.h"
#include "ReyEngine.h"
#include "StringTools.h"

using namespace ReyEngine;
using Words = std::vector<std::string>;
using Halves = std::pair<std::string, std::string>;

int main(){
   const auto is = [](const Rect<float>& r, float x, float y, float w, float h){return r.x == x && r.y == y && r.width == w && r.height == h;};
   // the same area, with a positive size
   CHECK(is(Rect<float>(10, 20, -4, -5).normalized(), 6, 15, 4, 5));
   CHECK(is(Rect<float>(10, 20, 4, -5).normalized(), 10, 15, 4, 5));
   CHECK(is(Rect<float>(10, 20, 4, 5).normalized(), 10, 20, 4, 5));
   CHECK(is(Rect<float>(110, 20, -20, 5).restrictTo(Rect<float>(0, 0, 100, 100)), 80, 20, 20, 5));

   const Vec2<float> lo(0, -10), hi(5, 10);
   CHECK(Vec2<float>(3, -3).clamp(lo, hi) == Vec2<float>(3, -3)); //(y under x's least, not its own)
   CHECK(Vec2<float>(-1, -11).clamp(lo, hi) == lo);
   CHECK(Vec2<float>(6, 11).clamp(lo, hi) == hi);

   CHECK(is(Circle({3, 4}, 10).circumscribe(), -7, -6, 20, 20));

   ReyEngine::Transform<2> t;
   ReyEngine::Transform<2>& same = (t = MatrixTranslate(1, 2, 0));
   CHECK(&same == &t && t.matrix.m12 == 1 && t.matrix.m13 == 2);

   CHECK((string_tools::split("hello wo there") == Words{"hello", "wo", "there"}));
   CHECK((string_tools::split("  a\t\n bc ") == Words{"a", "bc"}));
   CHECK((string_tools::split("one") == Words{"one"}));
   CHECK(string_tools::split("").empty() && string_tools::split("  ").empty());

   CHECK((string_tools::splitAt("hello", 2) == Halves{"he", "llo"}));
   CHECK((string_tools::splitAt("hello", 4) == Halves{"hell", "o"}));
   CHECK((string_tools::splitAt("hello", -2) == Halves{"hel", "lo"}));
   CHECK((string_tools::splitAt("hello", 0) == Halves{"", "hello"}));
   CHECK((string_tools::splitAt("hello", 9) == Halves{"hello", ""}));
   CHECK((string_tools::splitAt("hello", -9) == Halves{"", "hello"}));
   CHECK((string_tools::splitAt("", 1) == Halves{"", ""}));
   return UnitTest::result();
}
