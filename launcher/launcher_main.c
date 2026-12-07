/* Sweet Home launcher: a dark window with the game's picture, or a command
 * line for tests.
 *
 *   SweetHomeLauncher.exe [--data-dir D]
 *   SweetHomeLauncher.exe --cli [--data-dir D] [--rom R [--ips I] | --folder F]
 *       [--forget] [--clear-cache] [--rebuild] [--no-launch] [--game-args "..."]
 *
 * A ROM already in English needs no --ips. Options take "--ips I" or "--ips=I".
 *
 * Exit codes in --cli: 0 ready or launched, 1 inputs refused, 2 usage,
 * 3 build failed, 4 launch failed.
 *
 * Under RecompLauncher (RECOMPLAUNCHER=1; recomplauncher.json runs --cli
 * --no-launch as its setup step and --cli as Play) progress is printed as
 * "progress 0.40 Text", a current build as "progress 1 Already built", and a
 * refused file as "wrong-input game|patch <reason>". */
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "launcher_core.h"

/* ------------------------------------------------------------------- CLI */

static void out(const wchar_t *text) {
    char utf8[2048];
    DWORD put;
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8) - 2, NULL, NULL);
    if (n <= 0) return;
    utf8[n - 1] = '\n';
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) WriteFile(h, utf8, (DWORD)n, &put, NULL);
}

static void cli_progress(void *ctx, int percent, const wchar_t *text) {
    wchar_t line[256];
    (void)ctx;
    if (sh_recomplauncher()) _snwprintf(line, 256, L"progress %d.%02d %ls", percent / 100, percent % 100, text);
    else _snwprintf(line, 256, L"[%3d%%] %ls", percent, text);
    out(line);
}

/* An option's value, as "--ips PATH" or "--ips=PATH". RecompLauncher passes
 * the second form: it leaves the whole argument out when the player skipped an
 * optional file (recomplauncher.json, the patch). */
static const wchar_t *option(int argc, wchar_t **argv, int *i, const wchar_t *name) {
    size_t n = wcslen(name);
    if (wcsncmp(argv[*i], name, n)) return NULL;
    if (argv[*i][n] == L'=') return argv[*i] + n + 1;
    if (!argv[*i][n] && *i + 1 < argc) return argv[++*i];
    return NULL;
}

static int cli(int argc, wchar_t **argv) {
    const wchar_t *data = NULL, *rom = NULL, *ips = NULL, *folder = NULL, *game_args = NULL, *v;
    int forget = 0, clear = 0, rebuild = 0, launch = 1;
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--cli")) continue;
        if ((v = option(argc, argv, &i, L"--data-dir"))) data = v;
        else if ((v = option(argc, argv, &i, L"--rom"))) rom = v;
        else if ((v = option(argc, argv, &i, L"--ips"))) ips = v;
        else if ((v = option(argc, argv, &i, L"--folder"))) folder = v;
        else if ((v = option(argc, argv, &i, L"--game-args"))) game_args = v;
        else if (!wcscmp(argv[i], L"--forget")) forget = 1;
        else if (!wcscmp(argv[i], L"--clear-cache")) clear = 1;
        else if (!wcscmp(argv[i], L"--rebuild")) rebuild = 1;
        else if (!wcscmp(argv[i], L"--no-launch")) launch = 0;
        else { out(L"Unknown option. See the comment at the top of launcher_main.c."); return 2; }
    }
    static Launcher l;
    wchar_t message[1024] = L"";
    if (!sh_launcher_init(&l, data, message, 1024)) { out(message); return 1; }
    if (clear) { sh_clear_cache(&l); out(L"Cleared the build cache. Saves were kept."); }
    if (forget) { sh_forget_files(&l); out(L"Forgot the ROM and patch locations."); return 0; }
    sh_settings_load(&l);
    if (folder && !sh_pick_folder(&l, folder, message, 1024)) { out(message); return 1; }
    if (rom) { wcsncpy(l.rom, rom, MAX_PATH - 1); }
    if (ips) { wcsncpy(l.ips, ips, MAX_PATH - 1); }
    if (!sh_verify(&l, message, 1024)) {
        int wrong = sh_recomplauncher() ? sh_wrong_input(&l) : 0;
        wchar_t line[1100];
        if (wrong) _snwprintf(line, 1100, L"wrong-input %ls %ls", wrong == 1 ? L"game" : L"patch", message);
        out(wrong ? line : message);
        return 1;
    }
    sh_settings_save(&l);
    out(message);
    if (rebuild || !sh_build_ready(&l)) {
        Report r = {cli_progress, NULL, NULL};
        int result = sh_build(&l, &r, message, 1024);
        out(message);
        if (result) return result;
    } else if (sh_recomplauncher()) {
        sh_mark_ready(&l);   /* a build from before the marker existed */
        out(L"progress 1 Already built");
    } else out(L"Using the existing build.");
    if (!launch) return 0;
    int result = sh_launch(&l, game_args, message, 1024);
    out(message);
    return result;
}

