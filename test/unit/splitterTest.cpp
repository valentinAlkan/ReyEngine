// The splitter's sharing out of its length: what's asked, each pane at least its least, the kept pane first.
#include "UnitTest.h"
#include "Splitter.h"

using namespace ReyEngine;

int main(){
   // 1000 across, a bar of 6: room for 994
   CHECK(Splitter::fitSplit(1000, 6, 250, 0, 0) == 250);            //as asked
   CHECK(Splitter::fitSplit(1000, 6, 2000, 0, 0) == 994);           //no more than there's room for
   CHECK(Splitter::fitSplit(1000, 6, -50, 0, 0) == 0);              //nor less than nothing
   CHECK(Splitter::fitSplit(1000, 6, 900, 0, 200) == 794);          //the other at least its least
   CHECK(Splitter::fitSplit(1000, 6, 50, 120, 0) == 120);           //the kept at least its own
   CHECK(Splitter::fitSplit(300, 6, 250, 200, 200) == 200);         //no room for both: the kept's least first
   CHECK(Splitter::fitSplit(100, 6, 250, 200, 0) == 94);            //and never past the room
   CHECK(Splitter::fitSplit(4, 6, 10, 0, 0) == 0);                  //(no room at all)
   return UnitTest::result();
}
