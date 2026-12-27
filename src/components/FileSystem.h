#pragma once
#include <vector>
#include <string>
#include <optional>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <functional>
#include <set>
#include <ranges>
#include <algorithm>
#include "Platform.h"
#include "Logger.h"
#include <expected>

namespace ReyEngine::FileSystem {
   static constexpr char SCENE_PATH_SEP = REYENGINE_SCENE_PATH_SEP;
   static constexpr char _PATH_SEP_WIN = REYENGINE_PATH_SEP_WIN;
   static constexpr char _PATH_SEP_OTHER = REYENGINE_PATH_SEP_OTHER;
   static constexpr char FILESYSTEM_PATH_SEP =
      #ifdef _WIN32
         _PATH_SEP_WIN;
      #else
         _PATH_SEP_OTHER;
      #endif
   struct Directory;
   struct File;
   struct DirectoryContents;
   struct FileHandleReadOnly;
   struct FileHandleReadWrite;
   class FileHandleError;
   struct Path {
      enum PathType {EMPTY, REGULAR_FILE, DIRECTORY, SYMLINK, BLOCK_FILE, CHAR_FILE, FIFO, SOCKET, OTHER};
      enum EraseType {MUST_EXIST, CAN_EXIST}; // The erased path must exist, or is allowed to not exist
      Path() = default;
      Path(const File& file);
      Path(const char* path): _path(path){ parsePath();}
      Path(const std::string& path): _path(path){ parsePath();}
      Path(const Path& other) : _path(other._path), _pathType(other._pathType) {}
      Path(Path&& other) noexcept : _path(std::move(other._path)), _pathType(other._pathType) {}
      [[nodiscard]] bool exists() const {return std::filesystem::exists(_path);};
      [[nodiscard]] std::string head() const {if (_path.has_parent_path())return _path.parent_path().string(); return {FILESYSTEM_PATH_SEP, 1};} //python-like : returns path up to parent dir as a string
      [[nodiscard]] std::string tail() const {return _path.filename().string();} //python-like : returns filename and ext as a string
      [[nodiscard]] std::pair<std::string, std::string> headAndTail() const {return {head(), tail()};}
      [[nodiscard]] File toFile() const;
      [[nodiscard]] Directory toDir() const;
      [[nodiscard]] std::string abs() const {return std::filesystem::absolute(_path).string();}
      [[nodiscard]] std::string str() const {return _path.string();}
      [[nodiscard]] std::string canonical() const {return std::filesystem::canonical(_path).string();}
      [[nodiscard]] bool isRegularFile() const {return _pathType == REGULAR_FILE;}
      [[nodiscard]] bool isDirectory() const {return _pathType == DIRECTORY;}
      [[nodiscard]] PathType getPathType() const {return _pathType;}
      [[nodiscard]] std::optional<Directory> getParentDirectory() const;
      void erase(EraseType eraseType);
      void move(const Path& newPath, bool allowOverwrite=false);

      inline Path& operator/=(const Path& rhs) {_path /= rhs._path; parsePath(); return *this;}
      inline Path& operator/=(const char* rhs) {_path /= rhs; parsePath(); return *this;}
      inline Path& operator/=(const std::string& rhs) {_path /= rhs; parsePath(); return *this;}
      inline Path& operator/=(const std::string_view rhs) {_path /= rhs; parsePath(); return *this;}
      inline Path operator/(const Path& rhs) const {return (_path / rhs._path).string(); }
      inline Path operator/(const char* rhs) const {return (_path / rhs).string();}
      inline Path operator/(const std::string& rhs) const {return (_path / rhs).string();}
      inline Path operator/(const std::string_view rhs) const {return (_path / rhs).string();}
      inline Path operator+(const char* rhs) const {return {*this + std::string(rhs)};}
      inline Path operator+(const std::string& rhs) const {return {_path.string() + rhs};}
      explicit inline operator bool() const {return !_path.empty();}
      inline Path& operator=(const std::string& rhs){*this = rhs.c_str(); parsePath(); return *this;}
      inline Path& operator=(const char* rhs){_path.clear(); _path = rhs; parsePath(); return *this;}
      inline Path& operator=(const Path& rhs){_path.clear(); _path = rhs._path; parsePath(); return *this;}
      inline Path& operator=(Path&& rhs) noexcept {
         if (this != &rhs) {
            _path = std::move(rhs._path);
            _pathType = rhs._pathType;
         }
         return *this;
      }
      inline Path& operator=(const std::filesystem::path& rhs){_path.clear(); _path = rhs; parsePath(); return *this;}
      inline bool operator==(const std::string& rhs) const {return _path == rhs;}
      inline bool operator==(const Path& rhs) const {return _path == rhs._path;}

