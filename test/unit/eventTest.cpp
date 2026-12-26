// Events: who's called, as subscribers and publishers come and go, also while an event is being published.
#include "UnitTest.h"
#include "Event.h"
#include <memory>

using namespace ReyEngine;

namespace {
   struct Publisher : EventPublisher {};
   struct Subscriber : EventSubscriber {};
   EVENT(TestEvent, 987654321){}
      int value = 0;
   };
}

int main(){
   {  // a subscriber gone is never called again, however it subscribed
      Publisher p;
      int calls = 0;
      {
         Subscriber s;
         s.subscribe<TestEvent>(&p, [&](const TestEvent&){calls++;});
         s.subscribeMutable<TestEvent>(&p, [&](TestEvent& e){calls++; e.value = 5;});
         TestEvent e(&p);
         p.publish(e);
         CHECK(calls == 2 && e.value == 5);
      }
      p.publish(TestEvent(&p));
      CHECK(calls == 2);
   }
   {  // the publisher gone first: its subscribers let go of it
      Subscriber s;
      {
         Publisher p;
         s.subscribeMutable<TestEvent>(&p, [](TestEvent&){});
      }
   }
   {  // cancelling as it's called: none of its other handlers are called either
      Publisher p;
      Subscriber s;
      int calls = 0;
      s.subscribe<TestEvent>(&p, [&](const TestEvent&){calls++; s.cancelSubscription(&p);});
      s.subscribe<TestEvent>(&p, [&](const TestEvent&){calls++;});
      p.publish(TestEvent(&p));
      p.publish(TestEvent(&p));
      CHECK(calls == 1);
   }
   {  // whichever is called first destroys the other
      Publisher p;
      std::unique_ptr<Subscriber> a = std::make_unique<Subscriber>(), b = std::make_unique<Subscriber>();
      int calls = 0;
      a->subscribe<TestEvent>(&p, [&](const TestEvent&){calls++; b.reset();});
      b->subscribe<TestEvent>(&p, [&](const TestEvent&){calls++; a.reset();});
      p.publish(TestEvent(&p));
      CHECK(calls == 1);
   }
   {  // subscribing as it's called: from the next event on
      Publisher p;
      Subscriber s;
      int calls = 0, added = 0;
      s.subscribe<TestEvent>(&p, [&](const TestEvent&){
         if (calls++ == 0) for (int i = 0; i < 50; i++) s.subscribe<TestEvent>(&p, [&](const TestEvent&){added++;});
      });
      p.publish(TestEvent(&p));
      CHECK(calls == 1 && added == 0);
      p.publish(TestEvent(&p));
      CHECK(calls == 2 && added == 50);
   }
   {  // the publisher destroyed by a handler: no more are called
      auto p = std::make_unique<Publisher>();
      Subscriber s;
      int calls = 0;
      for (int i = 0; i < 2; i++) s.subscribe<TestEvent>(p.get(), [&](const TestEvent&){calls++; p.reset();});
      p->publish(TestEvent(p.get()));
      CHECK(calls == 1);
   }
   return UnitTest::result();
}
