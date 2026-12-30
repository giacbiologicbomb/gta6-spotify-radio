#include "player_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <shadcn_vi/shadcn_vi.hpp>

// The layout below draws with shadcn-vi only, so shadcn-vi's preview tool can compile it on its own
// (SR_UI_LAYOUT_ONLY) and render the panel without the game. The game side follows it.
// Style: the game's radio wheel.
namespace sr::ui::layout {

// Measured on the game's radio list at 16:9, in px of a 1920x1080 screen (origin top left).
constexpr float kTileX = 0.752f * 1920, kTileTop = 0.035f * 1080, kTileH = 0.098f * 1080;   // beside "Shift TURN OFF"
constexpr float kCenterX = 960;       // the list's centre line (station name)
constexpr float kNameY = 0.184f * 1080;
constexpr float kPanelY = 320;        // 0.296: under the game's SPOTIFY / title / artist lines (they end at ~295)
constexpr float kPanelW = 460;
constexpr sv::Color kSpotify = sv::Rgb(0x1ED760);

constexpr sv::Color White(float a) { return sv::Alpha(0xFFFFFFFFu, a); }
constexpr sv::Type kSmall{12, 16, sv::font::Regular};

struct Art {
    sv::Texture cover;   // the song's album art (may be missing)
    sv::Texture tile;    // the Spotify tile
    sv::Color tint = 0;  // the cover's average colour (0: none): tints the material
};

// Animated state the game side keeps.
struct Motion {
    float artScale = 1;                 // the cover shrinks to 0.92 while paused
    float pulse[kControlCount] = {};    // 0..1: a key just pressed that control (a tap)
    float hints = 0;                    // 0..1: the key hints below the panel
};

inline std::string Upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

inline std::string Time(std::int64_t ms) {
    if (ms < 0) ms = 0;
    const std::int64_t s = ms / 1000;
    char b[16];
    std::snprintf(b, sizeof(b), "%lld:%02lld", static_cast<long long>(s / 60), static_cast<long long>(s % 60));
    return b;
}

// The game's own text sizes (scale of a line in Bahnschrift) as a shadcn-vi Type.
constexpr sv::Type GameType(float scale) {
    return {scale * 0.06f * 1080 / sv::kFontLine[sv::font::Display], scale * 0.06f * 1080, sv::font::Display};
}

// Stand-ins for a game build without our station on its wheel: the tile beside the list, the name lines.
inline void Tile(sv::Ui& ui, const Art& art, float selected) {
    ui.DrawImage(art.tile, {kTileX, kTileTop, kTileH, kTileH}, sv::Alpha(0xFFFFFFFFu, 0.72f + 0.28f * selected));
    if (selected > 0) ui.FillRect({kTileX, kTileTop + kTileH + 6, kTileH, 4}, sv::Alpha(kSpotify, selected));
}

inline void Name(sv::Ui& ui, const Frame& f) {
    const media::Track& t = *f.track;
    const float maxW = 0.30f * 1920;
    ui.DrawText(Upper(f.stationName), kCenterX, kNameY, GameType(0.46f), 0xFFFFFFFFu, sv::Align::Center);
    ui.DrawText(ui.Truncate(Upper(t.title), maxW, GameType(0.38f)), kCenterX, kNameY + 33, GameType(0.38f),
                0xFFFFFFFFu, sv::Align::Center);
    ui.DrawText(ui.Truncate(Upper(t.artist), maxW, GameType(0.38f)), kCenterX, kNameY + 62, GameType(0.38f),
                0xFFFFFFFFu, sv::Align::Center);
}

// Drawn like the game's own radio wheel: no card, condensed capitals with a hard shadow, square tiles with a white
// frame, a thin grey slider with a white block, and white key caps.
constexpr sv::Color kShadow = sv::Alpha(0x000000FFu, 0.75f);
constexpr sv::Color kCapInk = 0x151515FFu;

inline void Label(sv::Ui& ui, std::string_view text, float x, float y, sv::Type type, sv::Color color,
                  sv::Align align = sv::Align::Left) {
    ui.DrawText(text, x + 2, y + 2, type, kShadow, align);
    ui.DrawText(text, x, y, type, color, align);
}

// Square artwork with the wheel's white selection frame.
inline void Artwork(sv::Ui& ui, sv::Rect r, const Art& art) {
    ui.Shadow(r, 2, 12, 0.35f);
    ui.FillRect({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, White(0.92f));
    if (art.cover.ok) {
        ui.DrawImage(art.cover, r);
    } else {
        ui.FillRect(r, 0x1C1C1CFFu);
        ui.Icon("music", r, std::round(r.w * 0.42f / 4) * 4, White(0.6f));
    }
}

// The wheel's station slider: a thin grey line and a small white block.
inline void Track(sv::Ui& ui, sv::Rect r, float value) {
    const float v = std::clamp(value, 0.0f, 1.0f), y = std::round(r.CenterY());
    ui.FillRect({r.x, y - 3, r.w, 6}, White(0.28f));
    ui.FillRect({r.x, y - 3, std::round(r.w * v), 6}, White(0.60f));
    const float tx = std::round(r.x + (r.w - 14) * v);
    ui.FillRect({tx - 2, y - 7, 18, 14}, kShadow);
    ui.FillRect({tx, y - 5, 14, 10}, White(1));
}

inline float CapWidth(sv::Ui& ui, std::string_view key) {
    return std::max(26.0f, std::round(ui.TextWidth(key, kSmall.Medium()) + 16));
}

// A key cap as the game draws "Tab" and "Q": white, rounded, dark letter. `p` 0..1: just pressed.
inline float Cap(sv::Ui& ui, std::string_view key, float x, float y, float p) {
    if (key.empty()) return x;
    const float w = CapWidth(ui, key), k = 2 * std::clamp(p, 0.0f, 1.0f);
    ui.RoundedRect({x + k, y + k, w - 2 * k, 26 - 2 * k}, 4, p > 0 ? kSpotify : White(0.94f));
    ui.DrawText(key, x + w / 2, y + 5, kSmall.Medium(), kCapInk, sv::Align::Center);
    return x + w + 4;
}

inline float PanelHeight(const media::Track& t) { return 96 + (t.durationMs > 0 ? 44 : 0) + 26 + 22 + 24 + 28; }

// The player under the game's station lines. `a` 0..1 fades it in and lifts it into place.
inline sv::Rect Panel(sv::Ui& ui, const Frame& f, const Keys& keys, float a, std::uint64_t nowMs, const Art& art,
                      const Motion& m) {
    const media::Track& t = *f.track;
    const sv::Rect box{kCenterX - kPanelW / 2, std::round(kPanelY + 8 + (1 - a) * 10), kPanelW, PanelHeight(t)};
    sv::ScopedOpacity fade(ui, a);
    const auto& P = m.pulse;
    auto pulse = [&](Control c) { return P[static_cast<int>(c)]; };

    // Cover, then title / artist / album in the game's capitals.
    Artwork(ui, {box.x + 3, box.y + 3, 90, 90}, art);
    const float tx = box.x + 112, tw = box.Right() - tx;
    const sv::Type big = GameType(0.50f), mid = GameType(0.40f), fine = GameType(0.32f);
    Label(ui, ui.Truncate(t.title.empty() ? std::string("NOT PLAYING") : Upper(t.title), tw, big), tx, box.y + 6, big,
          White(1));
    Label(ui, ui.Truncate(Upper(t.artist), tw, mid), tx, box.y + 42, mid, White(0.85f));
    Label(ui, ui.Truncate(Upper(t.album), tw, fine), tx, box.y + 70, fine, White(0.55f));
    float y = box.y + 96 + 18;

    if (t.durationMs > 0) {
        const std::int64_t pos = t.PositionNow(nowMs);
        const sv::Type time = GameType(0.32f);
        Label(ui, Time(pos), box.x, y, time, White(0.9f));
        Label(ui, "-" + Time(t.durationMs - pos), box.Right(), y, time, White(0.9f), sv::Align::Right);
        Track(ui, {box.x + 54, y, box.w - 112, 20}, static_cast<float>(pos) / static_cast<float>(t.durationMs));
        y += 44;
    }

    // Key caps with their action; always there, so the panel needs no icons.
    struct Item {
        std::string_view k1, k2;
        const char* label;
        float p1, p2;
        sv::Color color;
    };
    auto state = [](bool on, bool usable) { return !usable ? White(0.30f) : on ? kSpotify : White(0.90f); };
    const Item items[] = {
        {keys.prev, keys.next, "SKIP", pulse(Control::Previous), pulse(Control::Next), White(0.90f)},
        {keys.playPause, {}, t.playing ? "PAUSE" : "PLAY", pulse(Control::PlayPause), 0, White(0.90f)},
        {keys.shuffle, {}, "SHUFFLE", pulse(Control::Shuffle), 0, state(t.shuffle, t.canShuffle)},
        {keys.repeat, {}, t.repeat == 1 ? "REPEAT 1" : "REPEAT", pulse(Control::Repeat), 0,
         state(t.repeat != 0, t.canRepeat)}};
    const sv::Type label = GameType(0.32f);
    float w = -18;
    for (const Item& i : items)
        w += (i.k1.empty() ? 0 : CapWidth(ui, i.k1) + 4) + (i.k2.empty() ? 0 : CapWidth(ui, i.k2) + 4) +
             ui.TextWidth(i.label, label) + 2 + 18;
    float x = std::round(box.CenterX() - w / 2);
    for (const Item& i : items) {
        x = Cap(ui, i.k1, x, y, i.p1);
        x = Cap(ui, i.k2, x, y, i.p2) + 2;
        Label(ui, i.label, x, y + 3, label, i.color);
        x += ui.TextWidth(i.label, label) + 18;
    }
    y += 26 + 22;

    // Volume: the same slider between its two keys.
    float vx = Cap(ui, keys.volDown, box.x + 70, y - 3, pulse(Control::VolumeDown));
    Cap(ui, keys.volUp, box.Right() - 70 - CapWidth(ui, keys.volUp), y - 3, pulse(Control::VolumeUp));
    Track(ui, {vx + 8, y, box.Right() - 70 - CapWidth(ui, keys.volUp) - vx - 20, 20}, f.volume);
    Label(ui, "D-PAD: SKIP AND VOLUME     CROSS: PLAY / PAUSE", box.CenterX(), y + 28, GameType(0.30f), White(0.70f),
          sv::Align::Center);
    return box;
}

// The banner, top right: cover, title and artist in the same style. Slides down and fades.
inline sv::Rect Toast(sv::Ui& ui, const media::Track& t, float presence, const Art& art) {
    if (presence <= 0) return {};
    constexpr float w = 380, h = 76, margin = 28;
    const sv::Rect r{1920 - margin - w, std::round(margin - (1 - presence) * 28), w, h};
    sv::ScopedOpacity fade(ui, presence);
    ui.FillRect(r, sv::Alpha(0x000000FFu, 0.55f));
    Artwork(ui, {r.x + 11, r.y + 11, 54, 54}, art);
    const float tx = r.x + 80, tw = r.w - 92;
    const sv::Type title = GameType(0.40f), artist = GameType(0.34f);
    Label(ui, ui.Truncate(Upper(t.title), tw, title), tx, r.y + 12, title, White(1));
    Label(ui, ui.Truncate(Upper(t.artist), tw, artist), tx, r.y + 42, artist, White(0.75f));
    return r;
}

}  // namespace sr::ui::layout

#ifndef SR_UI_LAYOUT_ONLY

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <thread>

#include <shadcn_vi/backend_shvi.hpp>
#include <shadcn_vi/text_dwrite.hpp>

#pragma comment(lib, "windowscodecs.lib")

namespace sr::ui {
namespace {

using Clock = std::chrono::steady_clock;

sv::ShviBackend g_backend;
sv::Ui g_ui(g_backend, sv::Theme::Zinc());
sv::DWriteText g_text;   // titles the engine's fonts cannot draw (Japanese, Korean, Cyrillic, ...)
layout::Art g_art;
layout::Motion g_motion;
std::wstring g_artPath;
Keys g_keys;

// Panel and tile fade: 0 hidden .. 1 shown, eased toward the target each frame.
float g_panel = 0, g_tileSel = 0;
bool g_panelWanted = false;
sv::anim::FrameClock g_clock;
sv::anim::Tween g_artScale;
// Pulses: when each control's key was last pressed (set from Pressed, read on the same script fiber).
Clock::time_point g_pressedAt[kControlCount]{};
constexpr float kPulseMs = 170;
// Key hints: shown for a few seconds each time the panel opens, until the player has used a key.
bool g_hintsDone = false;
Clock::time_point g_hintsFrom{};
float g_hints = 0;
constexpr float kHintsMs = 4000;
// The cover's average colour, worked out on a worker thread (WIC) when the art changes.
std::atomic<std::uint32_t> g_tintGen{0}, g_tintResult{0};
float g_tintMix[3] = {0, 0, 0};
bool g_tintStarted = false;
// Toast
media::Track g_toast;
Clock::time_point g_toastAt{};
constexpr float kToastMs = 5000, kToastIn = 380, kToastOut = 300;

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

HMODULE ThisModule() {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ThisModule), &m);
    return m;
}

// Writes resource `name` to `path` unless a file of that size is there; loads it as a texture.
sv::Texture Load(const wchar_t* name, const std::wstring& dir) {
    sv::Texture t;
    HMODULE m = ThisModule();
    HRSRC r = FindResourceW(m, name, MAKEINTRESOURCEW(10));
    if (!r) return t;
    HGLOBAL h = LoadResource(m, r);
    const void* bytes = h ? LockResource(h) : nullptr;
    const DWORD size = SizeofResource(m, r);
    if (!bytes || !size) return t;
    std::wstring file = name;
    std::transform(file.begin(), file.end(), file.begin(), ::towlower);
    const std::wstring path = dir + L"\\" + file + L".png";
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) || fa.nFileSizeLow != size) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return t;
        DWORD wrote = 0;
        WriteFile(f, bytes, size, &wrote, nullptr);
        CloseHandle(f);
        if (wrote != size) return t;
    }
    return g_ui.LoadTexture(Narrow(path));
}

