// God of War II's menu lettering for the port's pages (menu_font.h; docs/FINDINGS.md "M4: the game's menus").
//
// The OPTIONS screen draws its words as textured strips from one 256 x 256 PSMT4 atlas (white with a 16-step alpha
// CLUT) - in the shell WAD at +0x480128 (linear, as uploaded), its CLUT at +0x488168. Each glyph is a part of the
// shell's mesh (MDL_Shell?_0: a quad, its UVs in atlas pixels x 16, its corners' positions about 33 units a pixel
// from the baseline); the FLP font gives per glyph its mesh part and advance, and its char -> glyph table.
// - The western shells (R_SHELLU.WAD; identical in F/G/I/S): 132 glyphs, the table 256 u16 by Latin-1 - the
//   accented letters of all five western languages among them (À-Ü, ß, à-ü, Ç Ñ).
// - The Russian shell (R_SHELLR.WAD, the game's language id 6): 127 glyphs, the table a Unicode code per glyph -
//   the Cyrillic letters that look like Latin ones (А В Е К М Н О Р С Т Х and their small capitals) are not in it:
//   the game writes them with the Latin glyphs, and so do we.
// Both: each glyph's box and height from its mesh part (2026-12-01 for the western one too; before, 78 letters were
// read off the atlas by hand). The atlas maps 1:1 onto the frame's lines vertically and 3:4 horizontally (the
// 512-wide frame). Read from the player's disc by content, checked by hashes.
#include "menu_font.h"

#include <ps2host/disc.h>
#include <ps2host/prompts.h>
#include <ps2host/run.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace gow2 {
namespace {

constexpr u32 kAtlasAt = 0x480128, kClutAt = 0x488168, kMeshAt = 0x4882F0;
// A shell's font: its WAD, the mesh's size, the FLP node's data and size, FNV-1a of atlas + CLUT + mesh and of the FLP.
struct ShellFont {
    const char* wad;
    u32 mesh_size, flp_at, flp_size, atlas_mesh_hash, flp_hash;
};
constexpr ShellFont kWestern = {"R_SHELLU.WAD", 0x14D90, 0x49D6B0, 0x1E91F, 0x4F648F8Bu, 0x74D9B9AFu};
constexpr ShellFont kRussian = {"R_SHELLR.WAD", 0x14910, 0x49D230, 0x1E7C8, 0xDE1B98C1u, 0x1352EC1Cu};
constexpr float kAdvanceScale = 0.0222f / 0.75f;   // atlas pixels per advance unit (measured on the rows)
constexpr float kUnitsPerPixel = 33.0f;            // the western mesh's position units per atlas pixel
constexpr float kAtlasToFrameX = 0.75f;            // atlas pixels -> the 512-wide frame's
float g_squeeze = 1.0f;                            // SetMenuSqueeze: the game's wide picture's 0.75
constexpr float kShadowX = 1.8f, kShadowY = 2.5f;  // the game's shadow, frame pixels
// The picture shown: the PAL disc's whole 512-line frame (engine 176cbaa shows all of it - before, its top 448).
// Every y here is a frame line from the top, so the places measured on 448-line dumps hold as they were.
constexpr float kFrameLines = 512.0f;

// The Cyrillic letters the Russian font leaves to the Latin glyphs (capitals, then the small capitals).
struct Fold {
    u32 from, to;
};
constexpr Fold kFolds[] = {
    {0x410, 'A'}, {0x412, 'B'}, {0x415, 'E'}, {0x41A, 'K'}, {0x41C, 'M'}, {0x41D, 'H'}, {0x41E, 'O'}, {0x420, 'P'},
    {0x421, 'C'}, {0x422, 'T'}, {0x425, 'X'},
    {0x430, 'a'}, {0x432, 'b'}, {0x435, 'e'}, {0x43A, 'k'}, {0x43C, 'm'}, {0x43D, 'h'}, {0x43E, 'o'}, {0x440, 'p'},
    {0x441, 'c'}, {0x442, 't'}, {0x445, 'x'},
};

// A character as drawn: its atlas rows y0..y1 and columns x0..x1, put `top` atlas pixels below the small letters'
// top and `dx` right of the pen; `ink` false for a space (an advance only).
struct Glyph {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int top = 0, dx = 0;
    float advance = 0.0f;
    bool ink = false;
};

struct Font {
    bool loaded = false;
    std::vector<u8> alpha;                     // 256 x 256, 0..255
    std::unordered_map<u32, Glyph> glyphs;      // by Unicode code
};
Font g_font;

u32 Fnv(const u8* p, std::size_t n) {
    u32 h = 0x811C9DC5u;
    for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x01000193u;
    return h;
}

// UTF-8 to Unicode codes (a broken sequence's bytes dropped).
std::vector<u32> Codes(const std::string& s) {
    std::vector<u32> out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const u8 b = u8(s[i]);
        int more = 0;
        u32 cp = b;
        if (b < 0x80) {
            more = 0;
        } else if ((b & 0xE0) == 0xC0) {
            more = 1, cp = b & 0x1Fu;
        } else if ((b & 0xF0) == 0xE0) {
            more = 2, cp = b & 0x0Fu;
        } else if ((b & 0xF8) == 0xF0) {
            more = 3, cp = b & 0x07u;
        } else {
            continue;
        }
        bool ok = i + more < s.size();
        for (int k = 1; ok && k <= more; ++k) {
            const u8 n = u8(s[i + k]);
            if ((n & 0xC0) != 0x80) ok = false;
            cp = (cp << 6) | (n & 0x3Fu);
        }
        if (ok) out.push_back(cp);
        i += std::size_t(more);
    }
    return out;
}

