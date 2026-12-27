#pragma once
// Replays and a test port for the engine's test programs:
//
//   --test-port <port>      let a test drive the window over a local socket (see ReyEngine::TestServer and
//                           tools/testctl.py). Adds "widgets" and "widget" (below), and "replay".
//   --replay <file>         play a recorded run back, held at its first frame: F7 (or "replay run") runs it
//   --replay-start <file>   the same, but it starts playing straight away
//   --replay-speed <times>  how fast to play it back (0: as fast as it will go). F5 and F6 step it while it plays.
//   --no-record             don't record this run
//
// Otherwise every run is recorded to replays/<app>/last.reyreplay beside the program (the one before is kept as
// previous.reyreplay). F9 saves a copy of the run so far, named for when it was saved, and puts its path on the
// clipboard: press it right after something goes wrong, and the copy shows it happening.
//
// A replay gives each frame the input and time step it had, so a run plays back the same on the same build. Play it
// back on a build of the same code: changed code can go its own way.
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include "Window.h"
#include "Canvas.h"
#include "Widget.h"
#include "Replay.h"
#include "TestServer.h"
#include "InputManager.h"
#include "Platform.h"
#include "Logger.h"

namespace TestHarness {
   struct Options {
      std::optional<std::string> replayFile;
      bool replayHeld = true;  //whether a playback waits at its first frame to be run
      float replaySpeed = 1;
      bool record = true;
      std::optional<uint16_t> testPort;
   };

   /// the options above, from the command line. Anything else is left for the program.
   inline Options parse(int argc, char** argv) {
      Options options;
      for (int i = 1; i < argc; i++) {
         auto is = [&](const char* name){return strcmp(argv[i], name) == 0;};
         bool hasValue = i + 1 < argc;
         if (is("--test-port") && hasValue) options.testPort = (uint16_t)std::stoi(argv[++i]);
         else if (is("--replay") && hasValue) options.replayFile = argv[++i];
         else if (is("--replay-start") && hasValue) {options.replayFile = argv[++i]; options.replayHeld = false;}
         else if (is("--replay-speed") && hasValue) options.replaySpeed = std::stof(argv[++i]);
         else if (is("--no-record")) options.record = false;
      }
      return options;
   }

   /// a widget's size in window pixels: its own, by the zoom of the canvases it's in
   inline ReyEngine::Size<float> windowSize(const ReyEngine::Widget& widget) {
      const auto scale = widget.getWindowTransform().extractScale();
      return {widget.getWidth() * scale.x, widget.getHeight() * scale.y};
   }

   /// the middle of a widget in window pixels
   inline ReyEngine::Pos<float> windowCenter(const ReyEngine::Widget& widget) {
      return widget.toWindowSpace({widget.getWidth() / 2, widget.getHeight() / 2}).get();
   }

   /// the widget tree's lines for "widgets": each widget's name, type, rect in window pixels, and state
   inline void describeWidgets(ReyEngine::TypeNode* node, int depth, const std::string& filter, std::ostringstream& out) {
      using namespace ReyEngine;
      for (auto child : node->getChildren()) {
         int childDepth = depth;
         if (auto isWidget = child->as<Widget>()) {
            auto widget = isWidget.value();
            childDepth++;
            if (filter.empty() || widget->getName().find(filter) != std::string::npos) {
               auto topLeft = widget->toWindowSpace({0, 0}).get();
               auto size = windowSize(*widget);
               out << std::string(depth * 2, ' ') << widget->getName() << " " << widget->getTypeName() << " "
                   << (int)topLeft.x << " " << (int)topLeft.y << " " << (int)size.x << " " << (int)size.y;
               if (!widget->getVisible()) out << " hidden";
               if (!widget->getIsEnabled()) out << " disabled";
               if (widget->isHovered()) out << " hovered";
               if (widget->isFocused()) out << " focused";
               out << "\n";
            }
         }
         describeWidgets(child, childDepth, filter, out);
      }
   }

   /// the first widget by this name, depth first
   inline ReyEngine::Widget* findWidget(ReyEngine::TypeNode* node, const std::string& name) {
      using namespace ReyEngine;
      for (auto child : node->getChildren()) {
         if (auto isWidget = child->as<Widget>(); isWidget && isWidget.value()->getName() == name) return isWidget.value();
         if (auto found = findWidget(child, name)) return found;
      }
      return nullptr;
   }

