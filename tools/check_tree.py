"""Check Git objects, not working files. Review source provenance separately before publication."""
import argparse
from pathlib import PurePosixPath
import re
import subprocess
import sys

ROOTS = {
    ".clang-format", ".gitattributes", ".gitignore", ".github/pull_request_template.md", ".github/workflows/studio.yml",
    "AGENTS.md", "CMakeLists.txt", "LICENSE", "Makefile", "README.md", "lefthook.yml",
}
SOURCE = re.compile(r"(?:app|src/(?:editors|standalone)|tests|tools|cmake|docs)/[A-Za-z0-9_./-]+")
SUFFIXES = {".h", ".hpp", ".cpp", ".c", ".py", ".md", ".cmake", ".in"}
MEDIA = {f"docs/media/{name}.jpg" for name in ("land", "challenge", "models", "creatures")} | {"docs/media/studio-tour.gif"}


def git(*args):
    return subprocess.check_output(["git", *args])


def reason(path, data):
    name = PurePosixPath(path)
    if path in MEDIA:
        valid = (data.startswith(b"GIF89a") and data.endswith(b";")) if path.endswith(".gif") else (
            data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9"))
        return None if valid else "invalid preview"
    if path not in ROOTS and not (SOURCE.fullmatch(path) and (name.suffix in SUFFIXES or name.name == "CMakeLists.txt")):
        return "outside source allowlist"
    if b"\0" in data or len(data) > 512 * 1024:
        return "binary or oversized source"
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        return "invalid source encoding"
    if re.search(r"(?m)^diff --git |^-----BEGIN [A-Z ]*PRIVATE KEY-----|github_pat_[A-Za-z0-9_]{30,}|gh[pousr]_[A-Za-z0-9]{30,}", text):
        return "patch or credential material"
    if name.suffix in {".cpp", ".h", ".hpp", ".c"}:
        if re.search(r'(?m)^\s*#\s*include\s*["<](?:[/\\.]|[a-z]:|bw2/|engine/|white/|LH[A-Z]|VM[A-Z]|Mesh\.h|Terrain\.h)', text):
            return "non-frontend include"
        if re.search(r'\b(?:white|lhvm|lh3dlib|engine|terrain_engine)::', text):
            return "use the SDK interface"
    if path.startswith(".github/workflows/"):
        if re.search(r'secrets\b|pull_request_target|workflow_run|write-all|:\s*write\b|self-hosted|\bSDK_ROOT\b', text, re.I):
            return "privileged workflow"
    return None


def main():
    parser = argparse.ArgumentParser()
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--history", action="store_true", help="Check all commits reachable from HEAD")
    modes.add_argument("--staged", action="store_true", help="Check the exact contents of the Git index")
    args = parser.parse_args()
    trees = ["HEAD"]
    if args.history:
        trees = git("rev-list", "HEAD").decode().splitlines()
    if args.staged:
        trees = [git("write-tree").decode().strip()]
    seen, failures = set(), []
    for tree in trees:
        for record in git("ls-tree", "-rz", tree).split(b"\0"):
            if not record or record in seen:
                continue
            seen.add(record)
            meta, raw = record.split(b"\t", 1)
            mode, kind, blob = meta.decode().split()
            path = raw.decode("utf-8")
            if kind != "blob" or mode not in ("100644", "100755"):
                result = "symlink or external tree"
            else:
                result = reason(path, git("cat-file", "blob", blob))
            if result:
                failures.append(f"{tree[:10]} {path!r} ({result})")
    if failures:
        print("\n".join(failures), file=sys.stderr)
        return 1
    print(f"Checked {len(seen)} source entries in {len(trees)} tree(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