// The average colour of an image file (0xRRGGBBFF), 0 when it cannot be read. Decodes to 8x8 with WIC.
std::uint32_t AverageColor(const std::wstring& path) {
    using Microsoft::WRL::ComPtr;
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    std::uint32_t out = 0;
    {
        ComPtr<IWICImagingFactory> f;
        ComPtr<IWICBitmapDecoder> dec;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapScaler> scaler;
        ComPtr<IWICFormatConverter> conv;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
        if (SUCCEEDED(hr)) hr = f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
        if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
        if (SUCCEEDED(hr)) hr = f->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr)) hr = scaler->Initialize(frame.Get(), 8, 8, WICBitmapInterpolationModeFant);
        if (SUCCEEDED(hr)) hr = f->CreateFormatConverter(&conv);
        if (SUCCEEDED(hr))
            hr = conv->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                  WICBitmapPaletteTypeCustom);
        BYTE px[8 * 8 * 4];
        if (SUCCEEDED(hr)) hr = conv->CopyPixels(nullptr, 8 * 4, sizeof(px), px);
        if (SUCCEEDED(hr)) {
            unsigned sum[3] = {0, 0, 0};
            for (int i = 0; i < 64; ++i)
                for (int k = 0; k < 3; ++k) sum[k] += px[i * 4 + k];
            out = ((sum[0] / 64) << 24) | ((sum[1] / 64) << 16) | ((sum[2] / 64) << 8) | 0xFFu;
        }
    }
    if (com) CoUninitialize();
    return out;
}