   /// F9 saves a copy of the replay being recorded; and a line at the bottom of the window says so, or says how a
   /// playback is going. Draws only where its line is, so it's never in the way of the clicks under it.
   class ReplayBar : public ReyEngine::Widget {
   public:
      REYENGINE_OBJECT(ReplayBar)
      ReplayBar(ReyEngine::Replay* replay = nullptr): _replay(replay){}
      static constexpr float NOTICE_SECONDS = 4;
   protected:
      void _init() override {
         setProcess(true);
      }
      void _process(float dt) override {
         using namespace ReyEngine;
         bool down = InputManager::isKeyDown(InputInterface::KeyCode::KEY_F9);
         bool pressed = down && !_saveHeld;
         _saveHeld = down;
         if (pressed) save();
         _noticeLeft = std::max(0.0f, _noticeLeft - dt);
         std::string text;
         if (_replay && _replay->isPlaying()) text = "Replay: " + _replay->status() + "   (F7 run/hold, F5/F6 speed)";
         else if (_noticeLeft > 0) text = _notice;
         _text = text;
         //just big enough for the line, in the middle of the bottom of the window
         if (auto parent = getParentWidget(); parent && !text.empty()) {
            auto size = measureText(text, theme->font) + Size<float>(24, 12);
            auto parentWidth = parent.value()->getWidth(), parentHeight = parent.value()->getHeight();
            setRect((parentWidth - size.x) / 2, parentHeight - size.y - 12, size.x, size.y);
         } else {
            setRect(0, 0, 0, 0);
         }
      }
      void render2D(ReyEngine::RenderContext&) const override {
         using namespace ReyEngine;
         if (_text.empty()) return;
         auto rect = getSizeRect();
         drawRectangleRounded(rect, Theme::roundness(rect, theme->metrics.radius), theme->metrics.segments, theme->palette.tooltip);
         auto& font = theme->font;
         drawText(_text, {12, 6}, font, theme->palette.onAccent, font->size, font->spacing);
      }
   private:
      void save() {
         if (!_replay || !_replay->isRecording()) return;
         char stamp[32];
         auto now = std::time(nullptr);
         std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::localtime(&now));
         auto path = _replay->getPath().parent_path() / (std::string("replay-") + stamp + _replay->getPath().extension().string());
         _noticeLeft = NOTICE_SECONDS;
         if (!_replay->saveCopy(path)) {
            _notice = "Couldn't save the replay (see the log)";
            return;
         }
         SetClipboardText(path.string().c_str());
         ReyEngine::Logger::info() << "Replay saved: " << path.string() << std::endl;
         _notice = "Replay saved, path copied: " + path.filename().string();
      }
      ReyEngine::Replay* _replay;
      bool _saveHeld = false;
      float _noticeLeft = 0;
      std::string _notice;
      std::string _text;
   };

   /// record or play back this window's run, as the options say, and start the test port if asked for. Call once the
   /// window's widgets are made, before exec. Returns the test server, if one started, for the program's own commands.
   inline ReyEngine::TestServer* setup(ReyEngine::Window& window, const Options& options, const std::string& appName) {
      using namespace ReyEngine;
      auto& replay = window.getReplay();
      if (options.replayFile) {
         replay.setSpeed(options.replaySpeed);
         if (replay.play(options.replayFile.value()) && options.replayHeld) replay.holdAt(0);
      } else if (options.record) {
         auto folder = std::filesystem::path(CrossPlatform::getExeDir()) / "replays" / appName;
         std::error_code ignored;
         std::filesystem::create_directories(folder, ignored);
         std::filesystem::rename(folder / "last.reyreplay", folder / "previous.reyreplay", ignored);
         replay.record(folder / "last.reyreplay");
      }
      auto root = window.getCanvas();
      make_child<ReplayBar>(root, "replayBar", &replay);

      if (!options.testPort) return nullptr;
      auto server = window.startTestServer(options.testPort.value());
      if (!server) return nullptr;
      replay.addTestCommands(*server);
      auto rootNode = root->getNode();
      server->addCommand("widgets", "widgets [<part of a name>]: every widget (or those whose names have that in them): name, type, x y width height in window pixels, and whether it's hidden, disabled, hovered or focused",
         [rootNode](const std::vector<std::string>& args) {
            std::ostringstream out;
            describeWidgets(rootNode, 0, args.empty() ? "" : args[0], out);
            return out.str();
         });
      server->addCommand("widget", "widget <name>: a widget's x y width height in window pixels, then its center (to click)",
         [rootNode](const std::vector<std::string>& args) {
            if (args.size() != 1) throw std::runtime_error("usage: widget <name>");
            auto widget = findWidget(rootNode, args[0]);
            if (!widget) throw std::runtime_error("no widget named " + args[0]);
            auto topLeft = widget->toWindowSpace({0, 0}).get();
            auto size = windowSize(*widget);
            auto center = windowCenter(*widget);
            std::ostringstream out;
            out << (int)topLeft.x << " " << (int)topLeft.y << " " << (int)size.x << " " << (int)size.y << "\n"
                << "center " << (int)center.x << " " << (int)center.y;
            return out.str();
         });
      return server;
   }
}
