"""Copy ../../mission-control into the firmware data directory.

Runs before every build/uploadfs so the LittleFS image always matches the
sources in mission-control/. The generated data/ directory is gitignored.
"""

import pathlib
import shutil

Import("env")  # noqa: F821 - provided by PlatformIO

project_dir = pathlib.Path(env["PROJECT_DIR"])  # noqa: F821
repo_root = project_dir.parents[1]
src = repo_root / "mission-control"
dst = project_dir / "data"

if not src.is_dir():
    raise SystemExit(f"[web] mission-control directory not found: {src}")

if dst.exists():
    shutil.rmtree(dst)
dst.mkdir(parents=True)

copied = 0
for path in src.rglob("*"):
    if not path.is_file() or path.name.startswith("."):
        continue
    target = dst / path.relative_to(src)
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(path, target)
    copied += 1

print(f"[web] copied {copied} files from mission-control to data/")
