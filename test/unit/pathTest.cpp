// What a path's "~" means: the user's home directory only alone and at the front. And what's read of a file.
#include "UnitTest.h"
#include "FileSystem.h"
#include "Platform.h"
#include <fstream>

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
   {  // a file's bytes as they are; as text, without carriage returns; again after being read
      const auto file = std::filesystem::temp_directory_path() / "reyengine_path_test.bin";
      const std::string bytes("a\r\nb\0\r\xff", 7);
      std::ofstream(file, std::ios::binary) << bytes;
      {
         auto handle = FileSystem::File(file.string()).openReadOnly();
         CHECK(handle.has_value());
         if (handle) {
            for (int i = 0; i < 2; i++) {
               const auto read = (*handle)->readFile();
               CHECK(std::string(read.begin(), read.end()) == bytes);
            }
            CHECK((*handle)->readFileAsString() == std::string("a\nb\0\xff", 5));
         }
      }
      std::filesystem::remove(file);
   }
   return UnitTest::result();
}