// A code's glyph, or a stand-in from kFolds; null when the font has neither.
const Glyph* Find(u32 cp) {
    auto it = g_font.glyphs.find(cp);
    if (it != g_font.glyphs.end()) return &it->second;
    for (const Fold& f : kFolds)
        if (f.from == cp) {
            it = g_font.glyphs.find(f.to);
            return it != g_font.glyphs.end() ? &it->second : nullptr;
        }
    return nullptr;
}

// A shell WAD's file from GODOFWAR.TOC / PART1.PAK: its sectors from `from` to `to` (WAD offsets), indexed by WAD
// offset through the returned pointer's base (`at`).
bool ReadShell(const char* name, u32 from, u32 to, std::vector<u8>* part, const u8** at) {
    ps2host::Disc& disc = ps2host::GuestDisc();
    std::vector<u8> toc;
    ps2host::Disc::File part1;
    if (!disc.ReadFile("GODOFWAR.TOC", &toc) || !disc.Find("PART1.PAK", &part1) || toc.size() < 4) {
        std::fprintf(stderr, "[menu] font: no GODOFWAR.TOC / PART1.PAK - the engine's lettering\n");
        return false;
    }
    // GODOFWAR.TOC: u32 n, n x {name[24], size, count, index}, then the u32 locations (< 10,000,000: PART1).
    u32 n = 0;
    std::memcpy(&n, toc.data(), 4);
    u32 location = 0xFFFFFFFFu, size = 0;
    const std::size_t table = 4 + std::size_t(n) * 36;
    for (u32 i = 0; i < n && 4 + (i + 1) * 36 <= toc.size(); ++i) {
        const u8* e = toc.data() + 4 + i * 36;
        if (std::strncmp(reinterpret_cast<const char*>(e), name, 24) != 0) continue;
        u32 index = 0;
        std::memcpy(&size, e + 24, 4);
        std::memcpy(&index, e + 32, 4);
        if (table + (std::size_t(index) + 1) * 4 <= toc.size()) std::memcpy(&location, toc.data() + table + index * 4, 4);
        break;
    }
    if (location >= 10000000u || size < to) {
        std::fprintf(stderr, "[menu] font: %s not in PART1 - the engine's lettering\n", name);
        return false;
    }
    const u32 first = from / 2048, last = (to + 2047) / 2048;
    part->assign(std::size_t(last - first) * 2048, 0);
    if (!disc.Read(part1.lsn + location + first, last - first, part->data())) return false;
    *at = part->data() - std::size_t(first) * 2048;
    return true;
}

void ReadAtlas(const u8* at) {
    u8 clut[16];
    for (int i = 0; i < 16; ++i) clut[i] = u8(std::min(255, at[kClutAt + i * 4 + 3] * 2));
    g_font.alpha.assign(256 * 256, 0);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            const u8 b = at[kAtlasAt + y * 128 + x / 2];
            g_font.alpha[std::size_t(y) * 256 + x] = clut[(x & 1) ? (b >> 4) : (b & 15)];
        }
}

