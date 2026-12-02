# Art inventory

Every asset the project ships or keeps in the repository, with owner, source, license and where it is tested (AGENTS.md, Phase 7 and Remaster acceptance criteria). No asset may contain or trace Capcom's art, the game's tiles or the original box art.

| Asset | Files | Owner and source | License | Used in | Tested by |
| --- | --- | --- | --- | --- | --- |
| SHRP cover art | `art/shrp-cover.jpg` (1792 × 2400, source); `launcher/hero.jpg` (800 wide, made by `tools/make_icon.py`) | The project owner, supplied December 2, 2026. The original file name (`Gemini_Generated_Image_….jpg`) indicates it was made with Google Gemini's image generator. | AI-generated, with no author to credit (owner decision, December 3, 2026). Shipped with the launcher, with no attribution; not covered by the MIT License (see its scope note). | The launcher window's picture, embedded as resource 2 (`launcher/launcher.rc`) | The launcher window capture in `docs/launcher.md` |
| SHRP banner | `art/github-hero.jpg` (2752 × 1536, source); `art/social-preview.jpg` (1280 × 640, made by `tools/make_icon.py`) | The project owner, supplied December 2, 2026, in the same style as the cover. | As the cover art | The README header; the social preview is set in the GitHub repository settings (checked December 3, 2026) | Looked at; not used by any program |
| Icon | `launcher/sweet-home.ico` (16 to 256 px), `launcher/icon-preview.png` | Drawn in code by `tools/make_icon.py`: a pixel-art mansion under a crescent moon. Original work for this project. | MIT (`LICENSE`) | The launcher and the game executable (`launcher/game.rc`, linked on the player's machine), and the game window's title bar and taskbar via SDL | `ExtractIconExW` finds one icon in the launcher and in a launcher-built `sweet-home.exe` (`docs/launcher.md`) |
| Tool icons | Drawn in code in `frontend/wide.c` | Original pixel art for this project | MIT (`LICENSE`) | Wide layout Tool panel and names in the game's windows | `sweet-home-layout-test` capture hashes |

The in-game menu's font and window borders are not assets: they are read at runtime from the player's own patched ROM and never stored.

A player can show their own picture in the launcher by putting `cover.png` or `cover.jpg` beside their ROM or in `%LOCALAPPDATA%\SweetHomeRecomp`. It is read from there and never copied.