std::thread g_tintThread;   // joined before the next one and at unload (never left running past the mod)

void SetArt(const media::Track& t) {
    if (t.artPath == g_artPath) return;
    g_artPath = t.artPath;
    g_art.cover = g_artPath.empty() ? sv::Texture{} : g_ui.LoadTexture(Narrow(g_artPath));
    // Off the draw path: a worker reads the colour; a newer track's result replaces an older one.
    const std::uint32_t gen = ++g_tintGen;
    g_tintResult = 0;
    if (g_artPath.empty()) return;
    if (g_tintThread.joinable()) g_tintThread.join();   // a 64-pixel decode: milliseconds
    g_tintThread = std::thread([gen, path = g_artPath] {
        const std::uint32_t c = AverageColor(path);
        if (g_tintGen == gen) g_tintResult = c;
    });
}

// The material's tint eases toward the cover's colour (or back to neutral).
void UpdateTint(float dt) {
    const std::uint32_t target = g_tintResult.load();
    if (!target) {
        g_art.tint = 0;
        g_tintStarted = false;
        return;
    }
    const float k = std::min(1.0f, dt / 250.0f);
    for (int i = 0; i < 3; ++i) {
        const float v = static_cast<float>((target >> (24 - 8 * i)) & 0xFF);
        g_tintMix[i] = g_tintStarted ? g_tintMix[i] + (v - g_tintMix[i]) * k : v;
    }
    g_tintStarted = true;
    g_art.tint = (static_cast<std::uint32_t>(g_tintMix[0]) << 24) | (static_cast<std::uint32_t>(g_tintMix[1]) << 16) |
                 (static_cast<std::uint32_t>(g_tintMix[2]) << 8) | 0xFFu;
}

