"""Build the native executable with the bundled Zig toolchain, without CMake.

This is the build a player's machine would run. It needs only zig.exe:
no Visual Studio, CMake, Python packages or Git. (The launcher will do the
same steps natively; this script exists to measure and test them.)

    python tools/build_zig.py [--clean] [--out build/zig] [--runtime-only]

--runtime-only builds just what a release ships (runtime, host object,
generator) and needs no ROM: CI and release packaging use it.

Parts:
  runtime  sh_runtime.a, everything not derived from the game (shipped prebuilt)
  game     one object per generated C file (compiled on the player's machine)
  crt      Zig's MinGW-w64 C runtime, built once into the cache
  link     sweet-home.exe against SDL2
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
toolchain = json.loads((ROOT / "toolchain/zig.json").read_text())
ZIG = ROOT / "upstream/zig" / toolchain["directory"] / "zig.exe"
parser = argparse.ArgumentParser()
parser.add_argument("--out", default="build/zig")
parser.add_argument("--clean", action="store_true", help="delete outputs and the Zig cache first")
parser.add_argument("--jobs", type=int, default=os.cpu_count() or 8)
parser.add_argument("--runtime-only", action="store_true", help="only the shipped parts; no ROM needed")
args = parser.parse_args()
OUT = (ROOT / args.out).resolve()
if not ZIG.exists():
    sys.exit(f"Missing {ZIG}. Download and verify Zig {toolchain['version']} (see toolchain/zig.json).")
if args.clean and OUT.exists():
    shutil.rmtree(OUT)
(OUT / "obj/runtime").mkdir(parents=True, exist_ok=True)
(OUT / "obj/game").mkdir(parents=True, exist_ok=True)
# A private cache keeps timings honest and leaves the user's Zig cache alone.
env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(OUT / "cache/global"), ZIG_LOCAL_CACHE_DIR=str(OUT / "cache/local"))

engine = ROOT / "upstream/nesrecomp"
cyc = engine / "runner/cyc"
shared = engine / "external/shared-cores"
sdl = engine / "runner/external/SDL2"
manifest = json.loads((ROOT / "roms/manifest.json").read_text())

sys.path.insert(0, str(ROOT / "tools"))
from native_flags import TARGET, CFLAGS  # noqa: E402
INCLUDES = [f"-I{p}" for p in [cyc, engine / "runner/include", shared / "recomp-mod-core/include",
                               shared / "recomp-persistence-core/include", ROOT / "core/native", sdl / "include"]]
IDENTITY = [f'-D{name}="{manifest[key]}"' for name, key in [
    ("SH_SOURCE_PRG_SHA256", "sourcePrgSha256"), ("SH_PATCH_SHA256", "patchSha256"),
    ("SH_PRG_SHA256", "patchedPrgSha256"), ("SH_RUNTIME_HEADER", "runtimeHeader"), ("SH_NESRECOMP_REV", "nesrecomp")]]

machine = ["cpu6502", "cpu6502_interp", "hw_machine", "hw_mapper", "hw_fds", "hw_fds_audio", "hw_fds_hle",
           "hw_ppu", "hw_apu", "hw_palette", "cyc_trace", "cyc_ring", "cyc_cheat", "cyc_run", "cyc_ramview",
           "cyc_hooks", "cyc_mod", "cyc_state"]
runtime_sources = [cyc / f"{u}.c" for u in machine] + [
    engine / "runner/src/mod_function_hooks.c", engine / "runner/src/mod_savestate.c",
    shared / "recomp-mod-core/src/rmod_sha256.c", shared / "recomp-persistence-core/src/atomic_file.c",
    cyc / "vendor/emu2413/emu2413.c", ROOT / "core/hooks/native_bus.c",
    ROOT / "core/native/machine.c", ROOT / "core/native/cartridge.c", ROOT / "core/native/persist.c",
    ROOT / "core/native/utf8_path.c"] + sorted((ROOT / "frontend").glob("*.c")) + sorted((ROOT / "frontend/layout").glob("*.c"))
# Program entry points stay out of the archive.
host_sources = [ROOT / "core/native/main.c", ROOT / "core/native/core_test.c", ROOT / "core/native/frontend_test.c", ROOT / "core/native/actions_test.c", ROOT / "core/native/layout_test.c"]


def compile_one(source, obj, extra):
    cmd = [str(ZIG), "cc", *CFLAGS, *INCLUDES, *extra, "-c", str(source), "-o", str(obj)]
    run = subprocess.run(cmd, env=env, capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f"{source.name}:\n{run.stderr}")
    return obj


def compile_all(sources, folder, extra_for):
    objs = []
    with ThreadPoolExecutor(args.jobs) as pool:
        futures = [pool.submit(compile_one, s, OUT / "obj" / folder / (s.stem + ".o"), extra_for(s)) for s in sources]
        for f in futures:
            objs.append(f.result())
    return objs


def timed(label, fn):
    start = time.perf_counter()
    result = fn()
    seconds = round(time.perf_counter() - start, 1)
    print(f"[time] {label}: {seconds} s", flush=True)
    timings[label] = seconds
    return result


timings = {}


def warm_c_runtime():
    # Zig builds its MinGW-w64 C runtime into the cache on the first link
    # (about 65 s, 72 MB on the reference machine). It contains no game code,
    # so a release can ship it prebuilt or build it at install time.
    probe = OUT / "obj/crt-probe.c"
    probe.write_text("int main(void){return 0;}\n")
    subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(OUT / "obj/crt-probe.exe"), str(probe)],
                   env=env, check=True)


timed("C runtime (one-time, cacheable)", warm_c_runtime)
# The generator ships too: a static MinGW build needs no Visual C++ runtime.
recompiler = engine / "recompiler/src"
(OUT / "recompiler").mkdir(exist_ok=True)
timed("generator (shipped)", lambda: subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-std=c11", "-fno-sanitize=undefined", "-w",
    f"-I{recompiler}", "-o", str(OUT / "recompiler/NESRecomp.exe"), *[str(recompiler / f"{n}.c") for n in [
    "main_nes", "rom_parser", "cpu6502_decoder", "function_finder", "code_generator", "cyc_codegen",
    "function_dedup", "annotations", "symbol_table", "game_config", "coverage", "toml"]]], env=env, check=True))
# On a fresh checkout core/generated is empty: generate it with the generator just built.
if not args.runtime_only and not list((ROOT / "core/generated").glob("sweet_home_cyc*.c")):
    timed("generate C (local part)", lambda: subprocess.run([sys.executable, str(ROOT / "tools/generate.py")],
        env=dict(os.environ, SH_RECOMPILER=str(OUT / "recompiler/NESRecomp.exe")), check=True))
game_sources = sorted((ROOT / "core/generated").glob("sweet_home_cyc*.c"))
if not game_sources and not args.runtime_only:
    sys.exit("No generated C in core/generated.")
# The copier mirroring hook takes hw_write's name (see core/hooks/native_bus.c).
runtime_objs = timed("runtime (shipped part)", lambda: compile_all(runtime_sources, "runtime",
    lambda s: (["-Dhw_write=sh_hw_write_original"] if s.name == "hw_machine.c" else []) + IDENTITY))
runtime_lib = OUT / "sh_runtime.a"
runtime_lib.unlink(missing_ok=True)
timed("runtime archive", lambda: subprocess.run([str(ZIG), "ar", "rcs", str(runtime_lib), *map(str, runtime_objs)],
                                                env=env, check=True))
host_objs = compile_all(host_sources, "runtime", lambda s: [])
if args.runtime_only:
    print(json.dumps({"zig": toolchain["version"], "timings_s": timings}, indent=2))
    print("Built the shipped parts in", OUT)
    sys.exit(0)
game_objs = timed("generated game C (local part)", lambda: compile_all(game_sources, "game", lambda s: []))
exe = OUT / "sweet-home.exe"
timed("link", lambda: subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(exe), str(host_objs[0]),
    *map(str, game_objs), str(runtime_lib), str(sdl / "lib/x64/SDL2.lib"), str(ROOT / "launcher/game.rc"), "-lshell32"], env=env, check=True))
subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(OUT / "sweet-home-test.exe"), str(host_objs[1]),
    *map(str, game_objs), str(runtime_lib), "-lshell32"], env=env, check=True)
subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(OUT / "sweet-home-frontend-test.exe"), str(host_objs[2]),
    *map(str, game_objs), str(runtime_lib), "-lshell32"], env=env, check=True)
subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(OUT / "sweet-home-actions-test.exe"), str(host_objs[3]),
    *map(str, game_objs), str(runtime_lib), "-lshell32"], env=env, check=True)
subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-o", str(OUT / "sweet-home-layout-test.exe"), str(host_objs[4]),
    *map(str, game_objs), str(runtime_lib), "-lshell32"], env=env, check=True)
shutil.copyfile(sdl / "lib/x64/SDL2.dll", OUT / "SDL2.dll")
report = {"zig": toolchain["version"], "jobs": args.jobs, "timings_s": timings, "sizes": {
    "runtime_lib_bytes": runtime_lib.stat().st_size,
    "game_obj_bytes": sum(o.stat().st_size for o in game_objs),
    "exe_bytes": exe.stat().st_size}}
(OUT / "build-report.json").write_text(json.dumps(report, indent=2))
print(json.dumps(report, indent=2))
print("Built", exe)
