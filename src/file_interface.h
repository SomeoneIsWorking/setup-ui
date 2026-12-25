// file_interface.h — the files RmlUi reads: the design's own, then the system's.
#pragma once

#include "document.h"

#include <RmlUi/Core/FileInterface.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace setup_ui {

// Serves the design's own files to RmlUi by their plain names and falls back to the real filesystem
// for anything else the library asks for (fonts, in particular).
class SetupFileInterface final : public Rml::FileInterface {
public:
  explicit SetupFileInterface(const Document &document) : document_(document) {
  }

  // RmlUi addresses open files with an integer handle; this table owns the
  // streams rather than casting stream pointers into handles.
  Rml::FileHandle Open(const Rml::String &path) override {
    const Rml::String leaf = leaf_name(path);
    std::unique_ptr<Base> stream;
    if (const std::string *bytes = document_.file(leaf)) {
      stream = std::make_unique<MemoryFile>(*bytes);
    } else {
      auto file = std::make_unique<FileFile>(std::ifstream(path, std::ios::binary));
      if (!file->file) {
        return 0;
      }
      stream = std::move(file);
    }
    files_.push_back(std::move(stream));
    return static_cast<Rml::FileHandle>(files_.size());
  }

  void Close(Rml::FileHandle file) override {
    if (file == 0 || file > files_.size()) {
      return;
    }
    files_[static_cast<std::size_t>(file - 1)].reset();
  }

  // RmlUi's own signature; the parameter order is fixed by the library.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  std::size_t Read(void *buffer, std::size_t size, Rml::FileHandle file) override {
    Base *stream = lookup(file);
    return stream != nullptr ? stream->Read(static_cast<char *>(buffer), size) : 0;
  }

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  bool Seek(Rml::FileHandle file, long offset, int origin) override {
    Base *stream = lookup(file);
    return stream != nullptr && stream->Seek(offset, origin);
  }

  std::size_t Tell(Rml::FileHandle file) override {
    const Base *stream = lookup(file);
    return stream != nullptr ? stream->Tell() : 0;
  }

private:
  struct Base {
    virtual ~Base() = default;
    virtual std::size_t Read(char *buffer, std::size_t size) = 0;
    virtual bool Seek(long offset, int origin) = 0;
    virtual std::size_t Tell() const = 0;
  };

  struct MemoryFile final : Base {
    explicit MemoryFile(std::string contents) : data(std::move(contents)) {
    }
    std::size_t Read(char *buffer, std::size_t size) override {
      const std::size_t available = data.size() - position;
      const std::size_t count = std::min(size, available);
      std::copy_n(data.data() + position, count, buffer);
      position += count;
      return count;
    }
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    bool Seek(long offset, int origin) override {
      long target = offset;
      if (origin == SEEK_CUR) {
        target = static_cast<long>(position) + offset;
      } else if (origin == SEEK_END) {
        target = static_cast<long>(data.size()) + offset;
      }
      if (target < 0 || static_cast<std::size_t>(target) > data.size()) {
        return false;
      }
      position = static_cast<std::size_t>(target);
      return true;
    }
    std::size_t Tell() const override {
      return position;
    }
    std::string data;
    std::size_t position = 0;
  };

  struct FileFile final : Base {
    explicit FileFile(std::ifstream stream) : file(std::move(stream)) {
    }
    std::ifstream file;
    std::size_t Read(char *buffer, std::size_t size) override {
      file.read(buffer, static_cast<std::streamsize>(size));
      return static_cast<std::size_t>(file.gcount());
    }
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    bool Seek(long offset, int origin) override {
      file.clear();
      file.seekg(offset, origin == SEEK_CUR   ? std::ios::cur
                         : origin == SEEK_END ? std::ios::end
                                              : std::ios::beg);
      return static_cast<bool>(file);
    }
    std::size_t Tell() const override {
      auto &mutable_file = const_cast<std::ifstream &>(file);
      return static_cast<std::size_t>(mutable_file.tellg());
    }
  };

  // The table of open streams: RmlUi's file handles are integers, so streams
  // are looked up rather than cast into handles.
  std::vector<std::unique_ptr<Base>> files_;
  const Document &document_;

  Base *lookup(Rml::FileHandle handle) const {
    if (handle == 0 || handle > files_.size()) {
      return nullptr;
    }
    return files_[static_cast<std::size_t>(handle - 1)].get();
  }

  static Rml::String leaf_name(const Rml::String &path) {
    const std::size_t separator = path.find_last_of("/\\");
    return separator == Rml::String::npos ? path : path.substr(separator + 1);
  }
};

} // namespace setup_ui
