#include "player_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <shadcn_vi/shadcn_vi.hpp>

// The layout below draws with shadcn-vi only, so shadcn-vi's preview tool can compile it on its own
// (SR_UI_LAYOUT_ONLY) and render the panel without the game. The game side follows it.
// Style: the game's radio wheel and vehicle card.
namespace sr::ui::layout {

// Measured on the game's radio list at 16:9, in px of a 1920x1080 screen (origin top left).
constexpr float kTileX = 0.752f * 1920, kTileTop = 0.035f * 1080, kTileH = 0.098f * 1080;   // beside "Shift TURN OFF"
constexpr float kCenterX = 960;       // the list's centre line (station name)
constexpr float kNameY = 0.184f * 1080;
constexpr float kPanelY = 320;        // 0.296: under the game's SPOTIFY / title / artist lines (they end at ~295)
constexpr float kPanelW = 500;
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

// Copied from the game's own radio wheel: no card, condensed capitals with a black outline, square art with the white
// selection frame, the thin station slider and white key caps. The toast follows the vehicle card.
constexpr sv::Color kBlack = sv::Alpha(0x000000FFu, 0.85f);
constexpr sv::Color kInk = 0x111111FFu;
constexpr sv::Type kKey{15, 18, sv::font::Bold};

// White text with the game's black outline. `x` follows `align`.
inline void Text(sv::Ui& ui, std::string_view text, float x, float y, float scale, sv::Color color = 0xFFFFFFFFu,
                 sv::Align align = sv::Align::Left) {
    const sv::Type type = GameType(scale);
    for (int dy = -2; dy <= 2; dy += 2)
        for (int dx = -2; dx <= 2; dx += 2)
            if (dx || dy) ui.DrawText(text, x + dx, y + dy, type, kBlack, align);
    ui.DrawText(text, x, y, type, color, align);
}

inline void Artwork(sv::Ui& ui, sv::Rect r, const Art& art) {
    if (art.cover.ok) {
        ui.DrawImage(art.cover, r);
    } else {
        ui.FillRect(r, 0x333333FFu);
        ui.Icon("music", r, std::round(r.w * 0.42f / 4) * 4, White(0.6f));
    }
}

// The wheel's slider: a thin see-through bar with a small white block.
inline void Slider(sv::Ui& ui, float x, float y, float w, float value) {
    const float v = std::clamp(value, 0.0f, 1.0f);
    ui.FillRect({x - 1, y - 1, w + 2, 9}, sv::Alpha(0x000000FFu, 0.35f));
    ui.FillRect({x, y, w, 7}, White(0.38f));
    const float tx = std::round(x + (w - 15) * v);
    ui.FillRect({tx - 2, y - 2, 19, 11}, kBlack);
    ui.FillRect({tx, y, 15, 7}, White(1));
}

// A key as the wheel draws "Tab" and "Q". On the pad, a round button with its mark.
struct Button {
    const char* icon = nullptr;  // pad: a lucide mark
    std::string_view key;        // keyboard: the key's letter
    float pulse = 0;
};

inline float ButtonWidth(sv::Ui& ui, const Button& b) {
    if (b.icon) return 28;
    return b.key.empty() ? 0 : std::max(28.0f, std::round(ui.TextWidth(b.key, kKey) + 14));
}

inline void Glyph(sv::Ui& ui, const Button& b, float x, float y) {
    const float w = ButtonWidth(ui, b);
    if (w <= 0) return;
    const float round = b.icon ? 14.0f : 5.0f;
    ui.RoundedRect({x - 2, y - 2, w + 4, 32}, round + 2, kBlack);
    ui.RoundedRect({x, y, w, 28}, round, b.pulse > 0 ? kSpotify : White(1));
    if (b.icon)
        ui.Icon(b.icon, {x, y, w, 28}, 16, kInk);
    else
        ui.DrawText(b.key, x + w / 2, y + 5, kKey, kInk, sv::Align::Center);
}

inline float PanelHeight(const media::Track& t) { return 118 + (t.durationMs > 0 ? 40 : 0) + 44 + 66; }
inline float SidePanelHeight(const media::Track& t) { return 38 + 14 + 92 + (t.durationMs > 0 ? 34 : 0) + 40 + 12 + 38 + 36 + 10; }

struct PromptItem {
    const char* label;
    Button one, two;
    sv::Color color;
};

inline void DrawPromptRow(sv::Ui& ui, const PromptItem* items, int count, float centerX, float y, bool outlined) {
    constexpr float kGap = 22;
    float w = -kGap;
    for (int i = 0; i < count; ++i) {
        const PromptItem& p = items[i];
        for (const Button* b : {&p.one, &p.two})
            if (ButtonWidth(ui, *b) > 0) w += ButtonWidth(ui, *b) + 8;
        w += ui.TextWidth(p.label, GameType(0.32f)) + kGap;
    }
    float x = std::round(centerX - w / 2);
    for (int i = 0; i < count; ++i) {
        const PromptItem& p = items[i];
        for (const Button* b : {&p.one, &p.two}) {
            if (ButtonWidth(ui, *b) <= 0) continue;
            Glyph(ui, *b, x, y);
            x += ButtonWidth(ui, *b) + 8;
        }
        if (outlined)
            Text(ui, p.label, x, y, 0.32f, p.color);
        else
            ui.DrawText(p.label, x, y, GameType(0.32f), p.color);
        x += ui.TextWidth(p.label, GameType(0.32f)) + kGap;
    }
}

// Player panel: side card by default (right side, clear of both the center weapon wheel and top radio wheel),
// or classic centered radio-wheel layout when panel_pos = center.
inline sv::Rect Panel(sv::Ui& ui, const Frame& f, const Keys& keys, float a, std::uint64_t nowMs, const Art& art,
                      const Motion& m) {
    const media::Track& t = *f.track;
    const auto& P = m.pulse;
    auto pulse = [&](Control c) { return P[static_cast<int>(c)]; };
    auto state = [](bool on, bool usable) { return !usable ? White(0.35f) : on ? kSpotify : White(1); };

    const PromptItem prompts[] = {
        {"SKIP", {f.pad ? "chevron-left" : nullptr, keys.prev, pulse(Control::Previous)},
         {f.pad ? "chevron-right" : nullptr, keys.next, pulse(Control::Next)}, White(1)},
        {t.playing ? "PAUSE" : "PLAY", {f.pad ? "x" : nullptr, keys.playPause, pulse(Control::PlayPause)}, {}, White(1)},
        {"SHUFFLE", {nullptr, f.pad ? std::string_view{} : keys.shuffle, pulse(Control::Shuffle)}, {},
         state(t.shuffle, t.canShuffle)},
        {t.repeat == 1 ? "REPEAT 1" : "REPEAT", {nullptr, f.pad ? std::string_view{} : keys.repeat, pulse(Control::Repeat)},
         {}, state(t.repeat != 0, t.canRepeat)}};

    const bool centered = (f.panelPos == "center" && f.panelX < 0 && f.panelY < 0);
    if (centered) {
        const sv::Rect box{kCenterX - kPanelW / 2, std::round(kPanelY + 8 + (1 - a) * 10), kPanelW, PanelHeight(t)};
        sv::ScopedOpacity fade(ui, a);
        float y = box.y + 4;

        const sv::Rect cover{kCenterX - 54, y, 108, 108};
        ui.FillRect({cover.x - 4, cover.y - 4, cover.w + 8, cover.h + 8}, White(1));
        Artwork(ui, cover, art);
        y += 118;

        if (t.durationMs > 0) {
            const std::int64_t pos = t.PositionNow(nowMs);
            Slider(ui, kCenterX - 130, y + 10, 260, static_cast<float>(pos) / static_cast<float>(t.durationMs));
            Text(ui, Time(pos), kCenterX - 144, y, 0.30f, White(1), sv::Align::Right);
            Text(ui, "-" + Time(t.durationMs - pos), kCenterX + 144, y, 0.30f);
            y += 40;
        }

        const Button down{f.pad ? "chevron-down" : nullptr, keys.volDown, pulse(Control::VolumeDown)};
        const Button up{f.pad ? "chevron-up" : nullptr, keys.volUp, pulse(Control::VolumeUp)};
        Glyph(ui, down, kCenterX - 108 - ButtonWidth(ui, down), y);
        Slider(ui, kCenterX - 96, y + 11, 192, f.volume);
        Glyph(ui, up, kCenterX + 108, y);
        y += 44;

        DrawPromptRow(ui, prompts, 4, kCenterX, y + 14, true);
        return box;
    }

    // Side / corner card matching the game's weapon-wheel & vehicle-card design language.
    constexpr float kSideW = 440;
    constexpr float kMargin = 44;
    const float h = SidePanelHeight(t);
    const std::string& pos = f.panelPos;
    const bool isLeft = (pos == "left" || pos == "top-left" || pos == "bottom-left");
    float bx = isLeft ? kMargin : (1920.0f - kMargin - kSideW);
    float by = 300.0f;
    if (pos == "top-right" || pos == "top-left") by = kMargin;
    else if (pos == "bottom-right" || pos == "bottom-left") by = 1080.0f - kMargin - h;
    if (f.panelX >= 0) bx = static_cast<float>(f.panelX);
    if (f.panelY >= 0) by = static_cast<float>(f.panelY);
    bx = std::clamp(bx, 0.0f, 1920.0f - kSideW);
    by = std::clamp(by, 0.0f, 1080.0f - h);
    const float slideX = (isLeft ? -12.0f : 12.0f) * (1.0f - a);
    const sv::Rect box{std::round(bx + slideX), std::round(by), kSideW, h};

    sv::ScopedOpacity fade(ui, a);
    // Plum header bar + translucent dark body + thin weapon-wheel border.
    ui.FillRect({box.x, box.y, box.w, 38}, sv::Alpha(0x22222EFFu, 0.94f));
    ui.FillRect({box.x, box.y + 38, box.w, box.h - 38}, sv::Alpha(0x0C0C14FFu, 0.80f));
    const sv::Color border = White(0.16f);
    ui.FillRect({box.x, box.y, box.w, 1}, border);
    ui.FillRect({box.x, box.y + box.h - 1, box.w, 1}, border);
    ui.FillRect({box.x, box.y, 1, box.h}, border);
    ui.FillRect({box.x + box.w - 1, box.y, 1, box.h}, border);

    const std::string hdr = f.stationName.empty() ? std::string("SPOTIFY") : Upper(f.stationName);
    ui.DrawText(hdr, box.x + 16, box.y + 7, GameType(0.32f), White(0.75f));
    ui.DrawText(t.playing ? "PLAYING" : "PAUSED", box.x + box.w - 16, box.y + 9, GameType(0.28f),
                t.playing ? kSpotify : White(0.50f), sv::Align::Right);

    float y = box.y + 38 + 14;
    const sv::Rect cover{box.x + 16, y, 80, 80};
    ui.FillRect({cover.x - 2, cover.y - 2, cover.w + 4, cover.h + 4}, White(1));
    Artwork(ui, cover, art);
    const float tx = box.x + 110, tw = box.w - 126;
    ui.DrawText(ui.Truncate(Upper(t.title), tw, GameType(0.38f)), tx, y + 6, GameType(0.38f), White(1));
    ui.DrawText(ui.Truncate(Upper(t.artist), tw, GameType(0.31f)), tx, y + 44, GameType(0.31f), White(0.72f));
    y += 92;

    if (t.durationMs > 0) {
        const std::int64_t posMs = t.PositionNow(nowMs);
        ui.DrawText(Time(posMs), box.x + 16, y, GameType(0.28f), White(0.85f));
        Slider(ui, box.x + 76, y + 9, box.w - 156, static_cast<float>(posMs) / static_cast<float>(t.durationMs));
        ui.DrawText("-" + Time(t.durationMs - posMs), box.x + box.w - 16, y, GameType(0.28f), White(0.85f),
                    sv::Align::Right);
        y += 34;
    }

    const Button down{f.pad ? "chevron-down" : nullptr, keys.volDown, pulse(Control::VolumeDown)};
    const Button up{f.pad ? "chevron-up" : nullptr, keys.volUp, pulse(Control::VolumeUp)};
    const float dw = ButtonWidth(ui, down), uw = ButtonWidth(ui, up);
    Glyph(ui, down, box.x + 16, y);
    Slider(ui, box.x + 16 + dw + 12, y + 11, box.w - 32 - dw - uw - 24, f.volume);
    Glyph(ui, up, box.x + box.w - 16 - uw, y);
    y += 40;

    ui.FillRect({box.x + 16, y, box.w - 32, 1}, White(0.10f));
    y += 12;

    const float cx = box.x + box.w * 0.5f;
    DrawPromptRow(ui, prompts, 2, cx, y, false);
    y += 38;
    DrawPromptRow(ui, prompts + 2, 2, cx, y, false);
    return box;
}

// The banner, top right: the vehicle card's header and body. Slides down and fades.
inline sv::Rect Toast(sv::Ui& ui, const media::Track& t, float presence, const Art& art) {
    if (presence <= 0) return {};
    constexpr float w = 400, h = 138, margin = 28;
    const sv::Rect r{1920 - margin - w, std::round(margin - (1 - presence) * 28), w, h};
    sv::ScopedOpacity fade(ui, presence);
    ui.FillRect({r.x, r.y, r.w, 46}, sv::Alpha(0x22222EFFu, 0.94f));
    ui.FillRect({r.x, r.y + 46, r.w, r.h - 46}, sv::Alpha(0x000000FFu, 0.55f));
    ui.DrawText(t.app.empty() ? std::string("SPOTIFY") : Upper(t.app), r.x + 14, r.y + 8, GameType(0.34f), White(0.65f));
    Artwork(ui, {r.x + 14, r.y + 58, 68, 68}, art);
    const float tx = r.x + 96, tw = r.w - 110;
    ui.DrawText(ui.Truncate(Upper(t.title), tw, GameType(0.38f)), tx, r.y + 60, GameType(0.38f), White(1));
    ui.DrawText(ui.Truncate(Upper(t.artist), tw, GameType(0.32f)), tx, r.y + 97, GameType(0.32f), White(0.75f));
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
#include <unordered_map>
#include <vector>

#include <shadcn_vi/backend_shvi.hpp>
#include <shadcn_vi/text_dwrite.hpp>

#pragma comment(lib, "windowscodecs.lib")

namespace sr::ui {
namespace {

using Clock = std::chrono::steady_clock;

// Under ViceHook's ScriptHook VI host, shvi::draw_image works (alpha only, no RGB tint) while UI_DRAW_RECT and
// UI_DRAW_TEXT are unbound no-ops. Resolve ViceHook's own Direct2D overlay exports when ViceHook.dll is loaded,
// and fall back to sv::ShviBackend when running under genuine ScriptHook VI.
class HostBackend final : public sv::Backend {
public:
    void InitHost() {
        if (inited_) return;
        inited_ = true;
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        if (vh) {
            drawRect_ = reinterpret_cast<DrawRectFn>(GetProcAddress(vh, "drawRect"));
            drawText_ = reinterpret_cast<DrawTextFn>(GetProcAddress(vh, "drawText"));
            drawTextFont_ = reinterpret_cast<DrawTextFontFn>(GetProcAddress(vh, "drawTextFont"));
            createFont_ = reinterpret_cast<CreateFontFn>(GetProcAddress(vh, "createFont"));
            getTextWidthFont_ = reinterpret_cast<GetTextWidthFontFn>(GetProcAddress(vh, "getTextWidthFont"));
            createTexture_ = reinterpret_cast<CreateTextureFn>(GetProcAddress(vh, "createTexture"));
            createTextureFromPixels_ =
                reinterpret_cast<CreateTextureFromPixelsFn>(GetProcAddress(vh, "createTextureFromPixels"));
            drawImage_ = reinterpret_cast<DrawImageFn>(GetProcAddress(vh, "drawImage"));
            if (drawRect_ && drawText_ && createTexture_ && drawImage_) {
                vhReady_ = true;
                if (createFont_) {
                    vhFonts_[0] = createFont_("Segoe UI", 400, FALSE);
                    vhFonts_[1] = createFont_("Segoe UI", 700, FALSE);
                    vhFonts_[2] = createFont_("Bahnschrift", 400, FALSE);
                }
            }
        }
        if (const shvi_api* a = ::shvi::api(); a && a->log) {
            char msg[160];
            if (vhReady_) {
                std::snprintf(msg, sizeof(msg),
                              "spotify-radio: ui: ViceHook overlay active (fonts %d/%d/%d, pixels %d)", vhFonts_[0],
                              vhFonts_[1], vhFonts_[2], createTextureFromPixels_ ? 1 : 0);
            } else {
                std::snprintf(msg, sizeof(msg), "spotify-radio: ui: ScriptHook VI draw backend active");
            }
            a->log(msg);
        }
    }

    void Rect(float x, float y, float w, float h, sv::Color rgba) override {
        if (!vhReady_) {
            shvi_.Rect(x, y, w, h, rgba);
            return;
        }
        drawRect_(x, y, w, h, rgba);
    }

    void Text(const char* utf8, float x, float y, float scale, int font, sv::Color rgba, int align) override {
        if (!vhReady_) {
            shvi_.Text(utf8, x, y, scale, font, rgba, align);
            return;
        }
        const int face = (font >= 0 && font <= 2) ? font : 0;
        const float emFrac = scale * sv::kEngineTextHeight / sv::kFontLine[face];
        const int vhFont = vhFonts_[face] >= 0 ? vhFonts_[face] : (face == 2 ? 3 : 0);
        if (drawTextFont_)
            drawTextFont_(utf8, x, y, emFrac, rgba, align, vhFont);
        else
            drawText_(utf8, x, y, emFrac, rgba, align);
    }

    void Image(std::uint32_t id, float x, float y, float w, float h, sv::Color rgba) override {
        if (!vhReady_) {
            shvi_.Image(id, x, y, w, h, rgba);
            return;
        }
        const float opacity = static_cast<float>(rgba & 0xFFu) / 255.0f;
        if (opacity <= 0.0f || id == 0 || id > textures_.size()) return;
        TexEntry& e = textures_[id - 1];
        const std::uint32_t rgb = rgba >> 8;
        if (rgb == 0xFFFFFFu || !createTextureFromPixels_) {
            drawImage_(e.baseVhId, x, y, w, h, opacity);
            return;
        }
        auto it = e.tinted.find(rgb);
        if (it == e.tinted.end()) {
            if (!e.decoded) {
                e.decoded = true;
                DecodeStraightBgra(e.path, &e.straightBgra, &e.w, &e.h);
            }
            int tid = -1;
            if (!e.straightBgra.empty() && e.tinted.size() < 24) {
                const std::uint32_t tr = (rgb >> 16) & 0xFFu;
                const std::uint32_t tg = (rgb >> 8) & 0xFFu;
                const std::uint32_t tb = rgb & 0xFFu;
                std::vector<std::uint32_t> premul(e.straightBgra.size());
                for (std::size_t i = 0; i < e.straightBgra.size(); ++i) {
                    const std::uint32_t px = e.straightBgra[i];
                    const std::uint32_t a = (px >> 24) & 0xFFu;
                    const std::uint32_t r = (((px >> 16) & 0xFFu) * tr + 127u) / 255u;
                    const std::uint32_t g = (((px >> 8) & 0xFFu) * tg + 127u) / 255u;
                    const std::uint32_t b = ((px & 0xFFu) * tb + 127u) / 255u;
                    const std::uint32_t pr = (r * a + 127u) / 255u;
                    const std::uint32_t pg = (g * a + 127u) / 255u;
                    const std::uint32_t pb = (b * a + 127u) / 255u;
                    premul[i] = (a << 24) | (pr << 16) | (pg << 8) | pb;
                }
                tid = createTextureFromPixels_(premul.data(), e.w, e.h);
                it = e.tinted.emplace(rgb, tid).first;
            }
            drawImage_(tid >= 0 ? tid : e.baseVhId, x, y, w, h, opacity);
            return;
        }
        drawImage_(it->second >= 0 ? it->second : e.baseVhId, x, y, w, h, opacity);
    }

    float TextWidth(std::string_view s, float scale, int font) override {
        if (vhReady_ && getTextWidthFont_ && !s.empty()) {
            const int face = (font >= 0 && font <= 2) ? font : 0;
            const float emFrac = scale * sv::kEngineTextHeight / sv::kFontLine[face];
            const int vhFont = vhFonts_[face] >= 0 ? vhFonts_[face] : (face == 2 ? 3 : 0);
            const std::string z(s);
            const float w = getTextWidthFont_(z.c_str(), emFrac, vhFont);
            if (w > 0.0f) return w;
        }
        return shvi_.TextWidth(s, scale, font);
    }

    bool TextureLoad(const char* path, std::uint32_t* id) override {
        if (!vhReady_) return shvi_.TextureLoad(path, id);
        if (!path || !id) return false;
        const int vhId = createTexture_(path);
        if (vhId < 0) return false;
        textures_.push_back(TexEntry{vhId, path, false, 0, 0, {}, {}});
        *id = static_cast<std::uint32_t>(textures_.size());
        return true;
    }

private:
    using DrawRectFn = void (*)(float, float, float, float, std::uint32_t);
    using DrawTextFn = void (*)(const char*, float, float, float, std::uint32_t, int);
    using DrawTextFontFn = void (*)(const char*, float, float, float, std::uint32_t, int, int);
    using CreateFontFn = int (*)(const char*, int, BOOL);
    using GetTextWidthFontFn = float (*)(const char*, float, int);
    using CreateTextureFn = int (*)(const char*);
    using CreateTextureFromPixelsFn = int (*)(const std::uint32_t*, int, int);
    using DrawImageFn = void (*)(int, float, float, float, float, float);

    struct TexEntry {
        int baseVhId = -1;
        std::string path;
        bool decoded = false;
        int w = 0, h = 0;
        std::vector<std::uint32_t> straightBgra;
        std::unordered_map<std::uint32_t, int> tinted;
    };

    static void DecodeStraightBgra(const std::string& utf8Path, std::vector<std::uint32_t>* out, int* outW,
                                   int* outH) {
        using Microsoft::WRL::ComPtr;
        if (utf8Path.empty()) return;
        const int n = MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, nullptr, 0);
        if (n <= 1) return;
        std::wstring wpath(static_cast<std::size_t>(n - 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, wpath.data(), n);
        const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool uninit = SUCCEEDED(co);
        if (uninit || co == RPC_E_CHANGED_MODE) {
            ComPtr<IWICImagingFactory> f;
            ComPtr<IWICBitmapDecoder> dec;
            ComPtr<IWICBitmapFrameDecode> frame;
            ComPtr<IWICFormatConverter> conv;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
                SUCCEEDED(f->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                       WICDecodeMetadataCacheOnLoad, &dec)) &&
                SUCCEEDED(dec->GetFrame(0, &frame))) {
                UINT uw = 0, uh = 0;
                if (SUCCEEDED(frame->GetSize(&uw, &uh)) && uw > 0 && uh > 0 && uw <= 4096 && uh <= 4096 &&
                    SUCCEEDED(f->CreateFormatConverter(&conv)) &&
                    SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                               nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                    std::vector<std::uint32_t> px(static_cast<std::size_t>(uw) * uh);
                    if (SUCCEEDED(conv->CopyPixels(nullptr, uw * 4, static_cast<UINT>(px.size() * 4),
                                                   reinterpret_cast<BYTE*>(px.data())))) {
                        *out = std::move(px);
                        *outW = static_cast<int>(uw);
                        *outH = static_cast<int>(uh);
                    }
                }
            }
        }
        if (uninit) CoUninitialize();
    }

    sv::ShviBackend shvi_;
    bool inited_ = false;
    bool vhReady_ = false;
    int vhFonts_[3] = {-1, -1, -1};
    DrawRectFn drawRect_ = nullptr;
    DrawTextFn drawText_ = nullptr;
    DrawTextFontFn drawTextFont_ = nullptr;
    CreateFontFn createFont_ = nullptr;
    GetTextWidthFontFn getTextWidthFont_ = nullptr;
    CreateTextureFn createTexture_ = nullptr;
    CreateTextureFromPixelsFn createTextureFromPixels_ = nullptr;
    DrawImageFn drawImage_ = nullptr;
    std::vector<TexEntry> textures_;
};

HostBackend g_backend;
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
    g_backend.InitHost();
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
