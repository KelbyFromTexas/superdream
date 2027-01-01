"""Fetch the pinned dependencies, build the emulator core and the desktop console."""

import argparse
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path

# Keep the path as it was typed. A short junction or drive letter to a deep
# checkout must stay short, since Windows limits a path to 260 characters.
ROOT = Path(os.path.abspath(__file__)).parents[1]
LOCAL = ROOT / ".local"
WORK = LOCAL / "desktop"
DEPS = WORK / "deps"
WINDOWS = platform.system() == "Windows"

# The emulator archive and digest match ios/Tools/mgba.sh, so both hosts
# build the same core from the same download.
SOURCE = WORK / "mgba-0.10.5"
MGBA = (
    "https://codeload.github.com/mgba-emu/mgba/tar.gz/refs/tags/0.10.5",
    "91d6fbd32abcbdf030d58d3f562de25ebbc9d56040d513ff8e5c19bee9dacf14",
)
IMGUI = (
    "https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.93.1",
    "ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af",
)
JSON = (
    "https://github.com/nlohmann/json/releases/download/v3.12.0/json.hpp",
    "aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63",
)
# Windows only. Other systems use the SDL3 their package manager provides.
SDL = (
    "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/"
    "SDL3-devel-3.4.22-mingw.tar.gz",
    "ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0",
)


def fetch(pin, target):
    url, digest = pin
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        print(f"Downloading {url}")
        part = target.with_name(target.name + ".part")
        with urllib.request.urlopen(url) as source, part.open("wb") as out:
            shutil.copyfileobj(source, out)
        part.replace(target)
    found = hashlib.sha256(target.read_bytes()).hexdigest()
    if found != digest:
        target.unlink()
        sys.exit(f"{target.name} does not match its pinned SHA-256. Nothing was unpacked.")
    return target


def unpack(archive, folder, inner, skip=()):
    """Extract one top-level directory of a verified archive as `folder`."""
    if folder.exists():
        return
    with tempfile.TemporaryDirectory(dir=folder.parent) as scratch:
        with tarfile.open(archive) as tar:
            wanted = [m for m in tar.getmembers()
                      if not any(m.name.startswith(f"{inner}/{part}/") for part in skip)]
            tar.extractall(scratch, members=wanted, filter="data")
        (Path(scratch) / inner).replace(folder)


def run(*command, **options):
    print(" ".join(str(part) for part in command))
    subprocess.run([str(part) for part in command], check=True, **options)


def tools():
    for tool in ("cmake",):
        if not shutil.which(tool):
            sys.exit(f"Missing {tool}. See desktop/README.md.")
    cc = os.environ.get("CC") or next((c for c in ("clang", "gcc", "cc") if shutil.which(c)), None)
    cxx = os.environ.get("CXX") or next(
        (c for c in ("clang++", "g++", "c++") if shutil.which(c)), None
    )
    if not cc or not cxx:
        sys.exit("Missing a C and C++ compiler. See desktop/README.md.")
    if shutil.which("ninja"):
        generator = "Ninja"
    else:
        generator = "MinGW Makefiles" if WINDOWS else "Unix Makefiles"
    return cc, cxx, generator


def dependencies():
    LOCAL.mkdir(exist_ok=True)
    DEPS.mkdir(parents=True, exist_ok=True)
    # The recorded test footage is not part of the library and nests deeply.
    unpack(fetch(MGBA, LOCAL / "core.tgz"), SOURCE, "mgba-0.10.5", skip=("cinema",))
    unpack(fetch(IMGUI, DEPS / "imgui-1.93.1.tar.gz"), DEPS / "imgui", "imgui-1.93.1")
    fetch(JSON, DEPS / "json" / "nlohmann" / "json.hpp")
    if WINDOWS:
        unpack(fetch(SDL, DEPS / "SDL3-devel-3.4.22-mingw.tar.gz"), DEPS / "SDL3", "SDL3-3.4.22")


