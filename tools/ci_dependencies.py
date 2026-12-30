"""Prepare the platform toolchain on GitHub-hosted runners."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(os.environ["RUNNER_TEMP"]) / "studio-deps"
ROOT.mkdir(exist_ok=True)


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True)


def append(file, value):
    with open(os.environ[file], "a", encoding="utf-8") as stream:
        print(value, file=stream)


def sdl(archive, digest):
    url = f"https://github.com/libsdl-org/SDL/releases/download/release-3.4.16/{archive}"
    run("curl", "--fail", "--location", "--retry", "3", "-o", archive, url)
    if hashlib.sha256((ROOT / archive).read_bytes()).hexdigest() != digest:
        raise SystemExit("SDL archive digest mismatch")
    run("cmake", "-E", "tar", "xf", archive)


if sys.platform == "darwin":
    run("brew", "install", "sdl3")
elif sys.platform == "win32":
    sdl("SDL3-devel-3.4.16-VC.zip", "1a784cb2a5c64d56fe7a62090fe9d242d9865f235e4ea9678f1a6ba4e693e7de")
    config = next(p.parent for p in ROOT.rglob("*.cmake") if p.name.lower() in {"sdl3config.cmake", "sdl3-config.cmake"})
    append("GITHUB_ENV", f"SDL3_DIR={config}")
    append("GITHUB_ENV", f"CMAKE_PREFIX_PATH={config}")
else:
    run("sudo", "apt-get", "update", "-qq")
    run("sudo", "apt-get", "install", "-y", "libx11-dev", "libxext-dev", "libxrandr-dev",
        "libxcursor-dev", "libxi-dev", "libxfixes-dev", "libxss-dev", "libxtst-dev", "libxkbcommon-dev")
    sdl("SDL3-3.4.16.tar.gz", "7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68")
    run("cmake", "-S", "SDL3-3.4.16", "-B", "sdl", "-DCMAKE_BUILD_TYPE=Release", "-DSDL_TEST_LIBRARY=OFF",
        "-DSDL_WAYLAND=OFF", "-DSDL_STATIC=OFF", "-DCMAKE_INSTALL_PREFIX=" + str(ROOT / "prefix"))
    run("cmake", "--build", "sdl", "--target", "install", "--parallel", "3")
    append("GITHUB_ENV", f"CMAKE_PREFIX_PATH={ROOT}/prefix")
    append("GITHUB_ENV", f"LD_LIBRARY_PATH={ROOT}/prefix/lib")
