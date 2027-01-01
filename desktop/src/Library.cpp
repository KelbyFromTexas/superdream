#include "Library.h"

#include <algorithm>
#include <cstring>

#include "Audio.h"
#include "Hash.h"

extern "C" {
#include "../../ios/Platform/Core/GameCore.h"
}

namespace fs = std::filesystem;

namespace {
const char *const formats[] = {"gb", "gbc", "gba"};
Session *owner = nullptr;

std::string extension(const files::Path &path) {
  auto ext = files::utf8(path.extension());
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return char(tolower(c)); });
  return ext.empty() ? ext : ext.substr(1);
}

bool supported(const std::string &ext) {
  return std::any_of(std::begin(formats), std::end(formats),
                     [&](const char *f) { return ext == f; });
}

std::string systemName(const std::string &ext) {
  return ext == "gba" ? "GBA" : ext == "gbc" ? "GBC" : "GB";
}

std::string identity(const files::Path &file) {
  auto bytes = files::read(file, 192, 33'554'432);
  if (!bytes) throw ImportError::unsupported();
  return sha1Hex(bytes->data(), bytes->size());
}

files::Path titleFile(const files::Path &file) {
  files::Path out = file;
  out += ".title";
  return out;
}
}  // namespace

Library::Library(files::Path dir) : directory(std::move(dir)) {
  std::error_code ec;
  fs::create_directories(games(), ec);
}

std::vector<Cartridge> Library::entries() const {
  std::vector<Cartridge> out;
  std::error_code ec;
  fs::create_directories(games(), ec);
  for (auto &entry : fs::directory_iterator(games(), ec)) {
    auto file = entry.path();
    auto ext = extension(file);
    auto key = files::utf8(file.stem());
    if (!supported(ext) || !files::isHex(key, 40)) continue;
    auto title = files::readText(titleFile(file), 1024).value_or(key.substr(0, 10));
    out.push_back({key, file, title, systemName(ext)});
  }
  std::sort(out.begin(), out.end(), [](const Cartridge &a, const Cartridge &b) {
    return a.title == b.title ? a.id < b.id : a.title < b.title;
  });
  return out;
}

Cartridge Library::add(const files::Path &source) {
  auto ext = extension(source);
  if (!supported(ext)) throw ImportError::unsupported();
  auto bytes = files::read(source, 192, 33'554'432);
  if (!bytes) throw ImportError::unsupported();
  // The core decides by content, so stage a private copy under its real name.
  auto temp = games() / files::fromUtf8("." + files::randomName() + "." + ext);
  if (!files::writeAtomic(temp, bytes->data(), bytes->size())) throw ImportError::unsupported();
  struct Cleanup {
    files::Path path;
    ~Cleanup() {
      std::error_code ec;
      fs::remove(path, ec);
    }
  } cleanup{temp};
  if (!gameRecognizes(files::utf8(temp).c_str())) throw ImportError::unsupported();
  auto key = sha1Hex(bytes->data(), bytes->size());
  for (auto &item : entries())
    if (item.id == key) return item;
  auto file = games() / files::fromUtf8(key + "." + ext);
  auto title = files::utf8(source.stem());
  files::writeAtomic(titleFile(file), title);
  std::error_code ec;
  fs::rename(temp, file, ec);
  if (ec) throw ImportError::unsupported();
  return {key, file, title, systemName(ext)};
}

void Library::rename(const Cartridge &item, const std::string &title) const {
  if (!title.empty()) files::writeAtomic(titleFile(item.file), title);
}

void Library::remove(const Cartridge &item) const {
  std::error_code ec;
  fs::remove(item.file, ec);
  fs::remove(titleFile(item.file), ec);
  discardResume(item);
}

bool Library::hasResume(const Cartridge &item) const {
  std::error_code ec;
  return fs::exists(directory / files::fromUtf8(item.id + "-v1.state"), ec);
}

void Library::discardResume(const Cartridge &item) const {
  std::error_code ec;
  fs::remove(directory / files::fromUtf8(item.id + "-v1.state"), ec);
}

std::unique_ptr<Session> Library::open(const Cartridge &item) const {
  if (identity(item.file) != item.id) throw ImportError::unsupported();
  return std::unique_ptr<Session>(new Session(item, directory));
}

Session::Session(const Cartridge &item, const files::Path &directory) {
  if (owner) throw ImportError::occupied();
  resume = directory / files::fromUtf8(item.id + "-v1.state");
  auto save = directory / files::fromUtf8(item.id + ".sav");
  audio::Gate quiet;
  size = size_t(gameBoot(files::utf8(item.file).c_str(), files::utf8(save).c_str()));
  if (!size) throw ImportError::unsupported();
  hz = gameRate();
  w = gameWidth();
  h = gameHeight();
  std::error_code ec;
  if (fs::exists(resume, ec)) {
    auto data = files::read(resume, 1, 64u << 20);
    if (!data || data->size() != size || !gameRestore(data->data(), data->size())) {
      // Keep the unreadable snapshot beside the save and start from the
      // battery save instead, rather than refusing to open the cartridge.
      auto aside = resume;
      aside += ".unreadable";
      fs::rename(resume, aside, ec);
      gameBoot(files::utf8(item.file).c_str(), files::utf8(save).c_str());
      note = "Could not resume where you left off. Started from your last in-game save.";
    }
  }
  open = true;
  owner = this;
}

Session::~Session() {
  try {
    close();
  } catch (...) {
  }
}

const uint32_t *Session::display() {
  // The driver's buffer is already packed at the cartridge width.
  return gameVideo();
}

void Session::step(int keys) {
  if (open) gameStep(keys);
}

void Session::save() {
  if (!open) return;
  std::vector<uint8_t> data(size);
  if (!gameSave(data.data()) || !files::writeAtomic(resume, data.data(), data.size()))
    throw ImportError::snapshot();
}

void Session::close() {
  if (!open) return;
  open = false;
  std::string failure;
  try {
    std::vector<uint8_t> data(size);
    if (!gameSave(data.data()) || !files::writeAtomic(resume, data.data(), data.size()))
      failure = "snapshot";
  } catch (...) {
    failure = "snapshot";
  }
  {
    audio::Gate quiet;
    gameClose();
  }
  owner = nullptr;
  if (!failure.empty()) throw ImportError::snapshot();
}
