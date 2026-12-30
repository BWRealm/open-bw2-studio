"""Public source checks must reject staged contents even when the working file is clean."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Boundary(unittest.TestCase):
    def setUp(self):
        sandbox = tempfile.TemporaryDirectory()
        self.addCleanup(sandbox.cleanup)
        self.cwd = Path(sandbox.name)
        self.git("init", "-q")
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@example.invalid")

    def git(self, *args):
        subprocess.run(["git", *args], cwd=self.cwd, check=True)

    def stage(self, name, data):
        path = self.cwd / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        self.git("add", "--", name)
        return path

    def check(self, result, *args):
        proc = subprocess.run([sys.executable, str(ROOT / "tools/check_tree.py"), *args],
                              cwd=self.cwd, capture_output=True, text=True)
        self.assertEqual(proc.returncode, result, proc.stdout + proc.stderr)

    def test_staged(self):
        self.stage("app/Main.cpp", b"int main() {}\n")
        self.check(0, "--staged")
        path = self.stage("app/Main.cpp", b"bad\0binary")
        path.write_text("int main() {}\n")
        self.check(1, "--staged")

    def test_history(self):
        self.stage("app/Main.cpp", b"int main() {}\n")
        self.stage("cmake/compat/sample.patch", b"diff --git a/foo b/foo\n")
        self.git("commit", "-qm", "Example")
        self.git("rm", "-q", "cmake/compat/sample.patch")
        self.git("commit", "-qm", "Remove")
        self.check(0)
        self.check(1, "--history")

    def test_disallowed(self):
        for name, data in (("src/shared/Model.h", b"// SDK implementation"),
                           ("app/example.cpp", b'#include "../../vendor/internal.h"'),
                           ("app/example.cpp", b'#include "Mesh.h"'),
                           ("src/editors/land/Panel.cpp", b"diff --git a/foo b/foo"),
                           (".github/workflows/studio.yml", b"run: echo ${{ secrets.TEST_KEY }}"),
                           ("cache/a.zip", b"zip"),
                           ("docs/media/fake.jpg", b"not an image"),
                           ("README.md", b"-----BEGIN PRIVATE KEY-----")):
            with self.subTest(name=name):
                self.stage(name, data)
                self.check(1, "--staged")
                self.git("rm", "-q", "-f", name)

    def test_no_automatic_private_download(self):
        source = (ROOT / "CMakeLists.txt").read_text()
        self.assertIn("find_package(OpenBW2StudioSDK 0.2.0 EXACT CONFIG REQUIRED", source)
        self.assertIn("NO_DEFAULT_PATH", source)
        self.assertNotIn("GIT_REPOSITORY", source)
        workflow = (ROOT / ".github/workflows/studio.yml").read_text()
        self.assertIn("contents: read", workflow)
        self.assertNotIn("secrets.", workflow)
        self.assertNotIn("pull_request_target", workflow)


if __name__ == "__main__":
    unittest.main()
