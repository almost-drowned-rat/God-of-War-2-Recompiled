// God of War II's menu lettering for the port's own pages (M4, the maintainer's rule 2026-11-21: a port's menus look
// like its game's). The OPTIONS screen's font, read from the player's disc (R_SHELLU.WAD - the same font in the
// F/G/I/S shells), turned into the engine's GameText masks: the game's own small capitals, its shadow and colours.
#pragma once

#include <ps2host/prompts.h>
#include <ps2host/run.h>

#include <string>
#include <utility>
#include <vector>

namespace gow2 {

// Reads the font once (the disc must be open): `russian` (the game runs in Russian, id 6) the Russian shell's
// (R_SHELLR.WAD: Cyrillic and Latin), else - or when that one is not as measured - the western one. False when
// neither is (another release): MenuText then gives the engine's lettering instead (Liberation Sans Bold).
bool LoadMenuFont(bool russian);
bool MenuFontLoaded();

// The game's colours (its vertex colours doubled: the GS's 0x80 = 1.0): a row, the chosen row, the header.
constexpr u32 kMenuBlue = 0x507AA4, kMenuChosen = 0xA4B8CC, kMenuGold = 0xE6B280, kMenuShadow = 0x06080C;

// A line in the game's lettering, as the OPTIONS screen sets its rows: `x` its left edge (or its right edge with
// `right`) and `y` the small letters' top, both in the game's 512 x 512 PAL frame; `scale` 1 = the rows' size.
// Two GameTexts: the dark shadow (as the game draws it, 1.8 / 2.5 pixels down right), then the letters.
void MenuText(std::vector<ps2host::GameText>& out, const std::string& text, float x, float y, u32 colour,
              bool right = false, float scale = 1.0f);
// Every letter of `text` (UTF-8) is in our lettering (true without the font).
bool MenuTextCovers(const std::string& text);
// The text's width in the 512-wide picture.
float MenuTextWidth(const std::string& text, float scale = 1.0f);
// A DualShock 2 face button (0x4000 cross, 0x1000 triangle, 0x8000 square, else circle) as the game's legends draw
// it: a dark disc, the symbol in its colour; its middle at x, y (frame pixels), `size` across.
void MenuButton(std::vector<ps2host::GameText>& out, unsigned button, float x, float y, float size);
// A prompt icon (ps2host/prompts.h) as MenuButton places its disc: its middle at x, y, `size` the disc's (the icon a
// little larger: it carries its own margin).
void MenuIcon(std::vector<ps2host::GameText>& out, const ps2host::prompts::Icon& icon, float x, float y, float size);
// The game's button legend: "<button> = <word>" pairs centred on the line whose small letters' top is `y`.
void MenuLegend(std::vector<ps2host::GameText>& out, const std::vector<std::pair<unsigned, std::string>>& items,
                float y, u32 colour);
// The game's wide picture squeezes its letters (16:9: 0.75 - (4/3) / the shape): ours the same, 1 for 4:3.
void SetMenuSqueeze(float squeeze);
float MenuSqueeze();
// The texts to the engine (ps2host::SetGameTexts), in a wide picture pressed into its 4:3 middle as the game's UI.
void ShowMenuTexts(std::vector<ps2host::GameText> texts);

}  // namespace gow2