bool LoadShellFont(const ShellFont& s) {
    std::vector<u8> part;
    const u8* at = nullptr;
    if (!ReadShell(s.wad, kAtlasAt, s.flp_at + s.flp_size, &part, &at)) return false;
    if (Fnv(at + kAtlasAt, kMeshAt + s.mesh_size - kAtlasAt) != s.atlas_mesh_hash ||
        Fnv(at + s.flp_at, s.flp_size) != s.flp_hash) {
        std::fprintf(stderr, "[menu] font: %s differs from the measured one\n", s.wad);
        return false;
    }
    ReadAtlas(at);
    auto u16at = [](const u8* p) { u16 v; std::memcpy(&v, p, 2); return v; };
    auto u32at = [](const u8* p) { u32 v; std::memcpy(&v, p, 4); return v; };
    // The FLP: counts at +0x38 (global handlers, meshes, fonts); after the header the handlers (4 bytes each), the
    // meshes ({.., u16 parts} + 8 a part), then the font: 0x24 bytes (+0x10 glyphs, +0x20 flags), per glyph {..,
    // u16 mesh part, u16 n} + 8 a part, the advances (u16 each, to 4), then the codes: flags 1 a 256-entry table
    // char -> glyph (the western, Latin-1), else a u16 code a glyph (the Russian, Unicode).
    const u8* f = at + s.flp_at;
    const u32 handlers = u32at(f + 0x38), meshes = u32at(f + 0x3C);
    u32 o = 0x5C + 4 * handlers;
    u32 parts = 0;
    for (u32 i = 0; i < meshes; ++i, o += 8) parts += u16at(f + o + 6);
    o += 8 * parts;
    const u32 count = u32at(f + o + 0x10), flags = u16at(f + o + 0x20);
    o += 0x24;
    if (count == 0 || count > 256) {
        std::fprintf(stderr, "[menu] font: %s's font not as measured\n", s.wad);
        return false;
    }
    std::vector<u16> part_of(count);
    parts = 0;
    for (u32 g = 0; g < count; ++g, o += 8) {
        part_of[g] = u16at(f + o + 4);
        parts += u16at(f + o + 6);
    }
    o += 8 * parts;
    const u32 advances = o;
    o = (o + 2 * count + 3) & ~3u;
    const u32 codes = o;
    // The mesh: u32 parts at +8, their offsets from +0x18; in a part the UV unpack (VIF V2-16, 4 corners, 0x6504..)
    // and the positions' (V4-16, 0x6D04..) within its first 0xE0 bytes.
    const u8* m = at + kMeshAt;
    const u32 nparts = u32at(m + 8);
    struct Quad {
        float u0, v0, u1, v1;   // atlas pixels
        int py0, py1, px0;      // position units
    };
    auto quad = [&](u32 p, Quad* q) {
        if (p >= nparts || 0x18 + 4 * p + 4 > s.mesh_size) return false;
        const u32 from = u32at(m + 0x18 + 4 * p);
        const u8* uv = nullptr;
        const u8* pos = nullptr;
        for (u32 i = from + 0x70; i + 2 + 32 <= from + 0xE0 && i + 2 + 32 <= s.mesh_size; ++i) {
            if (!uv && m[i] == 0x04 && m[i + 1] == 0x65) uv = m + i + 2;
            else if (uv && m[i] == 0x04 && m[i + 1] == 0x6D) { pos = m + i + 2; break; }
        }
        if (!uv || !pos) return false;
        q->u0 = q->v0 = 1e9f, q->u1 = q->v1 = -1e9f;
        q->py0 = q->px0 = 1 << 30, q->py1 = -(1 << 30);
        for (int k = 0; k < 4; ++k) {
            const float u = u16at(uv + 4 * k) / 16.0f, v = u16at(uv + 4 * k + 2) / 16.0f;
            q->u0 = std::min(q->u0, u), q->u1 = std::max(q->u1, u);
            q->v0 = std::min(q->v0, v), q->v1 = std::max(q->v1, v);
            const int px = s16(u16at(pos + 8 * k)), py = s16(u16at(pos + 8 * k + 2));
            q->px0 = std::min(q->px0, px);
            q->py0 = std::min(q->py0, py), q->py1 = std::max(q->py1, py);
        }
        return true;
    };
    // Position units per atlas pixel: the boxes' heights against their UVs' (one pixel more: the half-pixel inset).
    std::vector<float> ratios;
    for (u32 g = 0; g < count; ++g) {
        Quad q;
        if (quad(part_of[g], &q) && q.v1 - q.v0 > 5.0f) ratios.push_back(float(q.py1 - q.py0) / (q.v1 - q.v0 + 1.0f));
    }
    if (ratios.empty()) return false;
    std::nth_element(ratios.begin(), ratios.begin() + ratios.size() / 2, ratios.end());
    const float upp = ratios[ratios.size() / 2];
    auto place = [&](u32 cp, u32 g) {
        Glyph& out = g_font.glyphs[cp];
        out.advance = u16at(f + advances + 2 * g) * kAdvanceScale * kUnitsPerPixel / upp;
        Quad q;
        if (cp == ' ' || !quad(part_of[g], &q) || q.u1 <= q.u0) return;
        out.x0 = int(std::floor(q.u0)), out.x1 = int(std::ceil(q.u1));
        out.y0 = int(std::floor(q.v0)), out.y1 = int(std::ceil(q.v1));
        // Its top from the baseline, against the small letters' (15 pixels above it).
        out.top = int(std::lround(q.py0 / upp)) + 15;
        out.dx = int(std::lround(q.px0 / upp));
        out.ink = true;
    };
    if (flags & 1) {
        for (u32 c = 0; c < 256; ++c)
            if (const u32 g = u16at(f + codes + 2 * c); g < count) place(c, g);
    } else {
        for (u32 g = 0; g < count; ++g) place(u16at(f + codes + 2 * g), g);
    }
    std::fprintf(stderr, "[menu] font: the game's menu lettering from %s (%u glyphs, %.1f units a pixel)\n", s.wad,
                 count, double(upp));
    return true;
}

}  // namespace

