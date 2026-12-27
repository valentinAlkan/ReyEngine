#include "GpuTimer.h"
#include "rlgl.h"

extern "C" void (*glfwGetProcAddress(const char* procname))(void);

using namespace ReyEngine::Internal;

namespace {
   // (loaded as glClipControl is: GL 3.3's timer queries, ARB_timer_query)
   constexpr unsigned GL_TIMESTAMP_ = 0x8E28, GL_QUERY_RESULT_ = 0x8866, GL_QUERY_RESULT_AVAILABLE_ = 0x8867;
#ifdef _WIN32
#define REY_GL_CALL __stdcall
#else
#define REY_GL_CALL
#endif
   struct Gl {
      void (REY_GL_CALL *genQueries)(int, unsigned*) = nullptr;
      void (REY_GL_CALL *deleteQueries)(int, const unsigned*) = nullptr;
      void (REY_GL_CALL *queryCounter)(unsigned, unsigned) = nullptr;
      void (REY_GL_CALL *getQueryObjectiv)(unsigned, unsigned, int*) = nullptr;
      void (REY_GL_CALL *getQueryObjectui64v)(unsigned, unsigned, uint64_t*) = nullptr;
      bool ok = false;
   };
   const Gl& gl() {
      static const Gl loaded = []{
         Gl g;
         g.genQueries = reinterpret_cast<decltype(g.genQueries)>(glfwGetProcAddress("glGenQueries"));
         g.deleteQueries = reinterpret_cast<decltype(g.deleteQueries)>(glfwGetProcAddress("glDeleteQueries"));
         g.queryCounter = reinterpret_cast<decltype(g.queryCounter)>(glfwGetProcAddress("glQueryCounter"));
         g.getQueryObjectiv = reinterpret_cast<decltype(g.getQueryObjectiv)>(glfwGetProcAddress("glGetQueryObjectiv"));
         g.getQueryObjectui64v = reinterpret_cast<decltype(g.getQueryObjectui64v)>(glfwGetProcAddress("glGetQueryObjectui64v"));
         g.ok = g.genQueries && g.deleteQueries && g.queryCounter && g.getQueryObjectiv && g.getQueryObjectui64v;
         return g;
      }();
      return loaded;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
bool GpuTimer::isSupported() const {return gl().ok;}

/////////////////////////////////////////////////////////////////////////////////////////
void GpuTimer::begin() {
   if (!gl().ok) return;
   if (!_made) {
      for (Pair& p : _pairs) {
         gl().genQueries(1, &p.begin);
         gl().genQueries(1, &p.end);
      }
      _made = true;
   }
   collect();
   Pair& pair = _pairs[_next];
   if (pair.pending) return; //(still out: this frame isn't timed)
   rlDrawRenderBatchActive(); //(what's batched before is the frame before's)
   gl().queryCounter(pair.begin, GL_TIMESTAMP_);
   _open = true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void GpuTimer::end() {
   if (!_open) return;
   _open = false;
   rlDrawRenderBatchActive();
   Pair& pair = _pairs[_next];
   gl().queryCounter(pair.end, GL_TIMESTAMP_);
   pair.pending = true;
   _next = (_next + 1) % FRAMES;
}

/////////////////////////////////////////////////////////////////////////////////////////
void GpuTimer::collect() {
   // the oldest out first: a frame's result is the latest only if the ones after aren't back yet
   for (size_t i = 0; i < FRAMES; i++) {
      Pair& pair = _pairs[(_next + i) % FRAMES];
      if (!pair.pending) continue;
      int ready = 0;
      gl().getQueryObjectiv(pair.end, GL_QUERY_RESULT_AVAILABLE_, &ready);
      if (!ready) break;
      uint64_t from = 0, to = 0;
      gl().getQueryObjectui64v(pair.begin, GL_QUERY_RESULT_, &from);
      gl().getQueryObjectui64v(pair.end, GL_QUERY_RESULT_, &to);
      _ms = to >= from ? double(to - from) / 1e6 : -1;
      pair.pending = false;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
GpuTimer::~GpuTimer() {
   if (!_made || !gl().ok) return;
   for (Pair& p : _pairs) {
      gl().deleteQueries(1, &p.begin);
      gl().deleteQueries(1, &p.end);
   }
}
