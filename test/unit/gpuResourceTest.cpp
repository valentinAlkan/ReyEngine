// Textures and shaders on the GPU: who owns a texture moved, and a vertex shader alone. In a hidden window (skipped with
// nowhere to open one).
#include "UnitTest.h"
#include "Shader.h"
#include "rlgl.h"

using namespace ReyEngine;

int main(){
   SetTraceLogLevel(LOG_WARNING);
   SetConfigFlags(FLAG_WINDOW_HIDDEN);
   InitWindow(64, 64, "gpu resource test");
   if (!IsWindowReady()) return 77;
   auto& orphans = ReyTexture::OrphanedTextureCache::instance();
   {  // moved: the new one's alone, released once
      ReyTexture first(Size<int>(4, 4), Colors::red);
      const unsigned id = first.getTexture().id;
      CHECK(first && id != 0);
      const size_t before = orphans.size();
      {
         ReyTexture second(std::move(first));
         CHECK(second && second.getTexture().id == id);
         CHECK(!first && first.getTexture().id == 0);
      }
      CHECK(orphans.size() == before + 1);
   }
   {  // compiled as a vertex shader (as a fragment shader it fails, and raylib gives its default)
      const auto shader = ReyShader::makeVertex(VertexOnlyShaderPrototype::fromMemory(
         "#version 330\nin vec3 vertexPosition;\nuniform mat4 mvp;\nvoid main(){gl_Position = mvp * vec4(vertexPosition, 1.0);}\n"));
      CHECK(shader->valid() && shader->getShader().id != rlGetShaderIdDefault());
   }
   return UnitTest::result();
}