bool MenuFontLoaded() { return g_font.loaded; }

bool LoadMenuFont(bool russian) {
    if (g_font.loaded) return true;
    if (russian && LoadShellFont(kRussian)) {
        g_font.loaded = true;
        return true;
    }
    g_font = Font{};
    g_font.loaded = LoadShellFont(kWestern);
    if (!g_font.loaded) g_font = Font{};
    return g_font.loaded;
}

float MenuTextWidth(const std::string& text, float scale) {
    float pen = 0.0f;
    for (u32 cp : Codes(text))
        if (const Glyph* g = Find(cp)) pen += g->advance;
    return pen * kAtlasToFrameX * g_squeeze * scale;
}

// The 4:3 UI centred in a wide picture (his wish 2026-12-13, overrides.cpp UiPath1Filter for the game's own): our
// texts laid out as in the 4:3 frame (no letter squeeze) and the whole layout then pressed into the middle by the
// same factor (ShowMenuTexts) - every alignment stays as in 4:3. PS2HOST_UI_CENTRE=0: the squeeze as before.
float g_centre = 1.0f;
bool UiCentring() {
    static const bool on = [] {
        const char* e = std::getenv("PS2HOST_UI_CENTRE");
        return !(e && e[0] == '0');
    }();
    return on;
}

void SetMenuSqueeze(float squeeze) {
    g_centre = UiCentring() ? squeeze : 1.0f;
    g_squeeze = UiCentring() ? 1.0f : squeeze;
}
float MenuSqueeze() { return g_squeeze; }

void ShowMenuTexts(std::vector<ps2host::GameText> texts) {
    if (g_centre < 1.0f)
        for (ps2host::GameText& t : texts) {
            t.x = 0.5f + (t.x - 0.5f) * g_centre;
            t.width *= g_centre;
        }
    ps2host::SetGameTexts(std::move(texts));
}

bool MenuTextCovers(const std::string& text) {
    if (!g_font.loaded) return true;
    for (u32 cp : Codes(text)) {
        if (cp == ' ') continue;
        const Glyph* g = Find(cp);
        if (!g || !g->ink) return false;
    }
    return true;
}