// Toast presence over its life: eases in, holds, eases out.
float ToastPresence(float ms) {
    if (ms < kToastIn) return sv::anim::EaseOutCubic(ms / kToastIn);
    if (ms > kToastMs - kToastOut) return 1 - sv::anim::EaseInCubic((ms - (kToastMs - kToastOut)) / kToastOut);
    return 1;
}

}  // namespace

void Shutdown() {
    if (g_tintThread.joinable()) g_tintThread.join();
    g_ui.Shutdown();   // joins the text renderer's worker
}

void Init(const std::wstring& dataDir, const Keys& keys) {
    g_keys = keys;
    const std::wstring dir = dataDir + L"\\ui";
    CreateDirectoryW(dir.c_str(), nullptr);
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (sw > 0 && sh > 0) g_ui.SetScreen(static_cast<float>(sw), static_cast<float>(sh));
    g_ui.Init(std::filesystem::path(dir) / L"shadcn-vi");
    g_text.SetCacheDir(std::filesystem::path(dir) / L"shadcn-vi" / L"text");
    g_ui.SetTextFallback(&g_text);
    g_art.tile = Load(L"SPOTIFY_TILE", dir);
}

void NowPlaying(const media::Track& t) {
    if (t.title.empty()) return;
    g_toast = t;
    g_toastAt = Clock::now();
}

