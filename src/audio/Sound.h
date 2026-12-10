#pragma once
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

// Sounds to play: loaded from a file, each with a few voices so it can play over itself (a gun fired again before the
// last shot's died away). Played through the window's audio device; without one (none on the machine, or no window
// yet), loading still works and nothing plays.
namespace ReyEngine {
   [[nodiscard]] bool audioReady();

   class Sound {
   public:
      /// a sound from a file (WAV, OGG, MP3, FLAC), able to play voices times at once
      static std::expected<std::shared_ptr<Sound>, std::string> load(const std::filesystem::path& file, size_t voices = 4);
      ~Sound();
      Sound(const Sound&) = delete;
      Sound& operator=(const Sound&) = delete;

      /// Plays it on a voice that's free, or (all busy) the one that started longest ago: volume 0 to 1, pitch (1: as
      /// recorded; 2: an octave up, and twice as fast), pan -1 (left) to 1 (right). False if it can't play (no audio).
      bool play(float volume = 1, float pitch = 1, float pan = 0);
      /// how many of its voices are playing
      [[nodiscard]] size_t playing() const;
      [[nodiscard]] size_t voices() const;
      /// its length, seconds
      [[nodiscard]] float seconds() const;
      void stop();
   private:
      struct Voices;
      explicit Sound(std::unique_ptr<Voices> voices);
      std::unique_ptr<Voices> _voices;
   };
}
