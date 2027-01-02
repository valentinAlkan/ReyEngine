#include "Script.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>
#include <utility>
#include "DMath.h"
#include "lualib.h"

using namespace ReyEngine;

namespace {
   constexpr const char* TASK = "ReyEngine.Task";
   constexpr int COUNT_EVERY = 5000;

   // what Lua alone does well enough: waiting for something, built on waiting a step
   constexpr const char* PRELUDE = R"lua(
function wait_until(condition, seconds)
   if type(condition) ~= "function" then error("wait_until needs a function: wait_until(function() return ... end)") end
   local left = seconds
   while not condition() do
      if left and left <= 0 then return false end
      wait(0)
      if left then left = left - STEP end
   end
   return true
end
)lua";

   /// something with no name of its own, as said to the script: only what kind of thing it is (its address would differ
   /// from run to run). Pushes a string.
   void pushText(lua_State* lua, int index) {
      index = lua_absindex(lua, index);
      switch (lua_type(lua, index)) {
         case LUA_TTABLE: case LUA_TFUNCTION: case LUA_TUSERDATA: case LUA_TLIGHTUSERDATA: case LUA_TTHREAD:
            if (luaL_getmetafield(lua, index, "__tostring") != LUA_TNIL) {
               lua_pop(lua, 1);
               luaL_tolstring(lua, index, nullptr);
            } else lua_pushstring(lua, luaL_typename(lua, index));
            return;
         default: luaL_tolstring(lua, index, nullptr);
      }
   }
   int toText(lua_State* lua) {
      luaL_checkany(lua, 1);
      pushText(lua, 1);
      return 1;
   }

   /// string.format, with no way to an address in it
   int format(lua_State* lua) {
      const std::string_view pattern = luaL_checkstring(lua, 1);
      for (size_t i = 0; i + 1 < pattern.size(); i++) {
         if (pattern[i] != '%') continue;
         i = pattern.find_first_not_of("-+ #0123456789.", i + 1);
         if (i == std::string_view::npos) break;
         if (pattern[i] == 'p') return luaL_error(lua, "format: no %%p here");
      }
      const int count = lua_gettop(lua);
      for (int i = 2; i <= count; i++) {
         if (lua_type(lua, i) == LUA_TNUMBER || lua_type(lua, i) == LUA_TSTRING) continue;
         if (lua_type(lua, i) == LUA_TBOOLEAN || lua_type(lua, i) == LUA_TNIL) continue;
         pushText(lua, i);
         lua_replace(lua, i);
      }
      lua_pushvalue(lua, lua_upvalueindex(1));
      lua_insert(lua, 1);
      lua_call(lua, count, 1);
      return 1;
   }

   /// next, for tables whose order is the same every run
   int next(lua_State* lua) {
      luaL_checktype(lua, 1, LUA_TTABLE);
      lua_settop(lua, 2);
      if (!lua_next(lua, 1)) {
         lua_pushnil(lua);
         return 1;
      }
      const int key = lua_type(lua, -2);
      if (key != LUA_TSTRING && key != LUA_TNUMBER && key != LUA_TBOOLEAN) return luaL_error(lua, "this table has a %s for a key: it can't be gone through (the order would differ from run to run); use names or numbers", lua_typename(lua, key));
      return 2;
   }
   int pairs(lua_State* lua) {
      luaL_checktype(lua, 1, LUA_TTABLE);
      lua_pushcfunction(lua, next);
      lua_pushvalue(lua, 1);
      lua_pushnil(lua);
      return 3;
   }
   /// setmetatable, but nothing called as Lua clears up, nor kept only till then
   int setMetatable(lua_State* lua) {
      luaL_checktype(lua, 1, LUA_TTABLE);
      if (!lua_isnil(lua, 2)) {
         luaL_checktype(lua, 2, LUA_TTABLE);
         for (const char* banned : {"__gc", "__mode"}) {
            if (lua_getfield(lua, 2, banned) != LUA_TNIL) return luaL_error(lua, "no %s here", banned);
            lua_pop(lua, 1);
         }
      }
      lua_settop(lua, 2);
      lua_setmetatable(lua, 1);
      return 1;
   }

   // maths: DMath's (in single precision, as the simulation's is), and what's exact everywhere
   template <float (*F)(float)> int ofOne(lua_State* lua) {
      lua_pushnumber(lua, F((float)luaL_checknumber(lua, 1)));
      return 1;
   }
   int root(lua_State* lua) {
      lua_pushnumber(lua, std::sqrt(luaL_checknumber(lua, 1)));
      return 1;
   }
   int angle(lua_State* lua) {
      const auto y = (float)luaL_checknumber(lua, 1);
      const auto x = (float)luaL_optnumber(lua, 2, 1);
      lua_pushnumber(lua, DMath::atan2(y, x));
      return 1;
   }
   int whole(lua_State* lua, double rounded) {
      lua_Integer i;
      if (lua_numbertointeger(rounded, &i)) lua_pushinteger(lua, i);
      else lua_pushnumber(lua, rounded);
      return 1;
   }
   int roundDown(lua_State* lua) {
      if (lua_isinteger(lua, 1)) {lua_settop(lua, 1); return 1;}
      return whole(lua, std::floor(luaL_checknumber(lua, 1)));
   }
   int roundUp(lua_State* lua) {
      if (lua_isinteger(lua, 1)) {lua_settop(lua, 1); return 1;}
      return whole(lua, std::ceil(luaL_checknumber(lua, 1)));
   }
   int absolute(lua_State* lua) {
      if (lua_isinteger(lua, 1)) lua_pushinteger(lua, std::llabs(lua_tointeger(lua, 1)));
      else lua_pushnumber(lua, std::fabs(luaL_checknumber(lua, 1)));
      return 1;
   }
   template <bool MOST> int extreme(lua_State* lua) {
      const int count = lua_gettop(lua);
      int best = 1;
      luaL_checknumber(lua, 1);
      for (int i = 2; i <= count; i++) {
         luaL_checknumber(lua, i);
         if (MOST ? lua_compare(lua, best, i, LUA_OPLT) : lua_compare(lua, i, best, LUA_OPLT)) best = i;
      }
      lua_pushvalue(lua, best);
      return 1;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
void* Script::allocate(void* self, void* block, size_t was, size_t size) {
   auto& script = *static_cast<Script*>(self);
   if (!block) was = 0; //(then it's what the block's for)
   if (size == 0) {
      std::free(block);
      script._memory -= was;
      return nullptr;
   }
   if (size > was && script._memory + (size - was) > MOST_MEMORY) return nullptr;
   void* out = std::realloc(block, size);
   if (out) script._memory += size - was;
   return out;
}

/////////////////////////////////////////////////////////////////////////////////////////
Script::Script(int stepsPerSecond, std::function<double()> random)
: _stepsPerSecond(stepsPerSecond)
, _random(std::move(random))
{
   _lua = lua_newstate(allocate, this);
   if (!_lua) throw std::bad_alloc();
   *static_cast<Script**>(lua_getextraspace(_lua)) = this; //(each thread made from it starts with a copy)
   lua_sethook(_lua, countInstructions, LUA_MASKCOUNT, COUNT_EVERY); //(and has its hook)
   openLibraries();
}

/////////////////////////////////////////////////////////////////////////////////////////
Script::~Script() {lua_close(_lua);}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::define(const char* name, lua_CFunction function) {lua_register(_lua, name, function);}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::openLibraries() {
   luaL_requiref(_lua, LUA_GNAME, luaopen_base, 1);
   luaL_requiref(_lua, LUA_STRLIBNAME, luaopen_string, 1);
   luaL_requiref(_lua, LUA_TABLIBNAME, luaopen_table, 1);
   lua_settop(_lua, 0);
   // (other code loaded, mistakes caught and hidden, the collector's state: none of it here)
   for (const char* gone : {"dofile", "loadfile", "load", "collectgarbage", "pcall", "xpcall", "warn", "_VERSION"}) {
      lua_pushnil(_lua);
      lua_setglobal(_lua, gone);
   }
   define("tostring", toText);
   define("next", next);
   define("pairs", pairs);
   define("setmetatable", setMetatable);
   define("print", printLine);
   define("run", runTask);
   define("wait", waitFor);
   lua_pushnumber(_lua, 1. / _stepsPerSecond);
   lua_setglobal(_lua, "STEP");

   lua_getglobal(_lua, LUA_STRLIBNAME);
   lua_pushnil(_lua);
   lua_setfield(_lua, -2, "dump");
   lua_getfield(_lua, -1, "format");
   lua_pushcclosure(_lua, format, 1);
   lua_setfield(_lua, -2, "format");
   lua_pop(_lua, 1);

   const luaL_Reg maths[] = {
      {"sin", ofOne<DMath::sin>}, {"cos", ofOne<DMath::cos>}, {"atan", angle}, {"sqrt", root},
      {"floor", roundDown}, {"ceil", roundUp}, {"abs", absolute}, {"min", extreme<false>}, {"max", extreme<true>},
      {"random", random}, {nullptr, nullptr}};
   luaL_newlib(_lua, maths);
   lua_pushnumber(_lua, 3.141592653589793);
   lua_setfield(_lua, -2, "pi");
   lua_pushnumber(_lua, HUGE_VAL);
   lua_setfield(_lua, -2, "huge");
   lua_setglobal(_lua, "math");

   luaL_newmetatable(_lua, TASK);
   lua_newtable(_lua);
   lua_pushcfunction(_lua, stopTask);
   lua_setfield(_lua, -2, "stop");
   lua_pushcfunction(_lua, taskRunning);
   lua_setfield(_lua, -2, "running");
   lua_setfield(_lua, -2, "__index");
   lua_pushstring(_lua, "task");
   lua_setfield(_lua, -2, "__metatable");
   lua_pop(_lua, 1);
   load(PRELUDE, "prelude", true);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::countInstructions(lua_State* lua, lua_Debug*) {
   Script& script = of(lua);
   script._spent += COUNT_EVERY;
   if (script._spent >= INSTRUCTIONS) luaL_error(lua, "it went on too long without waiting (a loop with no wait in it?)");
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::runTask(lua_State* lua) {
   Script& script = of(lua);
   luaL_checktype(lua, 1, LUA_TFUNCTION);
   if (script.tasks() >= MOST_TASKS) return luaL_error(lua, "too many tasks at once (%d)", (int)MOST_TASKS);
   const int count = lua_gettop(lua);
   lua_State* thread = lua_newthread(lua);
   if (!lua_checkstack(thread, count + LUA_MINSTACK)) return luaL_error(lua, "too much to start a task with");
   const int ref = luaL_ref(lua, LUA_REGISTRYINDEX);
   lua_xmove(lua, thread, count);
   const uint64_t id = script._nextTask++;
   script._tasks.push_back({id, thread, ref, script._steps + 1, count - 1});
   *static_cast<uint64_t*>(lua_newuserdatauv(lua, sizeof(uint64_t), 0)) = id;
   luaL_setmetatable(lua, TASK);
   return 1;
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::stopTask(lua_State* lua) {
   const uint64_t id = *static_cast<uint64_t*>(luaL_checkudata(lua, 1, TASK));
   for (Task& t : of(lua)._tasks) if (t.id == id) t.stopped = true;
   return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::taskRunning(lua_State* lua) {
   const uint64_t id = *static_cast<uint64_t*>(luaL_checkudata(lua, 1, TASK));
   const auto& tasks = of(lua)._tasks;
   lua_pushboolean(lua, std::any_of(tasks.begin(), tasks.end(), [&](const Task& t){return t.id == id && !t.stopped;}));
   return 1;
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::waitFor(lua_State* lua) {
   Script& script = of(lua);
   const double seconds = luaL_checknumber(lua, 1);
   if (!(seconds >= 0 && seconds < 1e6)) return luaL_error(lua, "can't wait %f seconds", seconds);
   if (!lua_isyieldable(lua)) return luaL_error(lua, "it can't wait here");
   for (Task& t : script._tasks) {
      if (t.thread != lua) continue;
      t.wake = script._steps + std::max<uint64_t>(1, (uint64_t)std::floor(seconds * script._stepsPerSecond + 0.5));
      return lua_yield(lua, 0);
   }
   return luaL_error(lua, "only what's run as a task can wait: put it in run(function() ... end)");
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::printLine(lua_State* lua) {
   std::string line;
   const int count = lua_gettop(lua);
   for (int i = 1; i <= count; i++) {
      pushText(lua, i);
      if (i > 1) line += ' ';
      line += lua_tostring(lua, -1);
      lua_pop(lua, 1);
   }
   of(lua).print(std::move(line));
   return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////
/// as Lua's: random() in [0, 1), random(n) whole from 1 to n, random(a, b) whole from a to b
int Script::random(lua_State* lua) {
   Script& script = of(lua);
   if (lua_gettop(lua) == 0) {
      lua_pushnumber(lua, script._random());
      return 1;
   }
   const lua_Integer low = lua_gettop(lua) == 1 ? 1 : luaL_checkinteger(lua, 1);
   const lua_Integer high = luaL_checkinteger(lua, lua_gettop(lua) == 1 ? 1 : 2);
   if (low > high) return luaL_error(lua, "random: nothing from %I to %I", low, high);
   if (low < -(1 << 24) || high > (1 << 24)) return luaL_error(lua, "random: too far apart");
   lua_pushinteger(lua, std::min(high, low + (lua_Integer)std::floor(script._random() * (double)(high - low + 1))));
   return 1;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::print(std::string line) {
   _printed.push_back(std::move(line));
   _printedTotal++;
   if (_printed.size() > MOST_KEPT) _printed.erase(_printed.begin());
}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::failed(lua_State* thread) {
   ScriptError error;
   if (lua_type(thread, -1) == LUA_TSTRING || lua_type(thread, -1) == LUA_TNUMBER) error.message = lua_tostring(thread, -1);
   else error.message = std::string("an error that's a ") + luaL_typename(thread, -1);
   // where: the innermost line that's the script's own (its stack's still as it was)
   lua_Debug at;
   for (int level = 0; lua_getstack(thread, level, &at); level++) {
      if (!lua_getinfo(thread, "Sl", &at) || at.currentline <= 0) continue;
      const std::string prefix = std::string(at.short_src) + ":" + std::to_string(at.currentline) + ": ";
      if (error.message.starts_with(prefix)) error.message.erase(0, prefix.size());
      const std::string file = at.source[0] == '@' ? at.source + 1 : at.source;
      if (std::find(_preludes.begin(), _preludes.end(), file) != _preludes.end()) continue;
      error.file = file;
      error.line = at.currentline;
      break;
   }
   keep(std::move(error));
}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::keep(ScriptError error) {
   _errors.push_back(std::move(error));
   _errorsTotal++;
   if (_errors.size() > MOST_KEPT) _errors.erase(_errors.begin());
}

/////////////////////////////////////////////////////////////////////////////////////////
int Script::resume(lua_State* thread, int arguments) {
   _spent = 0;
   int results = 0;
   const int status = lua_resume(thread, nullptr, arguments, &results);
   if (status == LUA_YIELD) lua_pop(thread, results);
   else if (status != LUA_OK) failed(thread);
   return status;
}

/////////////////////////////////////////////////////////////////////////////////////////
ScriptError Script::unreadable(const char* said, const std::string& file) {
   ScriptError error{file, 0, said ? said : "can't be read"};
   // (the file's name may be cut short, and have colons of its own: the first number between two of them's the line)
   for (size_t colon = error.message.find(':'); colon != std::string::npos; colon = error.message.find(':', colon + 1)) {
      char* end = nullptr;
      const long line = std::strtol(error.message.c_str() + colon + 1, &end, 10);
      if (line <= 0 || !end || *end != ':') continue;
      error.line = (int)line;
      error.message = std::string(end[1] == ' ' ? end + 2 : end + 1);
      break;
   }
   return error;
}

/////////////////////////////////////////////////////////////////////////////////////////
std::optional<ScriptError> Script::check(std::string_view text, const std::string& file) {
   const std::unique_ptr<lua_State, decltype(&lua_close)> lua(luaL_newstate(), lua_close);
   if (!lua || luaL_loadbufferx(lua.get(), text.data(), text.size(), ("@" + file).c_str(), "t") == LUA_OK) return std::nullopt;
   return unreadable(lua_tostring(lua.get(), -1), file);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Script::load(std::string_view text, const std::string& file, bool prelude) {
   if (prelude) _preludes.push_back(file);
   lua_State* thread = lua_newthread(_lua);
   bool fine = false;
   if (luaL_loadbufferx(thread, text.data(), text.size(), ("@" + file).c_str(), "t") != LUA_OK) {
      keep(unreadable(lua_tostring(thread, -1), file));
   } else fine = resume(thread, 0) == LUA_OK;
   lua_pop(_lua, 1);
   return fine;
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t Script::tasks() const {return (size_t)std::count_if(_tasks.begin(), _tasks.end(), [](const Task& t){return !t.stopped;});}

/////////////////////////////////////////////////////////////////////////////////////////
void Script::step() {
   _steps++;
   const size_t count = _tasks.size(); //(those started from here on wait for the next step)
   for (size_t i = 0; i < count; i++) {
      if (_tasks[i].stopped || _tasks[i].wake > _steps) continue;
      lua_State* thread = _tasks[i].thread;
      const int arguments = std::exchange(_tasks[i].arguments, 0);
      if (resume(thread, arguments) != LUA_YIELD) _tasks[i].stopped = true; //(the tasks may have moved meanwhile)
   }
   std::erase_if(_tasks, [&](const Task& t){
      if (t.stopped) luaL_unref(_lua, LUA_REGISTRYINDEX, t.ref);
      return t.stopped;
   });
}