/* ---------------------------------------------------------------- window
 *
 * A dark window with a picture on the left and the files, status and Play on
 * the right. The picture is the project's cover art (art/shrp-cover.jpg,
 * embedded), or a cover the player added (cover.png or .jpg beside the ROM
 * or in the data folder).
 * Everything is painted here. The buttons are real buttons (owner-drawn), so
 * Tab, Space and Enter work as in any dialog. */

enum { IDC_ROM_BROWSE = 100, IDC_LINK, IDC_IPS_BROWSE, IDC_FOLDER, IDC_PLAY, IDC_REBUILD, IDC_CLEAR, IDC_FORGET, IDC_LOG };
#define WM_APP_PROGRESS (WM_APP + 1)
#define WM_APP_DONE (WM_APP + 2)
#define HERO_ART 2   /* launcher.rc: the owner's cover art, as JPEG */

/* Layout in 96-DPI units. */
enum { WIN_W = 880, WIN_H = 480, HERO_W = 400, X0 = 432, PANEL_W = 416, FIELD_W = 316 };

#define HEX(x) RGB(((x) >> 16) & 255, ((x) >> 8) & 255, (x) & 255)
#define C_BG HEX(0x141118)
#define C_TEXT HEX(0xeee8f0)
#define C_MUTED HEX(0x9c93a8)
#define C_FAINT HEX(0x6c6478)
#define C_FIELD HEX(0x1e1a25)
#define C_LINE HEX(0x2f2a38)
#define C_BUTTON HEX(0x2a2532)
#define C_BUTTON_HOT HEX(0x383141)
#define C_ACCENT HEX(0xc8231f)
#define C_ACCENT_HOT HEX(0xde3a32)
#define C_ACCENT_DOWN HEX(0xa01a17)
#define C_DISABLED HEX(0x26222c)
#define C_OK HEX(0x86d39a)
#define C_ERROR HEX(0xff8a75)
#define C_LINK HEX(0xe9a55c)
#define C_FOCUS HEX(0xf2c879)

enum { ST_PLAIN, ST_OK, ST_ERROR, ST_BUSY };

static Launcher launcher;
static HWND window;
static HFONT f_body, f_label, f_head, f_play, f_link, f_link_hot;
static int dpi = 96, building, launch_after, verified, hot_id, progress_pct = -1, status_kind;
static wchar_t status[1024];
static HBITMAP hero;
static int hero_w, hero_h;
static volatile LONG cancel_flag;
static HANDLE worker;
static wchar_t done_message[1024];

static int S(int v) { return MulDiv(v, dpi, 96); }
static RECT R(int x, int y, int w, int h) { RECT r = {S(x), S(y), S(x + w), S(y + h)}; return r; }
static HWND item(int id) { return GetDlgItem(window, id); }

static void fill(HDC dc, RECT r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static void rounded(HDC dc, RECT r, int radius, COLORREF inside, COLORREF edge) {
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, inside);
    SetDCPenColor(dc, edge);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(radius), S(radius));
}

static void text(HDC dc, const wchar_t *s, RECT r, HFONT font, COLORREF color, UINT flags) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX);
}

