// cgltf (raylib's copy), built as the engine's own: every cgltf_ name is rey_cgltf_ (rey_cgltf.h is made from raylib's
// cgltf.h when CMake runs), so it can be linked beside raylib, which has its own, and used without raylib.
// Numbers in the JSON are read as floats with one correct rounding on every platform (atof differs, and rounds twice).
#include <stddef.h>
float rey_cgltf_parse_float(const char* text);
#define CGLTF_ATOF(text) rey_cgltf_parse_float(text)
#define CGLTF_IMPLEMENTATION
#include "rey_cgltf.h"
