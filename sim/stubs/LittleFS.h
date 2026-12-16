// Host stand-in for LittleFS: files live in a directory on the PC.
// Like LittleFS, rename() replaces an existing destination; set
// simRenameReplaces = false to model a filesystem layer that refuses to.
#pragma once
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>
#include <string>
#include "Arduino.h"

extern std::string simFsRoot;
extern bool simRenameReplaces;

class File {
  struct Impl {
    FILE* f = nullptr;
    DIR* d = nullptr;
    std::string path, name;
    ~Impl() { if (f) fclose(f); if (d) closedir(d); }
  };
  std::shared_ptr<Impl> p_;

 public:
  File() {}
  File(const std::string& path, const char* mode) {
    struct stat st;
    bool exists = stat(path.c_str(), &st) == 0;
    auto p = std::make_shared<Impl>();
    p->path = path;
    p->name = path.substr(path.rfind('/') + 1);
    if (exists && S_ISDIR(st.st_mode)) p->d = opendir(path.c_str());
    else p->f = fopen(path.c_str(), mode[0] == 'w' ? "wb" : "rb");
    if (p->f || p->d) p_ = p;
  }
  explicit operator bool() const { return (bool)p_; }
  bool isDirectory() const { return p_ && p_->d; }
  const char* name() const { return p_->name.c_str(); }
  void close() { p_.reset(); }
  size_t size() const { struct stat st; fflush(p_->f); return stat(p_->path.c_str(), &st) == 0 ? st.st_size : 0; }
  int read(uint8_t* b, size_t n) { return (int)fread(b, 1, n, p_->f); }
  int read() { int c = fgetc(p_->f); return c == EOF ? -1 : c; }
  size_t readBytes(char* b, size_t n) { return fread(b, 1, n, p_->f); }
  size_t write(uint8_t c) { return fputc(c, p_->f) == EOF ? 0 : 1; }
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, p_->f); }
  File openNextFile() {
    while (dirent* e = readdir(p_->d)) {
      if (e->d_name[0] == '.') continue;
      return File(p_->path + "/" + e->d_name, "r");
    }
    return File();
  }
};

class LittleFSStub {
  std::string host(const String& p) { return simFsRoot + p.c_str(); }

 public:
  bool begin(bool) { return true; }
  bool exists(const String& p) { return access(host(p).c_str(), F_OK) == 0; }
  bool mkdir(const String& p) { return ::mkdir(host(p).c_str(), 0755) == 0; }
  bool remove(const String& p) { return ::unlink(host(p).c_str()) == 0; }
  bool rename(const String& a, const String& b) {
    if (!exists(a)) return false;
    if (!simRenameReplaces && exists(b)) return false;
    return ::rename(host(a).c_str(), host(b).c_str()) == 0;
  }
  File open(const String& p, const char* mode = "r") { return File(host(p), mode); }
  size_t totalBytes() { return 12451840; }
  size_t usedBytes();
};
extern LittleFSStub LittleFS;
