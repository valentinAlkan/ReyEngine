// JSON numbers to floats for rey_cgltf.c: std::from_chars rounds correctly, and the same on every platform
#include <charconv>
#include <cstring>

extern "C" float rey_cgltf_parse_float(const char* text) {
   float value = 0;
   while (*text == ' ' || *text == '+') text++; //from_chars takes neither
   std::from_chars(text, text + std::strlen(text), value);
   return value;
}