      inline bool operator<(const Path& rhs) const {return _path < rhs._path;}
      inline bool operator>(const Path& rhs) const {return _path > rhs._path;}
      inline bool operator<=(const Path& rhs) const {return _path <= rhs._path;}
      inline bool operator>=(const Path& rhs) const {return _path >= rhs._path;}
      inline bool operator!=(const Path& rhs) const {return _path != rhs._path;}

      inline auto operator<=>(const Path& rhs) const {return _path <=> rhs._path;}
      friend std::ostream& operator<<(std::ostream& os, const Path& path) {
         if (path.exists()) os << path.canonical();
         else os << path.str();
         return os;
      }
   protected:
      void create(Path::PathType pathType, bool createParent=false);
      void overwrite(bool createParent=false);
      void parsePath();
      void refreshPathType(); //re-read _pathType from disk; _pathType is a cache and can go stale
      std::filesystem::path _path;
      PathType _pathType = EMPTY;
   private:
      friend struct DirectoryContents;
   };

   struct File : public Path {
      using Path::operator=;
      using Path::overwrite;
      using Path::create;
      // A path to a disk. Cannot read from.
      File(){_pathType = REGULAR_FILE;}
      File(const File& other) = default;
      File(File&& other) = default;
      File(const char* other): Path(other){_pathType = REGULAR_FILE;}
      File(const std::string& other): Path(other){_pathType = REGULAR_FILE;}
      File(const Path& other): Path(other){_pathType = REGULAR_FILE;}
      File(Path&& other): Path(std::move(other)){_pathType = REGULAR_FILE;}
      [[nodiscard]] bool isReadable() const;
      [[nodiscard]] bool isWritable() const;
      File& operator=(const File& other) = default;
      File& operator=(const Directory& other) = delete;
      Directory toDir() const = delete;
      void clear(){_path.clear();}
      operator Directory() = delete;
      [[nodiscard]] std::expected<std::shared_ptr<FileHandleReadOnly>, FileHandleError> openReadOnly() const;
      [[nodiscard]] std::expected<std::shared_ptr<FileHandleReadWrite>, FileHandleError> openReadWrite();
      [[nodiscard]] File changeExtension(const std::string& newExtension) const;
      [[nodiscard]] std::optional<std::string> getExtension() const;
      [[nodiscard]] std::optional<std::string> stem() const;
      bool createIfNotExist(bool createParent);
   };

   class FileHandleError : public std::exception{
      const std::string message;
   protected:
      FileHandleError(const std::string& message): message(message){}
   public:
      const char* what() const noexcept override {return message.c_str();}
   };

   class FileMissingError : public FileHandleError {
   public:
      explicit FileMissingError(const std::string& filepath): FileHandleError("File does not exist: " + filepath) {}
   };

   class FileAccessError : public FileHandleError {
   public:
      explicit FileAccessError(const std::string& filepath): FileHandleError("Could not access file: " + filepath) {}
   };

   class DirectoryError : public FileHandleError {
   public:
      explicit DirectoryError(const std::string& filepath): FileHandleError("Could not access directory: " + filepath) {}
   };

   struct FileHandleReadOnly {
      struct LineData {
         LineData(): valid(false){}
         template <typename T> LineData& operator=(const T& stringLike){data = stringLike; return *this;}
         template <typename T> LineData(const T& stringLike): data(stringLike){}
         operator bool() const {return valid;}
         const std::string data;
         bool valid = true;
      };
      // A handle to a file that has been opened and is available to read from.
      ~FileHandleReadOnly(){close();}
      std::vector<char> readFile(); //every byte, as it is
      std::string readFileAsString(); //as text: without carriage returns
      std::vector<char> readBytes(long long count);
      size_t readBytesInPlace(long long count, std::vector<char>& buffer);
      LineData readLine(); //read until we get to a new line (treats cr/nl as single newline).
      std::optional<char> peek() const;
      void seek(uint64_t i){ _ptr = i;}
      bool isEof() const {return _ptr == _end;}
      File file(){return _file;}
   protected:
      FileHandleReadOnly(const File& file): _file(file){open();}
   private:
      void open();
      void close(){_ifs.close();}
      std::ifstream _ifs;
      std::fpos<std::mbstate_t> _ptr = 0;
      std::fpos<std::mbstate_t> _end;
      File _file;

