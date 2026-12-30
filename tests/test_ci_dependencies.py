"""Exercise the Windows runner environment without downloading SDL."""
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch


class RunnerEnvironment(unittest.TestCase):
    def test_static_sdl(self):
        with tempfile.TemporaryDirectory(prefix="SDL staging ") as temp:
            base = Path(temp)
            root = base / "studio-deps"
            config = root / "prefix/lib/cmake/SDL3"
            config.mkdir(parents=True)
            (config / "SDL3Config.cmake").touch()
            (root / "SDL3-3.4.16").mkdir()
            (root / "SDL3-3.4.16/LICENSE.txt").touch()
            (root / "SDL3-3.4.16.tar.gz").touch()
            dxc = base / "Windows Kits/10/bin/test/x64"
            dxc.mkdir(parents=True)
            (dxc / "dxc.exe").touch()
            env = {"RUNNER_TEMP": temp, "GITHUB_ENV": str(base / "env"), "GITHUB_PATH": str(base / "path"),
                   "ProgramFiles(x86)": temp}
            with patch.dict(os.environ, env), patch("subprocess.run") as run, patch("sys.platform", "win32"), patch("hashlib.sha256") as sha:
                sha.return_value.hexdigest.return_value = "7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68"
                runpy.run_path(str(Path(__file__).resolve().parents[1] / "tools/ci_dependencies.py"))
            lines = (base / "env").read_text(encoding="utf-8").splitlines()
            self.assertIn(f"SDL3_DIR={config}", lines)
            self.assertIn(f"CMAKE_PREFIX_PATH={root / 'prefix'}", lines)
            args = next(c.args[0] for c in run.call_args_list if "-S" in c.args[0])
            for option in ("-DSDL_STATIC=ON", "-DSDL_SHARED=OFF", "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded"):
                self.assertIn(option, args)


if __name__ == "__main__":
    unittest.main()