static HFONT make_font(const wchar_t *face, int points, int weight, int italic, int underline) {
    return CreateFontW(-MulDiv(points, dpi, 72), 0, 0, 0, weight, italic, underline, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

/* ------------------------------------------------------------- picture */

/* Any image WIC reads (PNG, JPEG, BMP...), from a file or from memory, as a
 * 32-bit top-down DIB. */
static HBITMAP load_image(const wchar_t *path, const void *bytes, DWORD size, int *w, int *h) {
    static const GUID clsid = {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};
    static const GUID iid = {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};
    static const GUID bgra = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f}};
    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *convert = NULL;
    HBITMAP bmp = NULL;
    if (FAILED(CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &iid, (void **)&factory))) return NULL;
    HRESULT hr;
    if (path) hr = IWICImagingFactory_CreateDecoderFromFilename(factory, path, NULL, GENERIC_READ,
                                                                WICDecodeMetadataCacheOnDemand, &decoder);
    else {
        hr = IWICImagingFactory_CreateStream(factory, &stream);
        if (SUCCEEDED(hr)) hr = IWICStream_InitializeFromMemory(stream, (BYTE *)bytes, size);
        if (SUCCEEDED(hr)) hr = IWICImagingFactory_CreateDecoderFromStream(factory, (IStream *)stream, NULL,
                                                                           WICDecodeMetadataCacheOnLoad, &decoder);
    }
    UINT cw = 0, ch = 0;
    if (SUCCEEDED(hr) && SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &convert)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(convert, (IWICBitmapSource *)frame, &bgra, WICBitmapDitherTypeNone,
                                                 NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(convert, &cw, &ch)) && cw && ch && cw <= 8192 && ch <= 8192) {
        BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), (LONG)cw, -(LONG)ch, 1, 32, BI_RGB}};
        void *bits = NULL;
        bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (bmp && FAILED(IWICFormatConverter_CopyPixels(convert, NULL, cw * 4, cw * 4 * ch, bits))) {
            DeleteObject(bmp);
            bmp = NULL;
        }
        *w = (int)cw;
        *h = (int)ch;
    }
    if (convert) IWICFormatConverter_Release(convert);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    IWICImagingFactory_Release(factory);
    return bmp;
}

static void load_hero(void) {
    wchar_t path[MAX_PATH];
    if (hero) DeleteObject(hero);
    hero = NULL;
    if (sh_hero_image(&launcher, path, MAX_PATH)) hero = load_image(path, NULL, 0, &hero_w, &hero_h);
    if (!hero) {
        HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(HERO_ART), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
        HGLOBAL data = res ? LoadResource(NULL, res) : NULL;
        if (data) hero = load_image(NULL, LockResource(data), SizeofResource(NULL, res), &hero_w, &hero_h);
    }
    RECT r = R(0, 0, HERO_W, WIN_H);
    if (window) InvalidateRect(window, &r, FALSE);
}

static void paint_hero(HDC dc) {
    RECT area = R(0, 0, HERO_W, WIN_H);
    int aw = area.right, ah = area.bottom;
    fill(dc, area, RGB(0, 0, 0));
    if (hero && hero_w > 0 && hero_h > 0) {
        /* Fill the area and keep the shape: crop the sides evenly, or the
         * bottom, so the title at the top of a cover stays in view. */
        HDC src = CreateCompatibleDC(dc);
        HGDIOBJ old = SelectObject(src, hero);
        double s = aw / (double)hero_w > ah / (double)hero_h ? aw / (double)hero_w : ah / (double)hero_h;
        int sw = (int)(aw / s), sh = (int)(ah / s);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, 0, 0, aw, ah, src, (hero_w - sw) / 2, 0, sw, sh, SRCCOPY);
        SelectObject(src, old);
        DeleteDC(src);
    }
    /* Fade the picture's right edge into the panel. */
    HDC one = CreateCompatibleDC(dc);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB}};
    void *bits;
    HBITMAP px = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (px) {
        *(DWORD *)bits = (GetRValue(C_BG) << 16) | (GetGValue(C_BG) << 8) | GetBValue(C_BG);
        HGDIOBJ old = SelectObject(one, px);
        int fw = S(72);
        for (int i = 0; i < fw; i++) {
            int a = (i + 1) * 255 / fw;
            BLENDFUNCTION blend = {AC_SRC_OVER, 0, (BYTE)(a * a / 255), 0};
            AlphaBlend(dc, aw - fw + i, 0, 1, ah, one, 0, 0, 1, 1, blend);
        }
        SelectObject(one, old);
        DeleteObject(px);
    }
    DeleteDC(one);
}

/* --------------------------------------------------------------- panel */