void Pressed(Control c) {
    const int i = static_cast<int>(c);
    if (i >= 0 && i < kControlCount) g_pressedAt[i] = Clock::now();
    g_hintsDone = true;
}

void Draw(const Frame& f) {
    const float dt = g_clock.Tick();
    const auto now = Clock::now();
    if (f.track) SetArt(*f.track);
    UpdateTint(dt);

    const bool panelWanted = f.menuOpen && f.selected && f.track && f.track->present;
    if (panelWanted && !g_panelWanted) g_hintsFrom = now;   // the panel opens: show the key hints for a while
    g_panelWanted = panelWanted;
    g_panel = sv::anim::Approach(g_panel, panelWanted ? 1.0f : 0.0f, dt, 200.0f);
    g_tileSel = sv::anim::Approach(g_tileSel, f.selected ? 1.0f : 0.0f, dt, 150.0f);

    const float sinceOpen = std::chrono::duration<float, std::milli>(now - g_hintsFrom).count();
    const bool hintsWanted = panelWanted && !g_hintsDone && sinceOpen > 350 && sinceOpen < kHintsMs;
    g_hints = sv::anim::Approach(g_hints, hintsWanted ? 1.0f : 0.0f, dt, hintsWanted ? 300.0f : 400.0f);
    g_motion.hints = sv::anim::Smoothstep(g_hints);
    g_motion.artScale = g_artScale.Update(f.track && !f.track->playing ? 0.92f : 1.0f, dt, 110.0f);
    for (int i = 0; i < kControlCount; ++i) {
        const float ms = std::chrono::duration<float, std::milli>(now - g_pressedAt[i]).count();
        g_motion.pulse[i] = g_pressedAt[i] != Clock::time_point{} && ms < kPulseMs
                                ? std::sin(3.14159265f * ms / kPulseMs) : 0.0f;   // down and back up: a tap
    }

    // With the real station on the wheel the game draws the tile and the name lines itself; without it (another
    // game build) we draw stand-ins beside the list.
    if (f.menuOpen && !f.realStation) layout::Tile(g_ui, g_art, g_tileSel);
    if (g_panel > 0 && f.track) {
        const float a = sv::anim::Smoothstep(g_panel);
        if (!f.realStation) {
            sv::ScopedOpacity fade(g_ui, a);
            layout::Name(g_ui, f);
        }
        layout::Panel(g_ui, f, g_keys, a, GetTickCount64(), g_art, g_motion);
    }
    // The toast: only outside the radio list (the panel says it there).
    if (g_toastAt != Clock::time_point{} && !f.menuOpen) {
        const float ms = std::chrono::duration<float, std::milli>(now - g_toastAt).count();
        if (ms < kToastMs) layout::Toast(g_ui, g_toast, ToastPresence(ms), g_art);
        else g_toastAt = {};
    }
}

}  // namespace sr::ui

#endif  // SR_UI_LAYOUT_ONLY
