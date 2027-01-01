// Headless checks for the parts that need no window: digests, the library,
// a running cartridge, resume snapshots and graphics pack installs.
// Run through `python desktop/setup.py check`, which prepares the inputs.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "../src/Content.h"
#include "../src/Hash.h"
#include "../src/Library.h"

namespace fs = std::filesystem;

namespace {
int failures = 0;

void expect(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) failures++;
}

bool refuses(const std::function<void()> &action) {
  try {
    action();
  } catch (const std::exception &) {
    return true;
  }
  return false;
}

// Sunseed marks the bee with five pure yellow pixels. Their mean column is
// enough to tell that the cartridge ran and answered the pad.
bool beeColumn(Session &session, double &column) {
  const uint32_t *rgb = session.display();
  int count = 0, sum = 0;
  for (int y = 0; y < session.height(); y++)
    for (int x = 0; x < session.width(); x++)
      if ((rgb[y * session.width() + x] & 0xffff) == 0xffff) sum += x, count++;
  column = count ? double(sum) / count : 0;
  return count == 5;
}

std::vector<uint8_t> bytes(const files::Path &file) {
  return files::read(file, 0, 1u << 30).value_or(std::vector<uint8_t>{});
}

void digests() {
  expect(sha1Hex("abc", 3) == "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1 of abc");
  expect(sha256Hex("abc", 3) ==
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
         "SHA-256 of abc");
  std::string long1(1000, 'a');
  Sha256 streamed;
  for (int i = 0; i < 1000; i++) streamed.update(long1.data(), long1.size());
  expect(streamed.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
         "SHA-256 of a million letters, streamed");
}

void cartridge(const files::Path &inputs, const files::Path &root) {
  const std::string revision = "a3a4f2622911c92a6205336ffcbb578005060fe7";
  Library library(root);
  expect(refuses([&] { library.add(inputs / "not-a-game.gba"); }), "a file that is no cartridge is refused");
  auto game = library.add(inputs / "Sunseed.gba");
  expect(game.id == revision && game.system == "GBA", "Sunseed is recognised by its revision");
  expect(library.add(inputs / "Sunseed.gba").id == game.id && library.entries().size() == 1,
         "adding it twice keeps one copy");

  double start = 0, moved = 0, resumed = 0;
  {
    auto session = library.open(game);
    expect(session->width() == 240 && session->height() == 160, "the picture is 240 by 160");
    expect(session->rate() > 59 && session->rate() < 61, "the cartridge runs near 59.73 Hz");
    expect(refuses([&] { library.open(game); }), "a second session is refused while one is open");
    for (int i = 0; i < 30; i++) session->step(0);
    expect(beeColumn(*session, start), "the bee's five marker pixels are on screen");
    for (int i = 0; i < 20; i++) session->step(16);
    expect(beeColumn(*session, moved) && moved > start + 10, "holding Right moves the bee right");
    session->close();
  }
  expect(library.hasResume(game), "closing writes a resume snapshot");
  {
    auto session = library.open(game);
    session->step(0);
    expect(session->warning().empty() && beeColumn(*session, resumed) && resumed > start + 10,
           "reopening resumes where the bee was");
    session->close();
  }
  library.discardResume(game);
  {
    auto session = library.open(game);
    for (int i = 0; i < 30; i++) session->step(0);
    double fresh = 0;
    expect(beeColumn(*session, fresh) && fresh < start + 1, "starting over puts the bee back");
    session->close();
  }
}

void graphics(const files::Path &inputs, const files::Path &root, bool compact) {
  const std::string revision = "a3a4f2622911c92a6205336ffcbb578005060fe7";
  auto hasColors = [](const files::Path &folder) {
    if (!fs::exists(folder / "flowers.json")) throw std::runtime_error("missing");
  };
  PackStore store(root, revision);
  expect(!store.state() && !store.content(), "nothing is installed at first");
  expect(refuses([&] { store.install(inputs / "colors.prismpack", hasColors); }),
         "a personal pack needs its base first");
  auto base = store.install(inputs / "Garden.prismpack", hasColors);
  auto colors = bytes(inputs / "flowers.json");
  expect(!base.overlay && base.generation == sha256Hex(colors.data(), colors.size()),
         "the base installs under its generation");
  expect(store.content() && bytes(*store.content() / "flowers.json") == colors,
         "its file is the one that was packed");
  expect(refuses([&] { store.install(inputs / "damaged.prismpack", hasColors); }) &&
             store.state()->generation == base.generation,
         "a damaged pack is refused and the installation is untouched");
  expect(refuses([&] { store.install(inputs / "Garden.prismpack", [](const files::Path &) {
           throw std::runtime_error("no");
         }); }),
         "a pack the title rejects is refused");
  auto layer = store.install(inputs / "colors.prismpack", hasColors);
  expect(layer.overlay && layer.base == base.generation && layer.generation != base.generation,
         "the personal pack makes a new generation on that base");
  store.setDisabled(true);
  expect(!store.content() && store.state()->disabled, "Use Classic hides the graphics");
  store.setDisabled(false);
  store.removeOverlay();
  expect(store.state()->generation == base.generation, "removing the personal pack restores the base");
  store.removeAll();
  expect(!store.state(), "removing the graphics leaves nothing active");

  if (!compact) {
    printf("skip  compact packs (Python needs brotli and numpy to build the input)\n");
    return;
  }
  const std::string other = "00000000000000000000000000000000000000a1";
  for (const char *archive : {"scene.prismpack", "scene.dreampack"}) {
    PackStore scene(root, other);
    scene.removeAll();
    scene.install(inputs / archive, nullptr);
    auto folder = scene.content();
    bool same = folder && bytes(*folder / "world" / "scene.bin") == bytes(inputs / "scene" / "world" / "scene.bin") &&
                bytes(*folder / "world" / "notes.json") == bytes(inputs / "scene" / "world" / "notes.json");
    expect(same, strstr(archive, "dream") ? "a compact pack expands to the original files"
                                           : "the same pack installs from its plain form");
  }
}
}  // namespace

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: checks INPUTS SCRATCH [--compact]\n");
    return 2;
  }
  auto inputs = files::fromUtf8(argv[1]), scratch = files::fromUtf8(argv[2]);
  bool compact = argc > 3 && !strcmp(argv[3], "--compact");
  std::error_code ec;
  fs::remove_all(scratch, ec);
  fs::create_directories(scratch, ec);
  try {
    digests();
    cartridge(inputs, scratch / "library");
    graphics(inputs, scratch / "graphics", compact);
  } catch (const std::exception &error) {
    printf("FAIL  stopped early: %s\n", error.what());
    failures++;
  }
  printf(failures ? "\n%d check(s) failed\n" : "\nall checks passed\n", failures);
  return failures ? 1 : 0;
}
