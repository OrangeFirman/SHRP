"""Compiler flags shared by tools/build_zig.py, tools/build_trace.py and the
packaged launcher (runtime/cflags.txt). Changing them changes the launcher's
cache key, so every player rebuilds."""

TARGET = ["-target", "x86_64-windows-gnu"]
CFLAGS = TARGET + ["-O2", "-std=c11", "-fno-sanitize=undefined", "-w",
    # Same configuration as core/native/CMakeLists.txt and the browser core.
    "-DNESRECOMP_APU_OPERATION=1", "-DNESRECOMP_NATIVE_WAIT_LOOPS=1",
    "-DNESRECOMP_PPU_HLE=1", "-DNESRECOMP_PPU_NATIVE=1", "-D_CRT_SECURE_NO_WARNINGS"]