   public:
      // Iterator class for lines of text
      class iterator {
      public:
         using iterator_category = std::forward_iterator_tag;
         using value_type = std::string;
         using difference_type = std::ptrdiff_t;
         using pointer = std::string*;
         using reference = std::string&;
         iterator(std::optional<std::reference_wrapper<FileSystem::FileHandleReadOnly>> file) : _file(file){
            if (_file) {
               _file.value().get().seek(0);
               operator++(); //load first line
            } else {
               is_end = true; // Mark as end if initialized with empty optional
            }
         }
         ~iterator(){}
         std::string operator*() const {return currentLine;}
         iterator& operator++() {
            if (is_end) return *this;
            auto lineData = _file.value().get().readLine();
            // Check the validity flag rather than the string content
            if (!lineData.valid) {
               is_end = true;
               currentLine.clear();
            } else {
               currentLine = lineData.data; // Explicitly get the data field
            }
            lineNo++;
            return *this;
         }
         bool operator!=(const iterator& other) const {
            // Compare the EOF states, not the string contents
            return is_end != other.is_end;
         }
         size_t getCurrentLineNo(){return lineNo;}
      private:
         size_t lineNo = 0;
         bool is_end = false;
         std::string currentLine;
         std::optional<std::reference_wrapper<FileSystem::FileHandleReadOnly>> _file;
      };
      iterator begin() {
         auto it = iterator(std::ref(*this));
         return it;
      }
      iterator end() const { return {{}};}
      friend struct File;
   };

   struct FileHandleReadWrite : public FileHandleReadOnly {
      void write(){throw std::runtime_error("not implemented");/*todo*/}
   protected:
      FileHandleReadWrite(File& file): FileHandleReadOnly(file){}
      friend File;
   };

   struct DirectoryContents{
      DirectoryContents(Directory& dir);
      [[nodiscard]] std::vector<Path> sort(std::function<std::vector<Path>(std::set<Path>&)> sortFunc){return sortFunc(_contents);}
      [[nodiscard]] auto begin() const { return _contents.begin(); }
      [[nodiscard]] auto end() const { return _contents.end(); }
      [[nodiscard]] size_t size() const { return _contents.size(); }
      [[nodiscard]] bool empty() const { return _contents.empty(); }
      [[nodiscard]] bool contains(const Path& path) const { return _contents.contains(path); }

      template<typename Predicate>
      [[nodiscard]] std::vector<Path> filter(Predicate pred) const{
         std::vector<Path> result;
         auto filtered = _contents | std::views::filter(pred);
         std::ranges::copy(filtered, std::back_inserter(result));
         return result;
      }

      [[nodiscard]] std::vector<Path> files() const;
      [[nodiscard]] std::vector<Path> directories() const;
   private:
      std::set<Path> _contents;
   };

   struct Directory : public Path {
      using Path::operator=;
      using Path::overwrite;
      using Path::create;
      Directory(){_pathType = DIRECTORY;}
      Directory(const Path& other): Path(other){_pathType = DIRECTORY;}
      Directory(const std::string& other): Path(other){_pathType = DIRECTORY;}
      Directory(const char* other): Path(other){_pathType = DIRECTORY;}
      Directory(Directory& other) = default;
      Directory& operator=(const File& other) = delete;
      [[nodiscard]] File toFile() const = delete;
      operator FileHandleReadOnly() = delete;
      [[nodiscard]] std::expected<bool, FileHandleError> empty() const; //does the directory have any contents?
      //returns set of content paths, and a set of pairs of paths and the error codes they generated
      [[nodiscard]] std::pair<std::set<Path>, std::set<std::pair<Path, std::error_code>>> listContents() const;
      static void logfsError(Logger::Stream&& log, std::set<std::pair<Path, std::error_code>>& errors);
      bool createIfNotExist(bool createParent);
   };
}

namespace ReyEngine::string_tools{
   [[nodiscard]] std::vector<std::string> pathSplit(const std::string& s);
   [[nodiscard]] std::string pathJoin(const std::vector<std::string>& v); //join into an array-like list
   [[nodiscard]] std::string pathNormalize(const std::string& s); //combines pathSplit and pathJoin. (tries to) ensure that two path strings referring to the same file are the same string. Useful for hashes.
}