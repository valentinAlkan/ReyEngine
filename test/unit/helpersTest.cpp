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

   // one rectangle inside another: all of it, not just no bigger
   const Rect<float> box(10, 10, 10, 10);
   CHECK(box.contains(box) && box.contains(Rect<float>(12, 12, 5, 5)) && box.contains(Rect<float>(15, 15, 5, 5)));
   CHECK(!box.contains(Rect<float>(18, 12, 5, 5)) && !box.contains(Rect<float>(12, 18, 5, 5)));
   CHECK(!box.contains(Rect<float>(8, 12, 5, 5)) && !box.contains(Rect<float>(12, 12, 11, 2)));

   // lines across a rectangle
   const auto hit = [&](float x1, float y1, float x2, float y2){return box.collides(Line<float>({x1, y1}, {x2, y2}));};
   CHECK(hit(12, 12, 14, 15) && hit(0, 15, 12, 15) && hit(0, 15, 30, 15) && hit(15, 30, 15, 0)); //inside, into, across
   CHECK(hit(0, 0, 30, 30) && hit(30, 0, 0, 30));          //through two of its corners
   CHECK(hit(0, 20, 20, 0) && hit(0, 10, 30, 10));         //touching a corner, along an edge
   CHECK(!hit(0, 18, 18, 0) && !hit(0, 15, 9, 15));        //past a corner, short of it
   CHECK(!hit(0, 5, 30, 5) && !hit(5, 0, 5, 30) && !hit(5, 5, 5, 5) && hit(15, 15, 15, 15));

   // turned about a point: that point stays put, whatever was done before
   const auto near = [](const Vec2<float>& a, float x, float y){return std::fabs(a.x - x) < 0.001f && std::fabs(a.y - y) < 0.001f;};
   const auto through = [](const Transform2D& m, float x, float y){return Vec2<float>(Pos<float>(x, y).transform(m.matrix));};
   const Radians quarter(1.57079633f);
   Transform2D turned;
   turned.rotate(quarter, {10, 0});
   CHECK(near(through(turned, 10, 0), 10, 0) && near(through(turned, 11, 0), 10, 1));
   Transform2D moved;
   moved.translate({100, 50});
   moved.rotate(quarter, {10, 0});
   CHECK(near(through(moved, 10, 0), 110, 50) && near(through(moved, 11, 0), 110, 51));

   const auto edges = box.transformLines(turned.matrix);
   const auto turnedCorners = box.transform(turned.matrix);
   for (size_t i = 0; i < 4; i++) {
      CHECK(near(edges[i].a, turnedCorners[i].x, turnedCorners[i].y) && near(edges[i].b, edges[(i + 1) % 4].a.x, edges[(i + 1) % 4].a.y));
   }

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
