#pragma once
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

// Sounds to play: loaded from a file or 16-bit PCM samples, each with a few voices so it can play over itself (a gun
// fired again before the last shot's died away). Played through the window's audio device; without one (none on the
// machine, or no window yet), loading still works and nothing plays.
namespace ReyEngine {
   [[nodiscard]] bool audioReady();
   /// everything played scaled by this (0 to 1; 1 as made), now or once the audio device opens: under any volumes of
   /// the game's own (tests run muted with it)
   void setMasterVolume(float volume);
   [[nodiscard]] float getMasterVolume();

   class Sound {
   public:
      /// a sound from a file (WAV, OGG, MP3, FLAC), able to play voices times at once
      static std::expected<std::shared_ptr<Sound>, std::string> load(const std::filesystem::path& file, size_t voices = 4);
      /// a sound built from signed 16-bit PCM samples (frames * channels samples)
      static std::shared_ptr<Sound> fromPcm16(const int16_t* samples, size_t frames, unsigned sampleRate, unsigned channels = 1, size_t voices = 1);
      ~Sound();
      Sound(const Sound&) = delete;
      Sound& operator=(const Sound&) = delete;

      /// Plays it on a voice that's free, or (all busy) the one that started longest ago: volume 0 to 1, pitch (1: as
      /// recorded; 2: an octave up, and twice as fast), pan -1 (left) to 1 (right). False if it can't play (no audio).
      bool play(float volume = 1, float pitch = 1, float pan = 0);
      /// Sets the volume (0 to 1) on every voice, including those currently playing.
      void setVolume(float volume);
      /// Keeps a looping sound playing at volume: adjusts volume while playing, and restarts when finished if volume > 0;
      /// at pitch (1: as recorded; 2: an octave up, and twice as fast), changed as it plays (an engine's revs)
      void loop(float volume, float pitch = 1);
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