def core(cc, cxx, generator):
    """The same static library the iOS build links, compiled for this computer."""
    out = WORK / "mgba"
    run(
        "cmake", "-S", SOURCE, "-B", out, "-G", generator,
        "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", f"-DCMAKE_C_COMPILER={cc}",
        f"-DCMAKE_CXX_COMPILER={cxx}", "-DLIBMGBA_ONLY=ON", "-DBUILD_STATIC=ON",
        "-DBUILD_SHARED=OFF", "-DCMAKE_BUILD_TYPE=Release", "-Wno-dev",
    )
    run("cmake", "--build", out, "--target", "mgba", "--parallel")
    # The driver must see the core's headers exactly as the core was compiled.
    for listing, prefix in ((out / "build.ninja", "DEFINES = "),
                            (out / "CMakeFiles/mgba.dir/flags.make", "C_DEFINES = ")):
        if listing.exists():
            for line in listing.read_text(encoding="utf-8", errors="replace").splitlines():
                if line.strip().startswith(prefix):
                    defines = line.strip()[len(prefix):]
                    (out / "defines.rsp").write_text(defines + "\n", encoding="utf-8")
                    return out, defines
    sys.exit("Could not read the core's compile definitions.")


def console(cc, cxx, generator, mgba, defines, args):
    out = WORK / "build"
    command = [
        "cmake", "-S", ROOT / "desktop", "-B", out, "-G", generator,
        f"-DCMAKE_C_COMPILER={cc}", f"-DCMAKE_CXX_COMPILER={cxx}", "-DCMAKE_BUILD_TYPE=Release",
        f"-DDEPS={DEPS.as_posix()}", f"-DMGBA_SOURCE={SOURCE.as_posix()}",
        f"-DMGBA_BUILD={mgba.as_posix()}", f"-DMGBA_DEFINES={defines}",
        f"-DINDEPENDENT={'ON' if args.independent else 'OFF'}",
    ]
    if args.name:
        command.append(f"-DAPP_NAME={args.name}")
    if WINDOWS:
        command.append(f"-DCMAKE_PREFIX_PATH={(DEPS / 'SDL3' / 'x86_64-w64-mingw32').as_posix()}")
    run(*command)
    run("cmake", "--build", out, "--parallel")
    name = args.name or ("Console" if args.independent else "superdream")
    print(f"\nBuilt {out / (name + ('.exe' if WINDOWS else ''))}")


def sample():
    """The Sunseed cartridge and its Garden graphics pack, as ./setup sample makes them."""
    fixture = ROOT / "ios/Packages/Grove/fixture.py"
    if not fixture.exists():
        sys.exit("The sample needs the example package.")
    out = WORK / "sample"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    # Work in the system's temporary folder: the fixture nests deeply, and a
    # Windows path can only be 260 characters long.
    with tempfile.TemporaryDirectory() as scratch:
        game = Path(scratch) / "game"
        rev = subprocess.run(
            [sys.executable, "-B", fixture, game], check=True, capture_output=True, text=True
        ).stdout.strip()
        data = game / "Library" / "Application Support"
        generation = next((data / "Packs" / rev / "generations").iterdir())
        pack = Path(scratch) / "Garden.prismpack"
        subprocess.run(
            [sys.executable, "-B", ROOT / "ios/Tools/prism_pack.py", "base", generation, pack,
             "--revision", rev, "--rights", ROOT / "ios/Packages/Grove/rights.json"],
            check=True, capture_output=True,
        )
        shutil.copy(data / "Games" / f"{rev}.gba", out / "Sunseed.gba")
        shutil.copy(pack, out / "Garden.prismpack")
        shutil.copy(ROOT / "ios/Packages/Grove/LICENSE", out / "LICENSE")
    print(out / "Sunseed.gba")
    print(out / "Garden.prismpack")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("target", nargs="?", default="build", choices=("build", "sample"))
    p.add_argument("--independent", action="store_true",
                   help="use the neutral name, as TRADEMARKS.md asks of forks")
    p.add_argument("--name", help="your own window title and data folder name")
    args = p.parse_args()
    if args.target == "sample":
        return sample()
    cc, cxx, generator = tools()
    dependencies()
    mgba, defines = core(cc, cxx, generator)
    console(cc, cxx, generator, mgba, defines, args)


if __name__ == "__main__":
    main()
