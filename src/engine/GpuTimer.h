#pragma once
#include <array>
#include <cstdint>

namespace ReyEngine::Internal {
   /// How long the GPU takes over a stretch of each frame's drawing, from GL timestamp queries. A frame's result comes
   /// back a few frames later (it's read only once it's ready, so nothing waits for the GPU); until then, and on a
   /// driver that can't time (no GL 3.3 timer queries), the time is negative.
   class GpuTimer {
   public:
      /// the stretch's start and end, in the order the GL commands go; end draws what's batched first
      void begin();
      void end();
      /// milliseconds the latest frame read back took on the GPU (negative: none yet, or it can't time)
      [[nodiscard]] double getMilliseconds() const {return _ms;}
      [[nodiscard]] bool isSupported() const;
      ~GpuTimer();
   private:
      void collect();
      static constexpr size_t FRAMES = 4;
      struct Pair {unsigned begin = 0, end = 0; bool pending = false;};
      std::array<Pair, FRAMES> _pairs{};
      size_t _next = 0;
      bool _made = false, _open = false;
      double _ms = -1;
   };
}
