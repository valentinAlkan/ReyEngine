// Scripts: tasks that wait and go on at the right step, in order; a mistake stops one task alone, and is said with its
// file and line; one that never waits is cut off; nothing of the machine to be seen; the same every run.
#include "Script.h"
#include "UnitTest.h"

#ifdef RAYLIB_H
#error "Script.h must not include raylib"
#endif

using namespace ReyEngine;

namespace {
   struct Run {
      uint64_t draws = 0;
      Script script{120, [this]{draws++; return (double)((draws * 7919) % 1000) / 1000;}};
      explicit Run(const char* text) {script.load(text, "test.lua");}
      void steps(int n) {for (int i = 0; i < n; i++) script.step();}
      [[nodiscard]] std::string said() const {
         std::string out;
         for (const auto& line : script.printed()) out += (out.empty() ? "" : "|") + line;
         return out;
      }
      [[nodiscard]] std::string wrong() const {return script.errors().empty() ? "" : script.errors().back().text();}
   };
   std::string wrongIn(const char* text, int steps = 3) {
      Run r(text);
      r.steps(steps);
      if (r.script.errors().size() > 1) return "more than one error";
      return r.wrong();
   }
   bool has(const std::string& text, const char* part) {
      const bool found = text.find(part) != std::string::npos;
      if (!found) std::printf("  \"%s\" isn't in \"%s\"\n", part, text.c_str());
      return found;
   }
}

