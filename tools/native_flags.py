"""Compiler flags shared by tools/build_zig.py, tools/build_trace.py and the
packaged launcher (runtime/cflags.txt). Changing them changes the launcher's
cache key, so every player rebuilds."""

TARGET = ["-target", "x86_64-windows-gnu"]
CFLAGS = TARGET + ["-O2", "-std=c11", "-fno-sanitize=undefined", "-w",
    # Same configuration as core/native/CMakeLists.txt and the browser core.
    "-DNESRECOMP_APU_OPERATION=1", "-DNESRECOMP_NATIVE_WAIT_LOOPS=1",
    "-DNESRECOMP_PPU_HLE=1", "-DNESRECOMP_PPU_NATIVE=1", "-D_CRT_SECURE_NO_WARNINGS"]


def identity(manifest):
    """The supported versions as -D flags for core/native/cartridge.c.

    SH_V<i>_ID, _NAME, _SOURCE, _PRG, _HEADER and _PATCH for each version in
    roms/manifest.json, with the hash of its IPS (_PATCH), plus the shared
    save id and NESRecomp revision. The C side reads up to SH_MAX_VERSIONS
    of them."""
    flags = [f'-DSH_SAVE_ID="{manifest["saveId"]}"',
             f'-DSH_NESRECOMP_REV="{manifest["nesrecomp"]}"', f'-DSH_VERSION_COUNT={len(manifest["versions"])}']
    for i, v in enumerate(manifest["versions"]):
        for name, key in [("ID", "id"), ("NAME", "name"), ("SOURCE", "sourcePrgSha256"),
                          ("PRG", "patchedPrgSha256"), ("HEADER", "runtimeHeader"),
                          ("PATCH", "patchSha256")]:
            flags.append(f'-DSH_V{i}_{name}="{v[key]}"')
    return flags
