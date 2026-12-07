"""Build the developer tracer (core/native/trace_tool.c) from the Zig build's objects.

Run tools/build_zig.py first. The tracer reuses its runtime and game objects,
except that upstream cyc_trace.c is recompiled with cyc_trace_instruction
renamed so the tracer can observe each instruction start. Not shipped.

    python tools/build_trace.py [--out build/zig]   the build_zig.py output folder to use
"""
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / (sys.argv[sys.argv.index("--out") + 1] if "--out" in sys.argv else "build/zig")
toolchain = json.loads((ROOT / "toolchain/zig.json").read_text())
ZIG = ROOT / "upstream/zig" / toolchain["directory"] / "zig.exe"
env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(OUT / "cache/global"), ZIG_LOCAL_CACHE_DIR=str(OUT / "cache/local"))
engine = ROOT / "upstream/nesrecomp"
cyc = engine / "runner/cyc"
shared = engine / "external/shared-cores"
sys.path.insert(0, str(ROOT / "tools"))
from native_flags import CFLAGS as flags  # noqa: E402
includes = [f"-I{p}" for p in [cyc, engine / "runner/include", shared / "recomp-mod-core/include",
                               shared / "recomp-persistence-core/include", ROOT / "core/native"]]
runtime = sorted((OUT / "obj/runtime").glob("*.o"))
if not runtime:
    sys.exit("Run tools/build_zig.py first.")
trace_dir = OUT / "obj/trace"
trace_dir.mkdir(parents=True, exist_ok=True)
subprocess.run([str(ZIG), "cc", *flags, *includes, "-Dcyc_trace_instruction=sh_trace_instruction_original",
                "-c", str(cyc / "cyc_trace.c"), "-o", str(trace_dir / "cyc_trace.o")], env=env, check=True)
subprocess.run([str(ZIG), "cc", *flags, *includes, "-c", str(ROOT / "core/native/trace_tool.c"),
                "-o", str(trace_dir / "trace_tool.o")], env=env, check=True)
skip = {"cyc_trace.o", "main.o", "core_test.o", "frontend_test.o", "actions_test.o", "layout_test.o"}
objs = [str(p) for p in runtime if p.name not in skip] + [str(trace_dir / "cyc_trace.o"), str(trace_dir / "trace_tool.o")]
objs += [str(p) for p in sorted((OUT / "obj/game").glob("*.o"))]
subprocess.run([str(ZIG), "cc", "-target", "x86_64-windows-gnu", "-O2", "-o", str(OUT / "sweet-home-trace.exe"), *objs, "-lshell32"],
               env=env, check=True)
print("Built", OUT / "sweet-home-trace.exe")
