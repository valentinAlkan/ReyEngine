#pragma once
#include <algorithm>
#include <cstdint>

namespace ReyEngine {
   /// Turns frames of any length into whole steps of a fixed length, for physics: each frame's time is added up, and
   /// as many steps are taken as fit, the rest carried over to the next frame. fraction() is how far the carried time
   /// is into the next step, for drawing moving things between where they were and where they are.
   ///
   /// Run on frame deltas alone (no clock), so a replay, which gives each frame the delta it had, takes the same steps.
   ///
   /// A frame that ran long (a hitch, a breakpoint) takes at most maxStepsPerFrame steps, and the time past that is
   /// dropped: the game slows down for that frame, rather than spending ever longer catching up.
   class FixedStep {
   public:
      static constexpr int DEFAULT_RATE = 120; //steps a second
      static constexpr int DEFAULT_MAX_STEPS = 8; //a frame's worth, at most: 1/15 s at the default rate
      explicit FixedStep(int rate = DEFAULT_RATE, int maxStepsPerFrame = DEFAULT_MAX_STEPS){setRate(rate); setMaxSteps(maxStepsPerFrame);}
      /// steps a second
      void setRate(int rate){_rate = std::max(1, rate); _step = 1.0 / _rate;}
      void setMaxSteps(int steps){_maxSteps = std::max(1, steps);}
      [[nodiscard]] int getRate() const {return _rate;}
      /// a step's length, in seconds
      [[nodiscard]] double getStep() const {return _step;}
      /// add a frame's time (seconds), and say how many steps to take for it
      int advance(double frameDelta){
         if (frameDelta > 0) _carried += frameDelta;
         int steps = 0;
         while (_carried >= _step && steps < _maxSteps) {
            _carried -= _step;
            steps++;
         }
         if (steps == _maxSteps && _carried >= _step) _carried = std::min(_carried, _step * 0.999); //drop what's left over: a hitch
         _taken += steps;
         return steps;
      }
      /// how far into the next step the carried time is, from 0 up to (not including) 1
      [[nodiscard]] double fraction() const {return std::clamp(_carried / _step, 0.0, 1.0);}
      /// every step taken so far
      [[nodiscard]] uint64_t getStepsTaken() const {return _taken;}
      void reset(){_carried = 0; _taken = 0;}
   private:
      int _rate = DEFAULT_RATE;
      int _maxSteps = DEFAULT_MAX_STEPS;
      double _step = 1.0 / DEFAULT_RATE;
      double _carried = 0;
      uint64_t _taken = 0;
   };
}
