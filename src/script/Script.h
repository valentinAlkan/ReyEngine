#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "lua.h"
#include "lauxlib.h"

// Scripts for a simulation: Lua, a step at a time, the same every run. A script is a set of tasks (coroutines), each going
// until it waits:
//
//    run(function()
//       wait(2)
//       print("two seconds on")
//       wait_until(function() return ready end)
//    end)
//
// Nothing of the machine is there to be seen: no files, no clock, no other code loaded, no addresses. Its random numbers are
// the host's, its maths DMath's, and the order of pairs() is fixed (a table keyed by tables or functions, whose order would
// go by where they are in memory, can't be gone through). A mistake in a task stops that task alone, and is kept with its
// file and line; one that never waits is cut off. Needs no raylib.
//
// What the game adds are plain Lua C functions (define). Lua is built as C++ here, so an error raised in one (luaL_error)
// unwinds as an exception, and destructors run; but let none of C++'s own exceptions out of one.
namespace ReyEngine {
   struct ScriptError {
      std::string file;
      int line = 0;        //0: not known
      std::string message;
      [[nodiscard]] std::string text() const {return file + (line > 0 ? ":" + std::to_string(line) : "") + ": " + message;}
   };

   class Script {
   public:
      static constexpr int INSTRUCTIONS = 500'000;        //the most a task may run in a step (a few milliseconds)
      static constexpr size_t MOST_MEMORY = 32u << 20;    //bytes, all of the script's
      static constexpr size_t MOST_TASKS = 256;
      static constexpr size_t MOST_KEPT = 64;             //lines printed, and errors (the last ones)

      /// stepsPerSecond: how many of its steps are a second; random: uniform in [0, 1), for its random numbers
      Script(int stepsPerSecond, std::function<double()> random);
      ~Script();
      Script(const Script&) = delete;
      Script& operator=(const Script&) = delete;

      /// for the host: functions of its own. host: what host<T>(L) gives in them.
      [[nodiscard]] lua_State* state() {return _lua;}
      void setHost(void* host) {_host = host;}
      void define(const char* name, lua_CFunction function);
      template <typename T> [[nodiscard]] static T& host(lua_State* lua) {return *static_cast<T*>(of(lua)._host);}
      [[nodiscard]] static Script& of(lua_State* lua) {return **static_cast<Script**>(lua_getextraspace(lua));}

      /// Its text run through, from top to bottom (it defines things and starts tasks: it can't wait). False if there's a
      /// mistake in it (see errors); what it started before that still goes. prelude: the host's own Lua, whose lines
      /// aren't blamed for mistakes (the script's that called it are).
      bool load(std::string_view text, const std::string& file, bool prelude = false);
      /// what's wrong with a text as Lua, if anything, without running it
      [[nodiscard]] static std::optional<ScriptError> check(std::string_view text, const std::string& file);
      /// every task that's done waiting, in the order they were started. Those started meanwhile begin the next step.
      void step();
      /// tasks still going
      [[nodiscard]] size_t tasks() const;
      [[nodiscard]] uint64_t steps() const {return _steps;}

      [[nodiscard]] const std::vector<std::string>& printed() const {return _printed;}
      [[nodiscard]] uint64_t printedTotal() const {return _printedTotal;}
      [[nodiscard]] const std::vector<ScriptError>& errors() const {return _errors;}
      [[nodiscard]] uint64_t errorsTotal() const {return _errorsTotal;}
      void print(std::string line);

   private:
      struct Task {
         uint64_t id;
         lua_State* thread;
         int ref;            //in Lua's registry, which keeps it
         uint64_t wake;      //the step it goes on at
         int arguments = 0;  //on its stack, to begin with
         bool stopped = false;
      };
      static void* allocate(void* self, void* block, size_t was, size_t size);
      static void countInstructions(lua_State* lua, lua_Debug*);
      static int runTask(lua_State* lua);
      static int stopTask(lua_State* lua);
      static int taskRunning(lua_State* lua);
      static int waitFor(lua_State* lua);
      static int printLine(lua_State* lua);
      static int random(lua_State* lua);
      void openLibraries();
      /// a thread run till it waits, ends or fails (said in errors)
      int resume(lua_State* thread, int arguments);
      void failed(lua_State* thread);
      /// a mistake as Lua's compiler says it: "file:line: what's wrong"
      static ScriptError unreadable(const char* said, const std::string& file);
      void keep(ScriptError error);

      lua_State* _lua = nullptr;
      void* _host = nullptr;
      int _stepsPerSecond;
      std::function<double()> _random;
      std::vector<Task> _tasks;
      std::vector<std::string> _preludes; //the host's own files
      uint64_t _steps = 0, _nextTask = 1;
      size_t _memory = 0;
      int _spent = 0;
      std::vector<std::string> _printed;
      std::vector<ScriptError> _errors;
      uint64_t _printedTotal = 0, _errorsTotal = 0;
   };
}
