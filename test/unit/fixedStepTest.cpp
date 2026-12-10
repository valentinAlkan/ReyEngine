// The fixed physics step: FixedStep's arithmetic, and Processable::_physics_process being called (and stopping) as asked.
#include <random>
#include "FixedStep.h"
#include "TypeTree.h"
#include "UnitTest.h"

using namespace ReyEngine;
using UnitTest::near;

namespace {
   struct Counter : public Internal::Tree::Processable {
      int steps = 0;
      float lastStep = 0;
      void _physics_process(float step) override {steps++; lastStep = step;}
   };
   void physicsStep(float step){ProcessList<Internal::Tree::Processable::PhysicsProcessor>::processAll(step);}
}

int main(){
   {  // whole steps, the rest carried over
      FixedStep clock(120);
      CHECK(near(clock.getStep(), 1.0 / 120, 1e-12));
      CHECK(clock.advance(1.0 / 60) == 2);
      CHECK(near(clock.fraction(), 0, 1e-6));
      CHECK(clock.advance(1.0 / 240) == 0);
      CHECK(near(clock.fraction(), 0.5, 1e-6));
      CHECK(clock.advance(1.0 / 240) == 1);
      CHECK(clock.getStepsTaken() == 3);
   }
   {  // a second of frames of any length makes a second of steps
      for (int fps : {30, 60, 75, 144, 240, 1000}) {
         FixedStep clock(120);
         int steps = 0;
         for (int i = 0; i < fps; i++) steps += clock.advance(1.0 / fps);
         CHECK(steps == 120 || (steps == 119 && clock.fraction() > 0.99)); //(rounding may leave the last a hair short)
      }
      // and uneven frames too
      std::mt19937 rng(7);
      std::uniform_real_distribution<double> frame(0.001, 0.05);
      FixedStep clock(120);
      double total = 0;
      int steps = 0;
      while (total < 10) {const double dt = frame(rng); total += dt; steps += clock.advance(dt);}
      CHECK(near(steps * clock.getStep() + clock.fraction() * clock.getStep(), total, 1e-6));
   }
   {  // a hitch takes no more than the most steps, and the rest is dropped
      FixedStep clock(120, 8);
      CHECK(clock.advance(1.0) == 8);
      CHECK(clock.fraction() < 1);
      CHECK(clock.advance(0) == 0);
      CHECK(clock.advance(-1) == 0); //time never runs backwards
   }
   {  // the same frame times make the same steps: what a replay relies on
      std::mt19937 rng(99);
      std::uniform_real_distribution<double> frame(0.001, 0.05);
      std::vector<double> frames(1000);
      for (auto& f : frames) f = frame(rng);
      FixedStep a, b;
      bool same = true;
      for (double f : frames) same &= a.advance(f) == b.advance(f) && a.fraction() == b.fraction();
      CHECK(same);
   }
   {  // _physics_process is called once a step for each that asked, and not once it's stopped or gone
      Counter a, b;
      a.setPhysicsProcess(true);
      physicsStep(0.5f);
      CHECK(a.steps == 1 && a.lastStep == 0.5f && b.steps == 0);
      CHECK(a.isPhysicsProcessed() && !b.isPhysicsProcessed());
      b.setPhysicsProcess(true);
      physicsStep(0.25f);
      CHECK(a.steps == 2 && b.steps == 1);
      a.setPhysicsProcess(false);
      physicsStep(0.25f);
      CHECK(a.steps == 2 && b.steps == 2);
      {
         Counter gone;
         gone.setPhysicsProcess(true);
         physicsStep(0.25f);
         CHECK(gone.steps == 1);
      } //destroyed: must come off the list
      physicsStep(0.25f); //(would crash if it hadn't)
      CHECK(b.steps == 4);
      // and _process is quite separate
      CHECK(!a.isProcessed() && !b.isProcessed());
      b.setPhysicsProcess(false);
   }
   {  // the callback form
      Counter c;
      float got = 0;
      c.Processable::setPhysicsProcess(std::function<void(float)>([&got](float step){got += step;}));
      ProcessList<Internal::Tree::Processable::PhysicsProcessor>::processAll(0.1f);
      CHECK(c.steps == 1); //(Counter overrides _physics_process, so its override runs, not the callback)
      c.setPhysicsProcess(false);
      struct Plain : public Internal::Tree::Processable {};
      Plain p;
      p.setPhysicsProcess(std::function<void(float)>([&got](float step){got += step;}));
      physicsStep(0.1f);
      CHECK(near(got, 0.1f));
      p.setPhysicsProcess(false);
   }
   return UnitTest::result();
}
