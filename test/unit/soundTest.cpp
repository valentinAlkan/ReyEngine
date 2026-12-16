// Sounds loaded with no audio device (none is opened here): they load, know their length, and don't play.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include "Sound.h"
#include "UnitTest.h"

using namespace ReyEngine;

namespace {
   /// a WAV of a second's silence, 16-bit mono at 8 kHz
   void writeWav(const std::filesystem::path& path){
      const uint32_t rate = 8000, frames = 8000, bytes = frames * 2;
      std::ofstream out(path, std::ios::binary);
      auto u32 = [&out](uint32_t v){out.write(reinterpret_cast<const char*>(&v), 4);};
      auto u16 = [&out](uint16_t v){out.write(reinterpret_cast<const char*>(&v), 2);};
      out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8);
      u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
      out.write("data", 4); u32(bytes);
      for (uint32_t i = 0; i < frames; i++) u16(0);
   }
}

int main(){
   const auto file = std::filesystem::temp_directory_path() / "rey_sound_test.wav";
   writeWav(file);
   {
      auto sound = Sound::load(file, 4);
      CHECK(sound.has_value());
      if (sound) {
         CHECK(UnitTest::near((*sound)->seconds(), 1, 1e-3));
         CHECK(!audioReady() && !(*sound)->play(1, 1, 0) && (*sound)->playing() == 0);
      }
   }
   {
      int16_t samples[4000]{};
      auto pcm = Sound::fromPcm16(samples, 4000, 8000, 1, 1);
      CHECK(pcm != nullptr);
      CHECK(UnitTest::near(pcm->seconds(), 0.5, 1e-3));
      pcm->setVolume(0.5f);
      pcm->loop(0.5f);
      CHECK(pcm->playing() == 0);
   }
   CHECK(!Sound::load(file.parent_path() / "no_such_sound.wav").has_value());
   std::filesystem::remove(file);
   return UnitTest::result();
}
