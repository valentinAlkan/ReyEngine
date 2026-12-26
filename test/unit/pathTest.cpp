// What a path's "~" means: the user's home directory only alone and at the front. (Only paths' text: nothing's touched.)
#include "UnitTest.h"
#include "FileSystem.h"
#include "Platform.h"

using namespace ReyEngine;
using FileSystem::Path;

int main(){
   const std::filesystem::path home = CrossPlatform::getUserDir();
   auto parsed = [](const char* text){return std::filesystem::path(Path(text).str()).lexically_normal();};
   auto plain = [](const std::filesystem::path& p){return p.lexically_normal();};
   CHECK(parsed("~") == plain(home));
   CHECK(parsed("~/x/y") == plain(home / "x" / "y"));
   for (const char* text : {"work/~tmp", "work/~$report.docx", "work/~/x", "~tmp", "~tmp/x", "work/a~b", "work/x~"}) {
      CHECK(parsed(text) == plain(text));
   }
   return UnitTest::result();
}
