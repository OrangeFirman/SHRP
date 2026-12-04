cmake_minimum_required(VERSION 3.20)
project(SweetHomeNative C)
# Native Windows build (Phase 0). Configure through tools/build_native.py.
#   sh_runtime  everything we wrote or that is not derived from the game: the
#               NESRecomp machine, our hooks, cartridge checks and the host.
#               This is the part a release would prebuild and ship.
#   sh_game     the generated C, compiled on the user's machine.
set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(engine "${root}/upstream/nesrecomp")
set(NESRECOMP_CYC_DIR "${engine}/runner/cyc")
include("${NESRECOMP_CYC_DIR}/ppu_implementation.cmake")
set(shared "${engine}/external/shared-cores")
set(CMAKE_C_STANDARD 11)
add_compile_definitions(NESRECOMP_APU_OPERATION=1 NESRECOMP_NATIVE_WAIT_LOOPS=1 _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    add_compile_options(/utf-8 /O2)
endif()

set(SH_GENERATED_DIR "${root}/core/generated" CACHE PATH "Directory holding sweet_home_cyc*.c")
file(GLOB translated CONFIGURE_DEPENDS "${SH_GENERATED_DIR}/sweet_home_cyc*.c")
if(NOT translated)
    message(FATAL_ERROR "Generate the patched game's C sources first.")
endif()

file(READ "${root}/roms/manifest.json" manifest)
# The same defines as tools/native_flags.py identity().
foreach(pair "SH_PATCH_SHA256;patchSha256" "SH_SAVE_ID;saveId" "SH_NESRECOMP_REV;nesrecomp")
    list(GET pair 0 name)
    list(GET pair 1 key)
    string(JSON value GET "${manifest}" ${key})
    list(APPEND identity "${name}=\"${value}\"")
endforeach()
string(JSON version_count LENGTH "${manifest}" versions)
list(APPEND identity "SH_VERSION_COUNT=${version_count}")
math(EXPR last_version "${version_count} - 1")
foreach(i RANGE ${last_version})
    foreach(pair "ID;id" "NAME;name" "SOURCE;sourcePrgSha256" "PRG;patchedPrgSha256" "HEADER;runtimeHeader")
        list(GET pair 0 name)
        list(GET pair 1 key)
        string(JSON value GET "${manifest}" versions ${i} ${key})
        list(APPEND identity "SH_V${i}_${name}=\"${value}\"")
    endforeach()
endforeach()

# Same machine units as the browser core (core/CMakeLists.txt).
set(machine cpu6502 cpu6502_interp hw_machine hw_mapper hw_fds hw_fds_audio
    hw_fds_hle hw_ppu hw_apu hw_palette cyc_trace cyc_ring cyc_cheat cyc_run cyc_ramview cyc_hooks cyc_mod cyc_state)
set(machine_sources)
foreach(unit IN LISTS machine)
    list(APPEND machine_sources "${NESRECOMP_CYC_DIR}/${unit}.c")
endforeach()
# The copier mirroring hook (core/hooks/native_bus.c) takes the hw_write name.
set_source_files_properties("${NESRECOMP_CYC_DIR}/hw_machine.c" PROPERTIES
    COMPILE_DEFINITIONS "hw_write=sh_hw_write_original")
set(includes "${NESRECOMP_CYC_DIR}" "${engine}/runner/include" "${shared}/recomp-mod-core/include"
    "${shared}/recomp-persistence-core/include" "${CMAKE_CURRENT_SOURCE_DIR}")

# The front end (input, in-game menu, settings, slots, prompts) is ours too.
file(GLOB frontend_sources CONFIGURE_DEPENDS "${root}/frontend/*.c" "${root}/frontend/layout/*.c")
add_library(sh_runtime STATIC ${machine_sources}
    "${engine}/runner/src/mod_function_hooks.c" "${engine}/runner/src/mod_savestate.c"
    "${shared}/recomp-mod-core/src/rmod_sha256.c" "${shared}/recomp-persistence-core/src/atomic_file.c"
    "${NESRECOMP_CYC_DIR}/vendor/emu2413/emu2413.c"
    "${root}/core/hooks/native_bus.c" machine.c cartridge.c persist.c utf8_path.c ${frontend_sources})
target_include_directories(sh_runtime PUBLIC ${includes})
target_compile_definitions(sh_runtime PRIVATE ${identity})

add_library(sh_game STATIC ${translated})
target_include_directories(sh_game PRIVATE ${includes})

list(APPEND CMAKE_PREFIX_PATH "${engine}/runner/external/SDL2/cmake")
find_package(SDL2 REQUIRED CONFIG)
add_executable(sweet-home main.c)
target_link_libraries(sweet-home PRIVATE sh_runtime sh_game SDL2::SDL2 shell32)
add_executable(sweet-home-test core_test.c)
target_link_libraries(sweet-home-test PRIVATE sh_runtime sh_game shell32)
add_executable(sweet-home-frontend-test frontend_test.c)
target_link_libraries(sweet-home-frontend-test PRIVATE sh_runtime sh_game shell32)
add_executable(sweet-home-layout-test layout_test.c)
target_link_libraries(sweet-home-layout-test PRIVATE sh_runtime sh_game shell32)
add_executable(sweet-home-actions-test actions_test.c)
target_link_libraries(sweet-home-actions-test PRIVATE sh_runtime sh_game shell32)
add_custom_command(TARGET sweet-home POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:sweet-home>)
