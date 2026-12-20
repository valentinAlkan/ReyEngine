// A run recorded, then played back in a window of another size, and held and run on part way through a frame: the same
// looking about (from the mouse's grab on) and the same time passed on every frame. In a hidden window; with nowhere to
// open one, it's skipped.
#include <filesystem>
#include <format>
#include "InputManager.h"
#include "Replay.h"
#include "UnitTest.h"

using namespace ReyEngine;

namespace {
   constexpr int SKIPPED = 77;
   constexpr int FRAMES = 40, GRAB = 10;

   /// what a game does with its input: grabs the mouse, looks about by how far it's moved, counts the time
   struct Game {
      Vec2<float> look;
      double time = 0;
      int frame = 0;
      Size<float> size;
      [[nodiscard]] std::string state() const {return std::format("{},{},{:.6f},{}x{}", look.x, look.y, time, size.x, size.y);}
      void step() {
         if (frame > GRAB) look += InputManager::getMouseDelta();
         if (frame == GRAB) DisableCursor(); //(puts the mouse in the middle of the window)
         time += getFrameDelta();
         frame++;
      }
   };

   void moveMouse(int x, int y) {
      AutomationEvent event{};
      event.type = 7; //(raylib's INPUT_MOUSE_POSITION: see Replay.cpp)
      event.params[0] = x;
      event.params[1] = y;
      PlayAutomationEvent(event);
   }
   void endFrame() {
      BeginDrawing();
      EndDrawing();
   }
   Size<float> windowSize() {return {(float)GetScreenWidth(), (float)GetScreenHeight()};}
}

int main() {
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(800, 600, "replay test");
   if (!IsWindowReady()) {
      std::printf("no window: skipped\n");
      return SKIPPED;
   }
   SetTargetFPS(200);
   const auto file = std::filesystem::temp_directory_path() / std::format("reyReplayTest{}.replay", (unsigned long long)std::chrono::steady_clock::now().time_since_epoch().count());
   Game recorded;
   {
      Replay replay(0);
      replay.addCheck("game", [&recorded]{return recorded.state();});
      CHECK(replay.record(file));
      for (int i = 0; i < FRAMES; i++) {
         recorded.size = replay.beginFrame(windowSize());
         // (grabbed, it goes from the middle: a few pixels a frame)
         if (i > GRAB) moveMouse(400 + 3 * (i - GRAB), 300 - 2 * (i - GRAB));
         else moveMouse(50 + i, 80);
         replay.input();
         recorded.step();
         replay.endFrame();
         endFrame();
      }
   }
   CHECK(recorded.look.x == 3 * (FRAMES - 1 - GRAB) && recorded.look.y == -2 * (FRAMES - 1 - GRAB));
   CHECK(recorded.time > 0.05);
   // as recorded; in a window it doesn't fit; and held, and let go part way through a frame (as a test's command is)
   struct Case {const char* name; int height; bool held;};
   for (const Case& c : {Case{"the same window", 600, false}, Case{"a shorter window", 560, false}, Case{"held", 600, true}, Case{"held, in a shorter window", 560, true}}) {
      EnableCursor();
      Replay replay(0);
      Game game;
      replay.addCheck("game", [&game]{return game.state();});
      CHECK(replay.play(file));
      SetWindowSize(800, c.height);
      endFrame();
      CHECK(GetScreenHeight() == c.height);
      if (c.held) replay.holdAt(0);
      for (int i = 0; i < FRAMES * 5 && replay.getFrame() < FRAMES; i++) {
         game.size = replay.beginFrame(windowSize());
         const bool stopped = c.held && i % 4 < 3; //(held three frames, then one let by)
         if (c.held && !stopped) replay.holdAt(replay.getFrame() + 1);
         const uint64_t before = replay.getFrame();
         replay.input();
         // (a held frame: no time passes, and the mouse stays where it was)
         const int at = game.frame;
         game.step();
         replay.endFrame();
         if (replay.getFrame() == before) game.frame = at;
         endFrame();
      }
      std::printf("%s: %s\n", c.name, replay.status().c_str());
      CHECK(replay.getFrame() == FRAMES);
      CHECK(replay.status().find("checks match") != std::string::npos);
      CHECK(game.look == recorded.look);
   }
   std::error_code ignored;
   std::filesystem::remove(file, ignored);
   CloseWindow();
   return UnitTest::result();
}
