"""Build the Phase 0 native executable on Windows and time each part.

Uses the generated C already in core/generated/ (tools/build.py produces it
from the user's ROM and IPS). Pass --generate to regenerate it first.

    python tools/build_native.py [--generate] [--build-dir build/native]
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
parser = argparse.ArgumentParser()
parser.add_argument("--generate", action="store_true", help="regenerate core/generated first")
parser.add_argument("--build-dir", default="build/native")
parser.add_argument("--clean", action="store_true", help="delete the build directory first")
args = parser.parse_args()
BUILD = Path(args.build_dir).resolve()


def vs_tool(name):
    for base in ["ProgramFiles(x86)", "ProgramFiles"]:
        for path in Path(os.environ[base], "Microsoft Visual Studio").glob("**/" + name + ".exe"):
            if "Microsoft/CMake/" in path.as_posix():
                return str(path)
    return shutil.which(name) or sys.exit("Install Visual Studio C++ Build Tools with CMake.")


def timed(label, *cmd, **kw):
    start = time.perf_counter()
    subprocess.run([str(c) for c in cmd], check=True, **kw)
    seconds = time.perf_counter() - start
    print(f"[time] {label}: {seconds:.1f} s", flush=True)
    return round(seconds, 1)


cmake = vs_tool("cmake")
timings = {}
if args.generate:
    timings["generate"] = timed("generate C", sys.executable, "tools/generate.py")
if args.clean and BUILD.exists():
    shutil.rmtree(BUILD)
timings["configure"] = timed("configure", cmake, "-S", "core/native", "-B", BUILD,
                             "-G", "Visual Studio 17 2022", "-A", "x64")
build = [cmake, "--build", BUILD, "--config", "Release", "--parallel", str(os.cpu_count() or 8)]
timings["runtime"] = timed("runtime (shipped part)", *build, "--target", "sh_runtime")
timings["game"] = timed("generated game C (local part)", *build, "--target", "sh_game")
timings["link"] = timed("host and link", *build, "--target", "sweet-home")
timed("core test", *build, "--target", "sweet-home-test")
timed("front-end test", *build, "--target", "sweet-home-frontend-test")
timed("direct-action test", *build, "--target", "sweet-home-actions-test")
timed("layout test", *build, "--target", "sweet-home-layout-test")
exe = BUILD / "Release/sweet-home.exe"
sizes = {
    "generated_c_bytes": sum(p.stat().st_size for p in (ROOT / "core/generated").glob("sweet_home_cyc*.c")),
    "game_lib_bytes": (BUILD / "Release/sh_game.lib").stat().st_size,
    "runtime_lib_bytes": (BUILD / "Release/sh_runtime.lib").stat().st_size,
    "exe_bytes": exe.stat().st_size,
}
report = {"timings_s": timings, "sizes": sizes, "cpus": os.cpu_count()}
(BUILD / "build-report.json").write_text(json.dumps(report, indent=2))
print(json.dumps(report, indent=2))
print("Built", exe)