static void tick(HDC dc, int x, int y) {
    HPEN pen = CreatePen(PS_SOLID, S(2), C_OK);
    HGDIOBJ old = SelectObject(dc, pen);
    POINT p[3] = {{x, y + S(5)}, {x + S(4), y + S(9)}, {x + S(12), y}};
    Polyline(dc, p, 3);
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void paint_field(HDC dc, int y, const wchar_t *path) {
    RECT box = R(X0, y, FIELD_W, 34);
    rounded(dc, box, 8, C_FIELD, C_LINE);
    RECT t = box;
    t.left += S(12);
    t.right -= S(verified ? 32 : 12);
    if (!path[0]) {
        /* The patch field of a ROM that is already in English. */
        int not_needed = verified && launcher.prepatched && path == launcher.ips;
        text(dc, not_needed ? L"Not needed: your ROM is already in English" : L"Not chosen", t, f_body, C_FAINT,
             DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        return;
    }
    /* The file name, then its folder, shortened in the middle. */
    const wchar_t *slash = wcsrchr(path, L'\\');
    const wchar_t *name = slash ? slash + 1 : path;
    RECT m = t;
    text(dc, name, m, f_body, C_TEXT, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, f_body);
    DrawTextW(dc, name, -1, &m, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    if (slash && m.right + S(12) < t.right) {
        wchar_t folder[MAX_PATH];
        _snwprintf(folder, MAX_PATH, L"%.*ls", (int)(slash - path), path);
        folder[MAX_PATH - 1] = 0;
        RECT f = t;
        f.left = m.right + S(10);
        text(dc, folder, f, f_body, C_FAINT, DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
    }
    if (verified) tick(dc, box.right - S(26), box.top + S(12));
}

static void paint_panel(HDC dc) {
    RECT all = {S(HERO_W), 0, S(WIN_W), S(WIN_H)};
    fill(dc, all, C_BG);
    text(dc, L"Sweet Home", R(X0, 22, PANEL_W, 42), f_head, C_TEXT, DT_SINGLELINE | DT_VCENTER);
    text(dc, L"Recompiled on this PC from your own copy of the game.", R(X0, 64, PANEL_W, 20), f_body, C_MUTED,
         DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    text(dc, L"GAME ROM", R(X0, 100, 200, 16), f_label, C_MUTED, DT_SINGLELINE | DT_VCENTER);
    paint_field(dc, 120, launcher.rom);
    text(dc, L"ENGLISH PATCH", R(X0, 166, 200, 16), f_label, C_MUTED, DT_SINGLELINE | DT_VCENTER);
    paint_field(dc, 186, launcher.ips);
    COLORREF color = status_kind == ST_OK ? C_OK : status_kind == ST_ERROR ? C_ERROR : status_kind == ST_BUSY ? C_TEXT : C_MUTED;
    text(dc, status, R(X0, 276, PANEL_W, 54), f_body, color, DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
    if (progress_pct >= 0) {
        RECT track = R(X0, 334, PANEL_W, 6);
        rounded(dc, track, 6, C_BUTTON, C_BUTTON);
        RECT done = track;
        done.right = track.left + (track.right - track.left) * (progress_pct > 100 ? 100 : progress_pct) / 100;
        if (done.right - done.left >= S(6)) rounded(dc, done, 6, C_ACCENT, C_ACCENT);
    }
    text(dc, L"Unofficial and free. This download contains no game code.", R(X0, 452, PANEL_W, 16), f_label, C_FAINT,
         DT_SINGLELINE | DT_VCENTER);
}

static void invalidate_panel(int y, int h) {
    RECT r = R(X0, y, PANEL_W, h);
    InvalidateRect(window, &r, FALSE);
}

static void set_status(const wchar_t *message, int kind) {
    _snwprintf(status, 1024, L"%ls", message);
    status[1023] = 0;
    status_kind = kind;
    invalidate_panel(276, 54);
}

static void set_progress(int percent) {
    progress_pct = percent;
    invalidate_panel(330, 14);
}

/* ------------------------------------------------------------- buttons */

static void draw_button(const DRAWITEMSTRUCT *d) {
    RECT r = d->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top, id = (int)d->CtlID;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ old = SelectObject(dc, bmp);
    RECT b = {0, 0, w, h};
    fill(dc, b, C_BG);
    int disabled = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED, hot = hot_id == id && !disabled;
    int focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    wchar_t label[64];
    GetWindowTextW(d->hwndItem, label, 64);
    if (id == IDC_PLAY) {
        rounded(dc, b, 10, disabled ? C_DISABLED : down ? C_ACCENT_DOWN : hot ? C_ACCENT_HOT : C_ACCENT,
                disabled ? C_DISABLED : C_ACCENT_DOWN);
        text(dc, label, b, f_play, disabled ? C_FAINT : RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    } else if (id == IDC_LINK) {
        text(dc, label, b, hot ? f_link_hot : f_link, C_LINK, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    } else if (id == IDC_ROM_BROWSE || id == IDC_IPS_BROWSE || id == IDC_FOLDER) {
        rounded(dc, b, 8, disabled ? C_DISABLED : hot || down ? C_BUTTON_HOT : C_BUTTON, disabled ? C_DISABLED : C_LINE);
        text(dc, label, b, f_body, disabled ? C_FAINT : C_TEXT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    } else {   /* quiet actions along the bottom */
        if (hot || down) rounded(dc, b, 8, C_BUTTON, C_BUTTON);
        text(dc, label, b, f_body, disabled ? C_FAINT : hot ? C_TEXT : C_MUTED, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
    if (focus) {
        HPEN pen = CreatePen(PS_SOLID, S(2), C_FOCUS);
        SelectObject(dc, pen);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 1, 1, w - 1, h - 1, S(10), S(10));
        SelectObject(dc, GetStockObject(DC_PEN));
        DeleteObject(pen);
    }
    BitBlt(d->hDC, r.left, r.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

static LRESULT CALLBACK button_proc(HWND b, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR sub, DWORD_PTR data) {
    (void)sub; (void)data;
    int id = GetDlgCtrlID(b);
    switch (msg) {
    case WM_MOUSEMOVE:
        if (hot_id != id) {
            hot_id = id;
            TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, b, 0};
            TrackMouseEvent(&t);
            InvalidateRect(b, NULL, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        if (hot_id == id) hot_id = 0;
        InvalidateRect(b, NULL, FALSE);
        break;
    case WM_SETCURSOR:
        if (IsWindowEnabled(b)) { SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_HAND)); return TRUE; }
        break;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefSubclassProc(b, msg, wp, lp);
}

static void add_button(const wchar_t *label, int x, int y, int w, int h, int id) {
    HWND b = CreateWindowExW(0, L"BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, S(x), S(y), S(w), S(h),
                             window, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SetWindowSubclass(b, button_proc, 0, 0);
}

static void create_controls(void) {
    add_button(L"Browse\x2026", X0 + FIELD_W + 8, 120, PANEL_W - FIELD_W - 8, 34, IDC_ROM_BROWSE);
    add_button(L"Get the English patch \x2197", X0 + PANEL_W - 200, 164, 200, 20, IDC_LINK);
    add_button(L"Browse\x2026", X0 + FIELD_W + 8, 186, PANEL_W - FIELD_W - 8, 34, IDC_IPS_BROWSE);
    add_button(L"Choose game folder\x2026", X0, 230, 190, 32, IDC_FOLDER);
    add_button(L"Play", X0, 350, PANEL_W, 52, IDC_PLAY);
    add_button(L"Rebuild", X0 - 8, 412, 92, 30, IDC_REBUILD);
    add_button(L"Clear cache", X0 + 88, 412, 104, 30, IDC_CLEAR);
    add_button(L"Forget files", X0 + 196, 412, 104, 30, IDC_FORGET);
    add_button(L"Open log", X0 + 304, 412, 96, 30, IDC_LOG);
}

/* -------------------------------------------------------------- actions */

static void enable(int on) {
    int ids[] = {IDC_ROM_BROWSE, IDC_IPS_BROWSE, IDC_FOLDER, IDC_REBUILD, IDC_CLEAR, IDC_FORGET};
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) EnableWindow(item(ids[i]), on);
}

static void refresh(void) {
    wchar_t message[1024];
    ShowWindow(item(IDC_LOG), SW_HIDE);
    set_progress(-1);
    verified = sh_verify(&launcher, message, 1024);
    invalidate_panel(110, 120);
    if (!verified) {
        set_status(message, launcher.rom[0] && launcher.ips[0] ? ST_ERROR : ST_PLAIN);
        EnableWindow(item(IDC_PLAY), FALSE);
        EnableWindow(item(IDC_REBUILD), FALSE);
        load_hero();
        return;
    }
    sh_settings_save(&launcher);
    EnableWindow(item(IDC_PLAY), TRUE);
    EnableWindow(item(IDC_REBUILD), TRUE);
    const wchar_t *ok = launcher.prepatched ? L"Your English ROM is verified." : L"Your ROM and patch are verified.";
    wchar_t line[300];
    if (sh_build_ready(&launcher)) {
        _snwprintf(line, 300, L"%ls Ready to play.", ok);
        set_status(line, ST_OK);
    } else {
        _snwprintf(line, 300, L"%ls Play builds the game on this computer first. "
                   L"That takes about half a minute, plus a minute the very first time.", ok);
        set_status(line, ST_PLAIN);
    }
    load_hero();
}

static void progress(void *ctx, int percent, const wchar_t *message) {
    (void)ctx;
    PostMessageW(window, WM_APP_PROGRESS, (WPARAM)percent, (LPARAM)_wcsdup(message));
}

static DWORD WINAPI build_thread(void *arg) {
    (void)arg;
    Report r = {progress, NULL, &cancel_flag};
    int result = sh_build(&launcher, &r, done_message, 1024);
    PostMessageW(window, WM_APP_DONE, (WPARAM)result, 0);
    return 0;
}

static void start_build(int then_launch) {
    building = 1;
    launch_after = then_launch;
    cancel_flag = 0;
    enable(0);
    ShowWindow(item(IDC_LOG), SW_HIDE);
    set_progress(0);
    set_status(L"Starting the build\x2026", ST_BUSY);
    SetWindowTextW(item(IDC_PLAY), L"Cancel");
    worker = CreateThread(NULL, 0, build_thread, NULL, 0, NULL);
}

static void play(void) {
    wchar_t message[1024];
    if (building) { InterlockedExchange(&cancel_flag, 1); set_status(L"Cancelling\x2026", ST_BUSY); return; }
    if (!IsWindowEnabled(item(IDC_PLAY))) return;
    if (!sh_build_ready(&launcher)) { start_build(1); return; }
    if (sh_launch(&launcher, NULL, message, 1024) == SH_OK) DestroyWindow(window);
    else set_status(message, ST_ERROR);
}

static void pick_file(int ips) {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {sizeof(ofn)};
    ofn.hwndOwner = window;
    ofn.lpstrFilter = ips ? L"IPS patch (*.ips)\0*.ips\0All files\0*.*\0" : L"NES ROM (*.nes)\0*.nes\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return;
    wcscpy(ips ? launcher.ips : launcher.rom, path);
    if (!ips && !launcher.ips[0]) {
        /* Look for the patch beside the ROM. */
        wchar_t folder[MAX_PATH], error[512];
        Launcher probe = launcher;
        wcscpy(folder, path);
        wchar_t *slash = wcsrchr(folder, L'\\');
        if (slash) { *slash = 0; if (sh_pick_folder(&probe, folder, error, 512)) wcscpy(launcher.ips, probe.ips); }
    }
    refresh();
}

static void pick_folder(void) {
    BROWSEINFOW bi = {0};
    wchar_t error[512];
    bi.hwndOwner = window;
    bi.lpszTitle = L"Choose the folder with your Sweet Home ROM and the English patch";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST id = SHBrowseForFolderW(&bi);
    if (!id) return;
    wchar_t folder[MAX_PATH];
    if (SHGetPathFromIDListW(id, folder)) {
        if (sh_pick_folder(&launcher, folder, error, 512)) refresh();
        else { refresh(); set_status(error, ST_ERROR); }
    }
    CoTaskMemFree(id);
}

static void focus_first(void) {
    SetFocus(item(IsWindowEnabled(item(IDC_PLAY)) ? IDC_PLAY : IDC_FOLDER));
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        window = hwnd;
        BOOL dark = TRUE;
        COLORREF caption = C_BG, caption_text = C_TEXT;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &caption, sizeof(caption));
        DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &caption_text, sizeof(caption_text));
        create_controls();
        refresh();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT c;
        GetClientRect(hwnd, &c);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paint_hero(mem);
        paint_panel(mem);
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top,
               mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DRAWITEM:
        draw_button((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case DM_GETDEFID: {
        /* Enter presses the focused button, or Play. */
        int id = GetDlgCtrlID(GetFocus());
        return MAKELRESULT(id >= IDC_ROM_BROWSE && id <= IDC_LOG ? id : IDC_PLAY, DC_HASDEFID);
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_PLAY: play(); break;
        case IDC_REBUILD: start_build(0); break;
        case IDC_ROM_BROWSE: pick_file(0); break;
        case IDC_IPS_BROWSE: pick_file(1); break;
        case IDC_FOLDER: pick_folder(); break;
        case IDC_LINK: ShellExecuteW(hwnd, L"open", SH_PATCH_URL, NULL, NULL, SW_SHOWNORMAL); break;
        case IDC_CLEAR:
            if (MessageBoxW(hwnd, L"Remove the built game and the compiler cache? Your saves are kept. "
                            L"The next Play builds the game again.", L"Clear cache", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
                sh_clear_cache(&launcher);
                refresh();
            }
            break;
        case IDC_FORGET:
            sh_forget_files(&launcher);
            refresh();
            set_status(L"The launcher no longer remembers your files. Your saves are kept.", ST_PLAIN);
            break;
        case IDC_LOG: {
            wchar_t log[MAX_PATH];
            sh_last_log(&launcher, log, MAX_PATH);
            ShellExecuteW(hwnd, L"open", log, NULL, NULL, SW_SHOWNORMAL);
            break;
        }
        }
        return 0;
    case WM_APP_PROGRESS: {
        wchar_t *message = (wchar_t *)lp;
        set_progress((int)wp);
        set_status(message, ST_BUSY);
        free(message);
        return 0;
    }
    case WM_APP_DONE: {
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
        worker = NULL;
        building = 0;
        enable(1);
        SetWindowTextW(item(IDC_PLAY), L"Play");
        int result = (int)wp;
        if (result == SH_OK && launch_after) {
            wchar_t message[1024];
            if (sh_launch(&launcher, NULL, message, 1024) == SH_OK) { DestroyWindow(hwnd); return 0; }
            refresh();
            set_status(message, ST_ERROR);
        } else if (result == SH_OK) {
            refresh();
            set_status(L"The game was rebuilt. Ready to play.", ST_OK);
        } else {
            refresh();
            set_status(done_message, result == SH_CANCELLED ? ST_PLAIN : ST_ERROR);
            if (result == SH_BUILD_FAILED) ShowWindow(item(IDC_LOG), SW_SHOW);
        }
        return 0;
    }
    case WM_CLOSE:
        if (building) {
            /* The job object ends the compiler; wait for the cleanup. */
            InterlockedExchange(&cancel_flag, 1);
            set_status(L"Cancelling\x2026", ST_BUSY);
            WaitForSingleObject(worker, 30000);
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show) {
    (void)prev; (void)cmdline;
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t *data = NULL;
    for (int i = 1; argv && i < argc; i++) {
        if (!wcscmp(argv[i], L"--cli")) return cli(argc, argv);
        if (!wcscmp(argv[i], L"--data-dir") && i + 1 < argc) data = argv[++i];
    }

    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    wchar_t error[512];
    if (!sh_launcher_init(&launcher, data, error, 512)) { MessageBoxW(NULL, error, L"Sweet Home", MB_ICONERROR); return 1; }
    sh_settings_load(&launcher);
    HDC screen = GetDC(NULL);
    dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(NULL, screen);
    f_body = make_font(L"Segoe UI", 10, FW_NORMAL, 0, 0);
    f_label = make_font(L"Segoe UI", 8, FW_SEMIBOLD, 0, 0);
    f_head = make_font(L"Segoe UI", 22, FW_SEMIBOLD, 0, 0);
    f_play = make_font(L"Segoe UI", 14, FW_SEMIBOLD, 0, 0);
    f_link = make_font(L"Segoe UI", 9, FW_NORMAL, 0, 0);
    f_link_hot = make_font(L"Segoe UI", 9, FW_NORMAL, 0, 1);

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"SweetHomeLauncher";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    RegisterClassExW(&wc);
    RECT rc = {0, 0, S(WIN_W), S(WIN_H)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRect(&rc, style, FALSE);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Sweet Home", style, CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, inst, NULL);
    ShowWindow(hwnd, show);
    focus_first();
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return 0;
}
