/* Copier mirroring registers for the native build.
 *
 * The browser build wraps hw_write with the linker (-Wl,--wrap). MSVC has no
 * equivalent, so core/native/CMakeLists.txt compiles upstream hw_machine.c
 * with hw_write renamed to sh_hw_write_original. Every other translation
 * unit, including the generated code, calls this definition instead. Calls
 * inside hw_machine.c reach the original directly, which matches --wrap.
 *
 * The mapper 2 conversion ([hM02]) keeps the copier mirroring registers
 * alongside its UxROM PRG latch. The original cartridge (MMC1) never writes
 * them, so this never fires there (docs/versions.md). The NESRecomp bus has
 * already synchronized the PPU to this write. */
#include <stdint.h>
#include "hw_internal.h"

void sh_hw_write_original(uint16_t address, uint8_t value);

/* Counted so tests can show the hook is linked in place of the original. */
unsigned long sh_mirror_writes;

void hw_write(uint16_t address, uint8_t value) {
    sh_hw_write_original(address, value);
    if ((address & 0xfffe) == 0x42fe) sh_mirror_writes++;
    if (address == 0x42fe) hw_cart.mirroring = value & 0x10 ? HW_MIRROR_SCREEN_B : HW_MIRROR_SCREEN_A;
    if (address == 0x42ff) hw_cart.mirroring = value & 0x10 ? HW_MIRROR_HORIZONTAL : HW_MIRROR_VERTICAL;
}