void MenuText(std::vector<ps2host::GameText>& out, const std::string& text, float x, float y, u32 colour, bool right,
              float scale) {
    if (!g_font.loaded) {
        // The engine's lettering in the game's colours (the small letters' height ~15 of 448).
        ps2host::GameText t;
        t.text = text;
        t.x = (right ? x : x) / 512.0f;
        t.y = (y - 4.0f * scale) / kFrameLines;
        t.height = 19.0f * scale / kFrameLines;
        t.colour = colour;
        t.right = right;
        out.push_back(t);
        return;
    }
    // The line's mask in atlas pixels: rows from 10 above the small letters' top (a capital's is 4 above, an accented
    // one's - Ä, Ё - 10) to the deepest tail.
    constexpr int kAbove = 10, kRows = 42;
    float pen = 0.0f;
    std::vector<std::pair<int, const Glyph*>> placed;   // pen x (rounded) per glyph
    for (u32 cp : Codes(text)) {
        const Glyph* g = Find(cp);
        if (!g) continue;
        if (g->ink) placed.push_back({int(std::lround(pen)) + g->dx, g});
        pen += g->advance;
    }
    int width = int(std::ceil(pen)) + 8;
    for (const auto& [px, g] : placed) width = std::max(width, px + (g->x1 - g->x0) + 1);
    std::vector<u8> mask(std::size_t(width) * kRows, 0);
    for (const auto& [px, g] : placed) {
        const int top = kAbove + g->top;
        for (int yy = g->y0; yy < g->y1; ++yy) {
            const int my = top + yy - g->y0;
            if (my < 0 || my >= kRows || yy < 0 || yy >= 256) continue;
            for (int xx = g->x0; xx < g->x1; ++xx) {
                const int mx = px + xx - g->x0;
                if (mx < 0 || mx >= width || xx < 0 || xx >= 256) continue;
                u8& m = mask[std::size_t(my) * width + mx];
                m = std::max(m, g_font.alpha[std::size_t(yy) * 256 + xx]);
            }
        }
    }
    const float w = width * kAtlasToFrameX * g_squeeze * scale, h = kRows * scale;
    const float left = right ? x - pen * kAtlasToFrameX * g_squeeze * scale : x;
    const float top = y - kAbove * scale;
    ps2host::GameText g;
    g.mask = std::move(mask);
    g.mask_w = u32(width);
    g.mask_h = u32(kRows);
    g.width = w / 512.0f;
    g.height = h / kFrameLines;
    ps2host::GameText shadow = g;
    shadow.x = (left + kShadowX * g_squeeze * scale) / 512.0f;
    shadow.y = (top + kShadowY * scale) / kFrameLines;
    shadow.colour = kMenuShadow;
    g.x = left / 512.0f;
    g.y = top / kFrameLines;
    g.colour = colour;
    out.push_back(std::move(shadow));
    out.push_back(std::move(g));
}

// A DualShock 2 face button as the game's legends draw it (a dark disc, the symbol in its colour), its middle at
// x, y in frame pixels, `size` across.
void MenuIcon(std::vector<ps2host::GameText>& out, const ps2host::prompts::Icon& icon, float x, float y, float size) {
    const float side = size * 1.6f, w = side * g_squeeze;
    ps2host::GameText g;
    g.image = icon.rgba;
    g.image_w = icon.width;
    g.image_h = icon.height;
    g.x = (x - w / 2) / 512.0f;
    g.y = (y - side / 2) / kFrameLines;
    g.width = w / 512.0f;
    g.height = side / kFrameLines;
    out.push_back(std::move(g));
}

