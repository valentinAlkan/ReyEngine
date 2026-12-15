#include "FocusGroup.h"
#include <cstdio>

using namespace ReyEngine;

int main() {
   FocusGroup group;
   auto [a, nodeA] = make_node<Widget>("a");
   auto [b, nodeB] = make_node<Widget>("b");
   auto [c, nodeC] = make_node<Widget>("c");
   if (group.getNextInFocus() || group.getPreviousInFocus()) return 1;
   group.addToGroup(a);
   group.addToGroup(b);
   group.addToGroup(c);
   group.addToGroup(a);
   if (group.getNextInFocus() != a.get() || group.getPreviousInFocus() != c.get()) return 2;
   group.removeFromGroup(b);
   a->setEnabled(false);
   if (group.getNextInFocus() != c.get()) return 3;
   c->setVisible(false);
   if (group.getNextInFocus()) return 4;
   c->setVisible(true);
   c.reset();
   nodeC.reset();
   if (group.getPreviousInFocus()) return 5;
   a->setEnabled(true);
   if (group.getPreviousInFocus() != a.get()) return 6;
   std::puts("Focus order, removal, visibility and expired members passed");
}
