"""Build and launch a standalone editor archive from a fresh staging directory."""
import hashlib
from pathlib import Path
import platform
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from windows_binary import check as check_windows


ROOT = Path(__file__).resolve().parents[1]


def package(executable, output, version, imgui_license, sdl_license):
    system = {"Darwin": "macOS", "Windows": "Windows", "Linux": "Linux"}[platform.system()]
    arch = {"ARM64": "arm64", "aarch64": "arm64", "AMD64": "x64", "x86_64": "x64"}.get(platform.machine(), platform.machine())
    name = f"StudioSource-{version}-{system}-{arch}"
    output = Path(output).resolve()
    output.mkdir(exist_ok=True, parents=True)
    app = Path(executable)
    with TemporaryDirectory(dir=output) as tmp:
        work = Path(tmp)
        stage = work / name
        licenses = stage / "licenses"
        licenses.mkdir(parents=True)
        for src in ("LICENSE", "README.md"):
            shutil.copy2(ROOT / src, stage)
        shutil.copy2(imgui_license, licenses / "imgui.txt")
        if system in ("Windows", "macOS"):
            shutil.copy2(sdl_license, licenses / "SDL3.txt")
        if system == "macOS":
            shutil.copytree(app, stage / app.name)
        else:
            shutil.copy2(app, stage)
        filename = name + ".zip"
        subprocess.run(["cmake", "-E", "tar", "cf", filename, "--format=zip", name], cwd=work, check=True)
        test = work / "extracted folder"
        test.mkdir()
        subprocess.run(["cmake", "-E", "tar", "xf", str(work / filename)], cwd=test, check=True)
        binary = test / name / app.name
        if system == "macOS":
            subprocess.run(["codesign", "--verify", "--deep", "--strict", binary], check=True)
            binary /= "Contents/MacOS/OpenBW2Studio"
        if system == "Windows":
            if any(p.suffix.lower() == ".dll" for p in test.rglob("*")):
                raise ValueError("Unexpected DLL in the source editor archive")
            check_windows(binary)
        subprocess.run([str(binary), "--self-test"], cwd=test, check=True, timeout=45)
        digest = hashlib.sha256((work / filename).read_bytes()).hexdigest()
        checksum = filename + ".sha256"
        (work / checksum).write_bytes(f"{digest}  {filename}\n".encode())
        for item in (filename, checksum):
            (work / item).replace(output / item)
        print(f"Verified {filename} ({digest})")


if __name__ == "__main__":
    package(*sys.argv[1:])
