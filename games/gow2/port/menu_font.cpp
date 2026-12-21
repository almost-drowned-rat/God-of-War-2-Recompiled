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
// Both: each glyph's box and height from its mesh part. The atlas maps 1:1 onto the frame's lines vertically and 3:4
// horizontally (the 512-wide frame). Read from the player's disc by content, checked by hashes.
//
// The reading and the drawing are the toolkit's since 12-14 (ps2host::flp::MenuFont, flp_font.h - taken out of this
// file for God of War's port, consolidation C.3); what stays here is God of War II's: where the font is in its shell
// WADs, their hashes, the Russian folds, and this port's names for the calls.
#include "menu_font.h"

#include <ps2host/flp_font.h>

#include <cstdlib>

namespace gow2 {
namespace {

ps2host::flp::MenuFont g_font;

// A shell's font: its WAD, the mesh's size, the FLP node's data and size, FNV-1a of atlas + CLUT + mesh and of the FLP.
ps2host::flp::FontSource Shell(bool russian) {
    ps2host::flp::FontSource s;
    s.atlas_at = 0x480128;
    s.clut_at = 0x488168;
    s.mesh_at = 0x4882F0;
    if (russian) {
        s.wad = "R_SHELLR.WAD";
        s.mesh_size = 0x14910, s.flp_at = 0x49D230, s.flp_size = 0x1E7C8;
        s.atlas_mesh_hash = 0xDE1B98C1u, s.flp_hash = 0x1352EC1Cu;
    } else {
        s.wad = "R_SHELLU.WAD";
        s.mesh_size = 0x14D90, s.flp_at = 0x49D6B0, s.flp_size = 0x1E91F;
        s.atlas_mesh_hash = 0x4F648F8Bu, s.flp_hash = 0x74D9B9AFu;
    }
    return s;
}

// The numbers measured on the OPTIONS rows (FontStyle's defaults are this game's) and the Cyrillic letters the
// Russian font leaves to the Latin glyphs (capitals, then the small capitals).
ps2host::flp::FontStyle Style() {
    ps2host::flp::FontStyle st;
    st.shadow_colour = kMenuShadow;
    st.folds = {
        {0x410, 'A'}, {0x412, 'B'}, {0x415, 'E'}, {0x41A, 'K'}, {0x41C, 'M'}, {0x41D, 'H'}, {0x41E, 'O'},
        {0x420, 'P'}, {0x421, 'C'}, {0x422, 'T'}, {0x425, 'X'},
        {0x430, 'a'}, {0x432, 'b'}, {0x435, 'e'}, {0x43A, 'k'}, {0x43C, 'm'}, {0x43D, 'h'}, {0x43E, 'o'},
        {0x440, 'p'}, {0x441, 'c'}, {0x442, 't'}, {0x445, 'x'},
    };
    return st;
}

// The 4:3 UI centred in a wide picture (his wish 2026-12-13, overrides.cpp UiPath1Filter for the game's own): our
// texts laid out as in the 4:3 frame and the whole layout pressed into the middle (ShowMenuTexts) - every alignment
// stays as in 4:3. PS2HOST_UI_CENTRE=0: the letters squeezed in place, as before.
bool UiCentring() {
    static const bool on = [] {
        const char* e = std::getenv("PS2HOST_UI_CENTRE");
        return !(e && e[0] == '0');
    }();
    return on;
}

}  // namespace

bool MenuFontLoaded() { return g_font.Loaded(); }

bool LoadMenuFont(bool russian) {
    if (g_font.Loaded()) return true;
    if (russian && g_font.Load(Shell(true), Style())) return true;
    return g_font.Load(Shell(false), Style());
}

float MenuTextWidth(const std::string& text, float scale) { return g_font.Width(text, scale); }

void SetMenuSqueeze(float squeeze) { g_font.SetSqueeze(squeeze, UiCentring()); }
float MenuSqueeze() { return g_font.Squeeze(); }

void ShowMenuTexts(std::vector<ps2host::GameText> texts) { g_font.Show(std::move(texts)); }

bool MenuTextCovers(const std::string& text) { return g_font.Covers(text); }

void MenuText(std::vector<ps2host::GameText>& out, const std::string& text, float x, float y, u32 colour, bool right,
              float scale) {
    g_font.Text(out, text, x, y, colour, right, scale);
}

void MenuIcon(std::vector<ps2host::GameText>& out, const ps2host::prompts::Icon& icon, float x, float y, float size) {
    g_font.Icon(out, icon, x, y, size);
}

void MenuButton(std::vector<ps2host::GameText>& out, unsigned button, float x, float y, float size) {
    g_font.Button(out, button, x, y, size);
}

void MenuLegend(std::vector<ps2host::GameText>& out, const std::vector<std::pair<unsigned, std::string>>& items,
                float y, u32 colour) {
    g_font.Legend(out, items, y, colour);
}

}  // namespace gow2
