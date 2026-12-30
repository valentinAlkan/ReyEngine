#include "Sound.h"
#include <algorithm>
#include <vector>
#include "raylib.h"

namespace ReyEngine {

/////////////////////////////////////////////////////////////////////////////////////////
bool audioReady() {return IsAudioDeviceReady();}

namespace {float masterVolume = 1;}
/////////////////////////////////////////////////////////////////////////////////////////
void setMasterVolume(float volume) {
   masterVolume = std::clamp(volume, 0.f, 1.f);
   if (IsAudioDeviceReady()) ::SetMasterVolume(masterVolume);
}
/////////////////////////////////////////////////////////////////////////////////////////
float getMasterVolume() {return masterVolume;}

struct Sound::Voices {
   ::Sound source{};
   std::vector<::Sound> aliases;  //the others, sharing its samples
   std::vector<uint64_t> started; //when each last started (by plays, counted)
   uint64_t plays = 0;
   float seconds = 0;
   ::Sound& voice(size_t i){return i == 0 ? source : aliases[i - 1];}
   [[nodiscard]] size_t count() const {return aliases.size() + 1;}
};

/////////////////////////////////////////////////////////////////////////////////////////
std::expected<std::shared_ptr<Sound>, std::string> Sound::load(const std::filesystem::path& file, size_t voices) {
   if (!std::filesystem::exists(file)) return std::unexpected("no file " + file.string());
   Wave wave = LoadWave(file.string().c_str());
   if (!IsWaveValid(wave)) return std::unexpected("can't read " + file.string());
   auto v = std::make_unique<Voices>();
   v->seconds = wave.sampleRate > 0 ? (float)wave.frameCount / (float)wave.sampleRate : 0;
   if (IsAudioDeviceReady()) {
      v->source = LoadSoundFromWave(wave);
      for (size_t i = 1; i < std::max<size_t>(voices, 1); i++) v->aliases.push_back(LoadSoundAlias(v->source));
   }
   UnloadWave(wave);
   v->started.assign(v->count(), 0);
   return std::shared_ptr<Sound>(new Sound(std::move(v)));
}

/////////////////////////////////////////////////////////////////////////////////////////
std::shared_ptr<Sound> Sound::fromPcm16(const int16_t* samples, size_t frames, unsigned sampleRate, unsigned channels, size_t voices) {
   auto v = std::make_unique<Voices>();
   v->seconds = sampleRate > 0 ? (float)frames / (float)sampleRate : 0;
   if (IsAudioDeviceReady() && samples && frames > 0 && sampleRate > 0 && channels > 0) {
      Wave wave{static_cast<unsigned>(frames), sampleRate, 16, channels, const_cast<int16_t*>(samples)};
      v->source = LoadSoundFromWave(wave);
      for (size_t i = 1; i < std::max<size_t>(voices, 1); i++) v->aliases.push_back(LoadSoundAlias(v->source));
   }
   v->started.assign(v->count(), 0);
   return std::shared_ptr<Sound>(new Sound(std::move(v)));
}

Sound::Sound(std::unique_ptr<Voices> voices): _voices(std::move(voices)) {}

/////////////////////////////////////////////////////////////////////////////////////////
Sound::~Sound() {
   if (!IsSoundValid(_voices->source)) return;
   for (auto& a : _voices->aliases) UnloadSoundAlias(a);
   UnloadSound(_voices->source);
}

/////////////////////////////////////////////////////////////////////////////////////////
bool Sound::play(float volume, float pitch, float pan) {
   if (!IsAudioDeviceReady() || !IsSoundValid(_voices->source)) return false;
   // a free voice, or the oldest
   size_t pick = 0;
   bool free = false;
   for (size_t i = 0; i < _voices->count() && !free; i++) {
      if (!IsSoundPlaying(_voices->voice(i))) {pick = i; free = true;}
      else if (_voices->started[i] < _voices->started[pick]) pick = i;
   }
   ::Sound& s = _voices->voice(pick);
   if (!free) StopSound(s);
   SetSoundVolume(s, std::clamp(volume, 0.f, 1.f));
   SetSoundPitch(s, std::max(pitch, 0.01f));
   SetSoundPan(s, 0.5f - 0.5f * std::clamp(pan, -1.f, 1.f)); //(raylib's: 1 is left, 0 right)
   PlaySound(s);
   _voices->started[pick] = ++_voices->plays;
   return true;
}

/////////////////////////////////////////////////////////////////////////////////////////
void Sound::setVolume(float volume) {
   if (!IsAudioDeviceReady() || !IsSoundValid(_voices->source)) return;
   const float clamped = std::clamp(volume, 0.f, 1.f);
   for (size_t i = 0; i < _voices->count(); i++) SetSoundVolume(_voices->voice(i), clamped);
}

/////////////////////////////////////////////////////////////////////////////////////////
void Sound::loop(float volume, float pitch) {
   if (!IsAudioDeviceReady() || !IsSoundValid(_voices->source)) return;
   const float clamped = std::clamp(volume, 0.f, 1.f);
   ::Sound& s = _voices->voice(0);
   SetSoundVolume(s, clamped);
   SetSoundPitch(s, std::max(pitch, 0.01f));
   if (clamped > 0 && !IsSoundPlaying(s)) {
      PlaySound(s);
      _voices->started[0] = ++_voices->plays;
   }
}

/////////////////////////////////////////////////////////////////////////////////////////
size_t Sound::playing() const {
   if (!IsAudioDeviceReady() || !IsSoundValid(_voices->source)) return 0;
   size_t n = 0;
   for (size_t i = 0; i < _voices->count(); i++) n += IsSoundPlaying(_voices->voice(i)) ? 1 : 0;
   return n;
}

size_t Sound::voices() const {return _voices->count();}
float Sound::seconds() const {return _voices->seconds;}

void Sound::stop() {
   if (!IsSoundValid(_voices->source)) return;
   for (size_t i = 0; i < _voices->count(); i++) StopSound(_voices->voice(i));
}

} //ReyEngine
