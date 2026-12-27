#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace ReyEngine {
   /// Calls each(i) for i from 0 to count, shared among the machine's cores, and returns when they're all done. In any
   /// order, and at once: each must write only what's its own, and what it reads mustn't change meanwhile. Then what
   /// comes out doesn't depend on how many cores there are. For work worth milliseconds: it starts threads each time.
   /// Something thrown by one is thrown on from here (the rest not started are left out).
   template <typename F>
   void parallelFor(size_t count, F&& each) {
      const size_t threads = std::min<size_t>(count, std::max(1u, std::thread::hardware_concurrency()));
      if (threads <= 1) {
         for (size_t i = 0; i < count; i++) each(i);
         return;
      }
      std::atomic<size_t> next = 0;
      std::exception_ptr thrown;
      std::mutex mutex;
      auto work = [&]{
         try {
            for (size_t i; (i = next.fetch_add(1)) < count;) each(i);
         } catch (...) {
            std::scoped_lock lock(mutex);
            if (!thrown) thrown = std::current_exception();
            next = count;
         }
      };
      {
         std::vector<std::jthread> others;
         others.reserve(threads - 1);
         for (size_t t = 1; t < threads; t++) others.emplace_back(work);
         work();
      }
      if (thrown) std::rethrow_exception(thrown);
   }
}
