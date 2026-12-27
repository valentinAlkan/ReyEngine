#pragma once
#include "ReyObject.h"
#include "Application.h"
#include "InputManager.h"
#include <unordered_set>
#include "WeakUnits.h"
#include "WindowPrototype.h"
#include "Canvas.h"
#include "FixedStep.h"

namespace ReyEngine{
   namespace Internal::Tree { struct Windowable;}
   namespace Internal { class GpuTimer;}
   class Canvas;
   class Widget;
   class TestServer;
   class Replay;
   class Window : public EventPublisher {
   public:

      EVENT(WindowExecEvent, 6565546464){}};
      EVENT_ARGS(WindowResizeEvent, 6565546465, Size<float> newSize)
      , size(newSize)
      {}
         Size<float> size;
      };
      EVENT_ARGS(WindowMoveEvent, 321657798551, Pos<float> newPos)
      , position(newPos)
      {}
         Pos<int> position;
      };
      virtual void exec();
      /// end exec after this frame, as if the window's close button had been pressed
      void close(){_closeRequested = true;}
      ~Window();

      bool isEditor(){return _isEditor;}
      static WindowSpace<Pos<float>> getMousePos(); //returns global mouse position
      static Vec2<double> getMousePct(); //returns global mouse position as a percentage of the window size from 0 to 1
      std::shared_ptr<Canvas> getCanvas();
      Size<float> getSize(){return getWindowSize();}
      void setSize(Size<float> newSize);
      Pos<float> getPosition(){return getWindowPosition();}
      void setPosition(Pos<float> newPos){setWindowPosition(newPos);}
      void maximize(){maximizeWindow();}
      void minimize(){minimizeWindow();}
      inline EngineFrameCount getFrameCount() const {return _frameCounter;}
//      std::optional<std::shared_ptr<Draggable>>getDragNDrop(){if (_dragNDrop) return _dragNDrop; return std::nullopt;}
      inline void keyInput(InputInterface::KeyCode){};
      int getFPS() const {return GetFPS();}
      /// wait for the display's refresh to show each frame (the default), or not: then the frame rate cap is lifted too,
      /// and frames come as fast as they're made (for profiling: a frame's time is then what it costs, GPU included). A
      /// graphics driver can hold vsync on anyway, by the program's name (AMD's OpenGL driver for any sof.exe)
      void setVsync(bool on);
      [[nodiscard]] bool getVsync() const {return IsWindowState(FLAG_VSYNC_HINT);}
      /// fill the monitor it's on, without a border, or go back to the window it was. An ordinary window still: another
      /// program switched to comes in front of it.
      void setBorderlessFullscreen(bool on);
      [[nodiscard]] bool isBorderlessFullscreen() const {return IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);}
      void setInternalLogLevel(int logLevel){SetTraceLogLevel(logLevel);}
      bool isClosing() const {return _isClosing;}
      /// let tests drive this window over a local socket (see TestServer). Debug only. Returns null if it can't
      /// listen; the window owns the server either way.
      TestServer* startTestServer(uint16_t port);
      [[nodiscard]] TestServer* getTestServer() const {return _testServer.get();}
      /// what the window takes in, to record or play back (see Replay). Idle until asked.
      Replay& getReplay();
      /// how long each part of the last whole frame took, in milliseconds: taking in input (and a replay's or test's),
      /// updating (processing, easings, deferred calls), drawing the scene, and putting it on the window, which includes
      /// waiting for vsync or the frame rate cap. And gpu: how long the GPU took to draw a frame and put it on the window
      /// (from GL timestamps: a frame a few before, as its result is back; negative till one is, or if the driver can't
      /// time)
      struct FrameTimes {
         double input = 0, update = 0, draw = 0, present = 0, total = 0, gpu = -1;
      };
      [[nodiscard]] const FrameTimes& getFrameTimes() const {return _frameTimes;}
      /// physics steps a second (see Processable::_physics_process). 120 unless set.
      void setPhysicsRate(int stepsPerSecond){_physicsClock.setRate(stepsPerSecond);}
      [[nodiscard]] const FixedStep& getPhysicsClock() const {return _physicsClock;}
      /// physics from here as if the window had just opened: no time carried over. For a run that starts part way through
      /// (one recorded from there, say), so it steps the same as when it's played back from the start.
      void resetPhysicsClock(){_physicsClock.reset();}
   protected:
      Window(const std::string& title, int width, int height, const std::vector<WindowFlags>& flags, int targetFPS = 0);
      void initialize(std::optional<std::unique_ptr<TypeNode>> root);
      void _on_tree_updated();
      static constexpr size_t INPUT_COUNT_LIMIT = 256;
   private:
      Handled __process_unhandled_input(const InputEvent&) const;
      bool _isEditor = false; //enables other features
      uint64_t _frameCounter=0;
      int _targetFPS;
      std::chrono::milliseconds _keyDownRepeatDelay = std::chrono::milliseconds(500); //how long a key must be held down before it counts as a repeat
      std::chrono::milliseconds _keyDownRepeatRate = std::chrono::milliseconds(25); //how long must pass before each key repeat event is sent
      std::chrono::milliseconds _doubleClickThreshold = std::chrono::milliseconds(500); //time threshold for a mouse input to be considered double click
      float _doubleClickReach = 6; //pixels apart (straight across) a double click's two clicks can be, at most
      std::queue<std::unique_ptr<InputEvent>> _inputQueueMouse; //a place to hold programatically generated input
      std::queue<std::unique_ptr<InputEvent>> _inputQueueKey; //a place to hold programatically generated input
      std::unique_ptr<TypeNode> _root;
      Canvas* _canvas;
      bool _isClosing = false;
      bool _closeRequested = false;
      DeferredCallList _deferredCallList;
      std::unique_ptr<TestServer> _testServer;
      std::unique_ptr<Replay> _replay;
      FrameTimes _frameTimes;
      std::unique_ptr<Internal::GpuTimer> _gpuTimer;
      FixedStep _physicsClock;

      /////////////////////
      /////////////////////
      friend class Application;
      friend class Internal::Tree::Windowable;
   };
}
