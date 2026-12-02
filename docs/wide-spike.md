# What lies outside the NES picture

The cartridge changes mirroring at runtime. The first spike assumed a fixed horizontal mapping and incorrectly repeated the center picture in the side regions. The probe now follows the active CIRAM mapping when it crosses a nametable edge.

Run `tools/wide-spike.mjs` with the SDK's Node after building. The probe produces 512 × 240 pictures in `build/qa/`. It preserves the native 256 × 240 picture in the center. For the sides it reconstructs background pixels from each scanline's captured scroll, pattern-table selection and mask plus the frame-end mirroring mode, CIRAM, CHR RAM and palette. Changes to tile data within a frame can affect this diagnostic. Sprites appear only in the native picture.

| Scene or element | Observed result | Player treatment |
| --- | --- | --- |
| Title | A full-frame composition | Center the composition. |
| Road and car | The sampled sides are blank during the car narration. The car is a sprite. | Center the playfield on black. |
| Foyer, including after walking north and west | The sampled sides are blank outside the foyer. | Show the Life and Tool windows beside the playfield. |
| Opening dialogue and Look response | The box overwrites background tiles. | Keep the box attached to the playfield. Attach the Confirm prompt at its footer only during a manual wait. |
| Foyer command list | The list overwrites room tiles. The adjoining page is blank in this capture. | Keep the list in place. Put the prompt beside the selected row. |
| Combat commands and Life | Bordered name and HP lists occupy fixed rows. Combat also names the acting character above the commands. | Keep both boxes attached. Draw tool icons in the space beside the names. |
| Other rooms and ending | Coverage pending | Center the original composition. |

Wide modes center a 4:3 canvas on black. Life and Tool use separate grid cells inside a centered 16:9 safe area during exploration, field menus and combat. At 720 px tall on a 21:9 display, Auto uses a 768 × 576 px canvas, 228 px panels and 28 px gaps. Taller viewports scale the interface text and panel widths. Large adds 20% to the interface scale, and the command labels shorten if they need space. The command window matches the canvas width. Integer scaling snaps the horizontal pixel scale before the 4:3 aspect correction.

On narrow windows, Life becomes a single row below the canvas and Tool appears while paused. Original 4:3 presents the canvas and command window with the optional character key strip. The wide windows read party data at the frame boundary without modifying it.


Phase 6 implemented the native wide layout from this spike: see `wide.md`. Native Wide fills the sides procedurally instead of leaving black. The panels anchor to a 16:9 safe area. The playfield shrinks by whole steps, not the browser's 576 px canvas.