void MenuButton(std::vector<ps2host::GameText>& out, unsigned button, float x, float y, float size) {
    // Keyboard & mouse in use (Option P prompts, the maintainer 2026-12-09): the bound key's or mouse button's icon
    // instead of the pad's symbol - a little larger than the disc (the icons carry their own margin).
    int input = 0;
    while (input < 16 && (button >> input) != 1u) ++input;
    if (const ps2host::prompts::Icon* icon = input < 16 ? ps2host::prompts::IconFor(input) : nullptr) {
        MenuIcon(out, *icon, x, y, size);
        return;
    }
    constexpr u32 n = 32;
    std::vector<u8> disc(n * n, 0), symbol(n * n, 0);
    const float c = (n - 1) / 2.0f;
    auto set = [&](std::vector<u8>& m, float fx, float fy, float a) {
        const int ix = int(std::lround(fx)), iy = int(std::lround(fy));
        if (ix >= 0 && iy >= 0 && ix < int(n) && iy < int(n)) m[std::size_t(iy) * n + ix] = std::max<u8>(m[std::size_t(iy) * n + ix], u8(a));
    };
    for (u32 yy = 0; yy < n; ++yy)
        for (u32 xx = 0; xx < n; ++xx) {
            const float d = std::hypot(xx - c, yy - c);
            disc[yy * n + xx] = u8(std::clamp((c + 0.5f - d) * 255.0f, 0.0f, 255.0f));
        }
    // The symbol: lines 2.2 px wide, drawn as dense points.
    auto line = [&](float x0, float y0, float x1, float y1) {
        const int steps = 64;
        for (int i = 0; i <= steps; ++i) {
            const float t = float(i) / steps, px = x0 + (x1 - x0) * t, py = y0 + (y1 - y0) * t;
            for (float ox = -1.1f; ox <= 1.1f; ox += 0.5f)
                for (float oy = -1.1f; oy <= 1.1f; oy += 0.5f) set(symbol, px + ox, py + oy, 255.0f);
        }
    };
    const float r = n * 0.25f;
    u32 colour = 0xFFFFFF;
    if (button == 0x4000u) {            // cross
        line(c - r, c - r, c + r, c + r);
        line(c - r, c + r, c + r, c - r);
        colour = 0x7C9CE0;
    } else if (button == 0x1000u) {     // triangle
        const float h = r * 1.1f;
        line(c, c - h, c - h, c + h * 0.7f);
        line(c, c - h, c + h, c + h * 0.7f);
        line(c - h, c + h * 0.7f, c + h, c + h * 0.7f);
        colour = 0x40C8A0;
    } else if (button == 0x8000u) {     // square
        line(c - r, c - r, c + r, c - r);
        line(c + r, c - r, c + r, c + r);
        line(c + r, c + r, c - r, c + r);
        line(c - r, c + r, c - r, c - r);
        colour = 0xE07CB0;
    } else {                            // circle
        for (int i = 0; i < 64; ++i) {
            const float a0 = 6.2831853f * i / 64, a1 = 6.2831853f * (i + 1) / 64;
            line(c + r * std::cos(a0), c + r * std::sin(a0), c + r * std::cos(a1), c + r * std::sin(a1));
        }
        colour = 0xE07C5C;
    }
    const float w = size * g_squeeze;
    for (int part = 0; part < 2; ++part) {
        ps2host::GameText g;
        g.mask = part == 0 ? disc : symbol;
        g.mask_w = n;
        g.mask_h = n;
        g.x = (x - w / 2) / 512.0f;
        g.y = (y - size / 2) / kFrameLines;
        g.width = w / 512.0f;
        g.height = size / kFrameLines;
        g.colour = part == 0 ? 0x3A3E46 : colour;   // the disc a dark grey, as the game's legend icons
        out.push_back(std::move(g));
    }
}

void MenuLegend(std::vector<ps2host::GameText>& out, const std::vector<std::pair<unsigned, std::string>>& items,
                float y, u32 colour) {
    // As the game's: "<button> = <word>" pairs in its smaller letters (0.75 of a row's), centred on the line, 28
    // frame pixels apart; the icon as tall as a capital.
    constexpr float kScale = 0.75f, kIcon = 14.0f, kGap = 28.0f;
    std::vector<float> widths;
    float total = 0;
    for (const auto& [button, word] : items) {
        widths.push_back(kIcon * g_squeeze + 3.0f + MenuTextWidth("= " + word, kScale));
        total += widths.back();
    }
    total += kGap * float(items.size() > 0 ? items.size() - 1 : 0);
    float x = 256.0f - total / 2;
    for (std::size_t i = 0; i < items.size(); ++i) {
        MenuButton(out, items[i].first, x + kIcon * g_squeeze / 2, y + 3.0f, kIcon);
        MenuText(out, "= " + items[i].second, x + kIcon * g_squeeze + 3.0f, y, colour, false, kScale);
        x += widths[i] + kGap;
    }
}

}  // namespace gow2