int main() {
   {  // waiting: on at just the step asked for
      Run r("run(function() print('a') wait(0.5) print('b') wait(0) print('c') end)");
      CHECK(r.said().empty());
      r.steps(1);
      CHECK(r.said() == "a");
      r.steps(59);
      CHECK(r.said() == "a");
      r.steps(1);
      CHECK(r.said() == "a|b");
      r.steps(1);
      CHECK(r.said() == "a|b|c" && r.script.tasks() == 0 && r.script.errors().empty());
   }
   {  // for something to be so; or not for longer than this
      Run r("ready = false\n"
            "run(function() print(wait_until(function() return ready end)) end)\n"
            "run(function() print(wait_until(function() return false end, 0.1)) end)\n"
            "run(function() wait(1) ready = true end)");
      r.steps(20);
      CHECK(r.said() == "false");
      r.steps(110);
      CHECK(r.said() == "false|true" && r.script.tasks() == 0);
   }
   {  // several at once, in the order they were started; given things; stopped; one started by another begins a step on
      Run r("for i = 1, 3 do run(function(n) print(n) wait(0) print(n * 10) end, i) end\n"
            "local t = run(function() while true do wait(0) print('x') end end)\n"
            "run(function() run(function() print('child') end) wait(0) t:stop() print(t:running()) end)");
      r.steps(1);
      CHECK(r.said() == "1|2|3");
      r.steps(5);
      CHECK(r.said() == "1|2|3|10|20|30|x|false|child");
      CHECK(r.script.tasks() == 0);
   }
   {  // a mistake: that task's over, the others go on; where it was, by file and line
      Run r("run(function()\n   wait(0)\n   nothing.there = 1\nend)\nrun(function() wait(0.1) print('still going') end)");
      r.steps(30);
      CHECK(r.script.errors().size() == 1 && r.script.errors()[0].file == "test.lua" && r.script.errors()[0].line == 3);
      CHECK(has(r.wrong(), "nil value (global 'nothing')"));
      CHECK(r.said() == "still going");
   }
   {  // its own words, once; one from in the prelude, or from a function of the game's, by the script's line; a typing mistake
      CHECK(wrongIn("run(function()\n error('oh no') end)") == "test.lua:2: oh no");
      CHECK(has(wrongIn("run(function()\n\n wait_until(3) end)"), "test.lua:3: wait_until needs a function"));
      CHECK(has(wrongIn("run(function()\n\n wait('x') end)"), "test.lua:3: bad argument #1 to 'wait'"));
      CHECK(has(wrongIn("run(function()\n local x = = 2 end)"), "test.lua:2: unexpected symbol"));
      CHECK(has(wrongIn("print('a')\nwait(1)"), "test.lua:2: only what's run as a task can wait"));
      CHECK(wrongIn("run(function() error({}) end)") == "test.lua:1: an error that's a table");
   }
   {  // looked over without being run
      const auto bad = Script::check("local a = 1\nif a then", "x.lua");
      CHECK(bad && bad->line == 2 && bad->file == "x.lua" && has(bad->message, "'end' expected"));
      CHECK(!Script::check("while true do end", "x.lua"));
   }
   {  // never waiting, filling the memory, starting tasks without end: each cut off
      Run r("run(function() while true do end end)\nrun(function() print('on') end)");
      r.steps(1);
      CHECK(r.said() == "on" && has(r.wrong(), "test.lua:1: it went on too long"));
      CHECK(has(wrongIn("while true do end"), "too long"));
      CHECK(has(wrongIn("run(function() local s = 'x' while true do s = s .. s end end)"), "not enough memory"));
      CHECK(has(wrongIn("run(function() while true do run(function() wait(9) end) end end)"), "too many tasks"));
      CHECK(has(wrongIn("run(function() local function f() return 1 + f() end f() end)"), "test.lua:1: ")); //(calling itself without end)
   }
   {  // nothing of the machine: no files, clock, other code, addresses, nor what depends on them
      Run r("for _, n in ipairs({'io', 'os', 'debug', 'package', 'require', 'load', 'dofile', 'loadfile', 'collectgarbage', 'pcall', 'coroutine'}) do if _G[n] ~= nil then print(n) end end\n"
            "print(tostring({}), tostring(print), string.format('%s %5.2f', {}, 1.5), ('%d'):format(3))");
      CHECK(r.said() == "table function table  1.50 3");
      CHECK(has(wrongIn("string.format('%p', {})"), "no %p here"));
      CHECK(has(wrongIn("for k in pairs({[{}] = 1}) do end"), "a table for a key"));
      CHECK(has(wrongIn("setmetatable({}, {__gc = function() end})"), "no __gc here"));
      CHECK(r.script.errors().empty());
   }
   {  // maths
      Run r("print(math.floor(2.7), math.ceil(2.1), math.abs(-3), math.max(1, 5, 2), math.min(4, 2.5), math.sqrt(16), 2^10, 2^-1, 9^0.5)\n"
            "print(math.sin(0), math.cos(0), math.floor(math.atan(1, 1) * 1000), 2^0.3 ~= 2^0.3)");
      CHECK(r.said() == "2 3 3 5 2.5 4.0 1024.0 0.5 3.0|0.0 1.0 785 true");
   }
   {  // the same every run: what it says, and how many random numbers it takes
      const char* text =
         "local t = {}\nfor i = 1, 200 do t['k' .. i * 37 % 101] = i end\n"
         "run(function()\n   for k, v in pairs(t) do if math.random(3) == 1 then print(k, v) end end\n"
         "   local s = {} for i = 1, 500 do s[i] = {math.random(5), i} end\n"
         "   table.sort(s, function(a, b) return a[1] < b[1] end)\n"
         "   for i = 1, 40 do print(s[i][2]) wait(math.random() * 0.1) end\nend)";
      Run a(text), b(text);
      a.steps(1000);
      b.steps(1000);
      CHECK(a.said() == b.said() && a.draws == b.draws && a.draws > 500 && a.script.errors().empty() && a.script.tasks() == 0);
      // (and as it was when this was written: the order's fixed for good)
      Run c("for k in pairs({one = 1, two = 2, three = 3, four = 4, five = 5}) do print(k) end");
      CHECK(c.said() == "three|one|four|five|two");
   }
   {  // a function of the host's, with what it's for
      int count = 0;
      Script s(120, []{return 0.;});
      s.setHost(&count);
      s.define("count", [](lua_State* lua){Script::host<int>(lua) += (int)luaL_checkinteger(lua, 1); return 0;});
      s.load("run(function() count(2) wait(0) count(5) end)", "host.lua");
      s.step();
      CHECK(count == 2);
      s.step();
      CHECK(count == 7);
   }
   return UnitTest::result();
}
