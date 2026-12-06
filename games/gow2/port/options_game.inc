// ---- the game's OPTIONS, ours (the maintainer 2026-11-26): the same pages on the title and in the pause ----
// (Included by options_page.cpp inside its unnamed namespace: it uses that file's movie helpers.)
// OPTIONS: Hints/Tutorials, Sound Options >, Controls >, Language, Recomp Options >. SOUND OPTIONS: Music Volume,
// SFX Volume, Sound Mode. CONTROLS: Controller Display > (the game's page), Flight Controls, Vibration, Button
// Mapping > (the engine's page). No "Return to ..." rows: Triangle goes back, Square sets a line to its default.
// The game's options are ints in its game object (*0x2D7F74), bound to the movies' PS2_ variables (0x1E19E8 from
// 0x1E3B68 on: +0x3A4 MusicVolume 0-10, +0x3A8 SoundVolume 0-10, +0x3AC Vibration 0/1, +0x3B0 InvertPegasus 0/1,
// +0x3BC SoundMode 0-2, +0x3C0 ShowMsgTips 0-3): read there, set through the movie's set-variable as the game's
// own rows do (PressLeft / PressRight), so whatever the game does on a change still happens. Its rows (and its
// button legend) are hidden while ours stand in their place, its pad held.
// kGRestart: RESTART NEEDED (the maintainer 2026-12-06: a language change should ask for a restart as in ZOE) -
// leaving OPTIONS while LANGUAGE differs from how this run began asks RESTART NOW / LATER, as ZOE's pages do.
enum GPage { kGTop, kGSound, kGControls, kGRestart };
enum class GKind { kValue, kBar, kPage, kLanguage, kGamePage, kRecomp, kMapping, kRestartNow, kRestartLater };
struct GValue {
    int id;                 // the game's text id (0: none)
    const char* english;
    int nth = 0;            // the id's nth words: 4166 holds None, Hints Only, Tutorials Only, Both one after another
};
struct GLine {
    GKind kind;
    int id;                 // the label's text id (the game's words end with ':' where a value follows)
    const char* english;
    const char* var;        // kValue / kBar: the PS2_ variable
    u32 field;              // its place in the game object
    int count;              // kValue: values 0 .. count-1; kBar: 0 .. count
    int dflt;               // the game's default (0x1E3B88...: volumes 10, vibration and flight 1, hints 3)
    const GValue* values;
    int page;               // kPage: which
};
constexpr GValue kTips[] = {{4166, "None", 0}, {4166, "Hints Only", 1}, {4166, "Tutorials Only", 2}, {4166, "Both", 3}};
constexpr GValue kModes[] = {{4152, "Mono"}, {4153, "Stereo"}, {4154, "Surround"}};
constexpr GValue kFlight[] = {{4163, "Normal"}, {4164, "Inverted"}};
constexpr GValue kOnOff[] = {{4002, "Off"}, {4001, "On"}};
const std::vector<GLine>& GLines(int page) {
    static const std::vector<GLine> kTop = {
        {GKind::kValue, 4165, "Hints/Tutorials:", "PS2_ShowMsgTips", 0x3C0, 4, 3, kTips, 0},
        {GKind::kPage, 0, "Sound Options", nullptr, 0, 0, 0, nullptr, kGSound},
        {GKind::kPage, 0, "Controls", nullptr, 0, 0, 0, nullptr, kGControls},
        {GKind::kLanguage, 0, "Language:", nullptr, 0, 0, 0, nullptr, 0},
        {GKind::kRecomp, 0, "Recomp Options", nullptr, 0, 0, 0, nullptr, 0}};
    static const std::vector<GLine> kSound = {
        {GKind::kBar, 4156, "Music Volume", "PS2_MusicVolume", 0x3A4, 10, 10, nullptr, 0},
        {GKind::kBar, 4155, "SFX Volume", "PS2_SoundVolume", 0x3A8, 10, 10, nullptr, 0},
        {GKind::kValue, 4151, "Sound Mode:", "PS2_SoundMode", 0x3BC, 3, 1, kModes, 0}};
    static const std::vector<GLine> kControls = {
        {GKind::kGamePage, 4150, "Controller Display", nullptr, 0, 0, 0, nullptr, 0},
        {GKind::kValue, 4162, "Flight Controls:", "PS2_InvertPegasus", 0x3B0, 2, 1, kFlight, 0},
        {GKind::kValue, 4160, "Vibration:", "PS2_Vibration", 0x3AC, 2, 1, kOnOff, 0},
        {GKind::kMapping, 0, "Button Mapping", nullptr, 0, 0, 0, nullptr, 0}};
    static const std::vector<GLine> kRestart = {
        {GKind::kRestartNow, 0, "Restart Now", nullptr, 0, 0, 0, nullptr, 0},
        {GKind::kRestartLater, 0, "Later", nullptr, 0, 0, 0, nullptr, 0}};
    return page == kGSound ? kSound : page == kGControls ? kControls : page == kGRestart ? kRestart : kTop;
}
const char* GPageName(int page) {
    return page == kGSound ? "Sound Options" : page == kGControls ? "Controls" : page == kGRestart ? "Restart Needed" : "";
}

constexpr u32 kGameObjectPtr = 0x002D7F74u;   // the game object (its options at +0x3A4...)
Screen* g_go = nullptr;     // the screen our OPTIONS stand on (nullptr: none)
int g_go_page = kGTop, g_go_row = 0;
bool g_go_away = false;     // on a page of the game's (Controller Display) or leaving: back when it sets its row 1
bool g_go_return_controls = false;   // back from Controller Display: on CONTROLS
std::string g_language_at_start;   // LANGUAGE as this run began (its note while it differs)

int GameOption(const GLine& l) {
    const u32 object = G32(kGameObjectPtr);
    if (!object || object >= 0x02000000u) return l.dflt;
    return int(G32(object + l.field));
}

void SetGameOption(lifted::Context& c, const Screen& s, const GLine& l, int v) {
    char digits[8];
    std::snprintf(digits, sizeof digits, "%d", v);
    const u32 name = PoolString(s.movie, l.var), value = PoolString(s.movie, digits);
    if (name && value && s.inst) {
        SetVar(c, s.inst, name, value);
    } else {
        // Not in this movie's pool: the game object's field itself.
        const u32 object = G32(kGameObjectPtr);
        if (object && object < 0x02000000u) generated::Write32(object + l.field, u32(v));
    }
}

std::string LanguageValue() {
    const std::string v = ps2host::Setting("game_language", "");
    for (const auto& l : kLanguages)
        if (v == l.code) return MenuTextCovers(l.name) ? std::string(l.name) : std::string("Russkij");
        // (Only Русский can miss: the western shells' font has no Cyrillic.)
    return "System";
}

void StepLanguage(int step) {
    const std::string v = ps2host::Setting("game_language", "");
    const int n = int(sizeof kLanguages / sizeof kLanguages[0]);
    int i = -1;     // -1: System
    for (int k = 0; k < n; ++k)
        if (v == kLanguages[k].code) i = k;
    i = (i + 1 + step + (n + 1)) % (n + 1) - 1;
    ps2host::SetSetting("game_language", i < 0 ? std::string() : std::string(kLanguages[i].code));
}

std::string GValueWords(const GLine& l) {
    if (l.kind == GKind::kLanguage) return LanguageValue();
    if (l.kind != GKind::kValue) return "";
    const int v = std::clamp(GameOption(l), 0, l.count - 1);
    return GameWords(l.values[v].id, l.values[v].english, l.values[v].nth);
}

constexpr float kLegendY = 462.0f;  // the game's legend line ("<triangle> = Back"; the 512-line frame)

// The rows' first place and step per screen (measured: build/m1_frames_pause_opt, the title's OPTIONS).
float GoFirstRow(const Screen& s) { return kFirstRow + (s.pause ? kPauseRowsLower : 0.0f); }

void DrawBar(std::vector<ps2host::GameText>& out, float right, float y, int v, int max, u32 colour) {
    // The game's volume bar: a thin line from the left to the value, its end a short upright (measured on the
    // title's OPTIONS: 88 frame pixels long, 2 high, the upright 8).
    constexpr float kLength = 88.0f;
    const float left = right - kLength;
    const float to = left + kLength * float(v) / float(max);
    const u32 w = 96, h = 12;
    std::vector<u8> mask(std::size_t(w) * h, 0);
    for (u32 x = 0; x < w; ++x) {
        const float fx = left + (kLength + 2.0f) * float(x) / float(w);
        for (u32 yy = 5; yy < 7; ++yy) mask[yy * w + x] = fx <= to ? 255 : 70;
        if (std::fabs(fx - to) < 1.2f)
            for (u32 yy = 1; yy < 11; ++yy) mask[yy * w + x] = 255;
    }
    ps2host::GameText g;
    g.mask = std::move(mask);
    g.mask_w = w;
    g.mask_h = h;
    g.x = left / 512.0f;
    g.y = (y + 2.0f) / 512.0f;
    g.width = (kLength + 2.0f) / 512.0f;
    g.height = float(h) / 512.0f;
    g.colour = colour;
    out.push_back(std::move(g));
}

bool GameOptionsUp() { return g_go != nullptr; }

bool LanguageChanged() { return ps2host::Setting("game_language", "") != g_language_at_start; }

// Every setting taken only at a start differs from how this run began: the toolkit's RestartNeeded (engine 0decd41) -
// its start-only lines (CORE HINTS), our restart port lines (FRAME RATE, VU FLOAT) and the key game_language
// (AddRestartKey in TakeSettingsAtStart, LANGUAGE being a row of the game's OPTIONS, outside the toolkit's pages).
// Leaving OPTIONS while any differs asks RESTART NEEDED - every time, also after LATER (the maintainer 2026-12-06).
bool RestartChanged() { return opt::RestartNeeded(); }

void DrawGameOptions() {
    const Screen& s = *g_go;
    const float aspect = ps2host::WideAspect();
    SetMenuSqueeze(G32(0x002D8068u) != 0 && aspect > 1.34f ? (4.0f / 3.0f) / aspect : 1.0f);
    std::vector<ps2host::GameText> texts;
    const bool pause = s.pause;
    const u32 row_colour = pause ? kPauseRow : kMenuBlue, chosen = pause ? kPauseChosen : kMenuChosen;
    float y = GoFirstRow(s);
    if (g_go_page != kGTop) {   // a sub page's name in the first row's place
        MenuText(texts, GPageName(g_go_page), kLeft, y, kMenuGold);
        y += kRowStep;
    }
    const std::vector<GLine>& lines = GLines(g_go_page);
    for (int i = 0; i < int(lines.size()); ++i, y += kRowStep) {
        const GLine& l = lines[std::size_t(i)];
        const u32 colour = i == g_go_row ? chosen : row_colour;
        MenuText(texts, GameWords(l.id, l.english), kLeft, y, colour);
        if (l.kind == GKind::kBar)
            DrawBar(texts, kRight, y, std::clamp(GameOption(l), 0, l.count), l.count, colour);
        else if (l.kind == GKind::kValue || l.kind == GKind::kLanguage)
            MenuText(texts, GValueWords(l), kRight, y, colour, true);
    }
    if ((g_go_page == kGTop || g_go_page == kGRestart) && RestartChanged())
        MenuText(texts, LanguageChanged() ? "Language: at the next start" : "Changes take effect at the next start",
                 kLeft, y + 0.5f * kRowStep, kMenuGold);
    // The game's legend words (text 4000: its 2nd "[XButton] = Select", its 4th "[TriangleButton] = Back"); Default
    // is ours.
    MenuLegend(texts,
               {{0x4000u, GameWords(4000, "Select", 1, true)}, {0x1000u, GameWords(4000, "Back", 3, true)},
                {0x8000u, "Default"}},
               kLegendY, pause ? kPauseChosen : kMenuChosen);
    ps2host::SetGameTexts(texts);
}

void GoSound(lifted::Context& c, const char* sound) { PlaySoundOn(c, *g_go, sound); }

// Our OPTIONS come up on `s` (its rows and legend hidden, the game's pad held), at `page` / `row`.
void GoOpen(Screen& s, int page, int row) {
    // Off our PAUSE rows (they come back - and hold the pad again - when the game is on its main rows again).
    g_main_on = false;
    opt::NoteRestartBaseline();     // the start-only values as this run has them (once a run: later calls do nothing)
    g_go = &s;
    g_go_page = page;
    g_go_row = row;
    g_go_away = false;
    ShowKeys(s.movie, s.movie.rows, false);
    ps2host::HoldGameInput(true);
    g_held_before = ps2host::PadMenuHeld();
}

// Off our OPTIONS (to a page of the game's, or out): the game's rows back for its own animations, the pad its.
void GoClose() {
    if (!g_go) return;
    // The game's OPTIONS rows stay hidden (ours come back over them whenever they are up; elsewhere they are not
    // drawn) - shown again they flashed up for the pictures the game takes to leave (build/pause_main_win 51).
    std::fprintf(stderr, "[menu] OPTIONS (%s): ours off\n", g_go->state);
    ps2host::SetGameTexts({});
    g_go = nullptr;
}

// Leaves the OPTIONS screen the game's way: the pause - Triangle passed on (its OpenPause); the title - row 10 and
// 'OptionOff' (its frame 80 goes back to the main rows, as from Return to Main Menu).
void GoLeave(lifted::Context& c) {
    Screen& s = *g_go;
    GoSound(c, "SND_MM_BACK");
    GoClose();
    g_go_away = true;
    if (s.pause) {
        SetVarText(c, s, "PauseOptions_State", "1");
        g_pass = kPassPictures;
        ps2host::HoldGameInput(false);
    } else {
        // Row 10 (its Return to Main Menu): frame 80 goes to 'MainOn' for it - row 0 left the movie standing on its
        // background (the maintainer's session 2026-11-26 14:54: no way back to the main rows).
        SetVarText(c, s, "ShellOptions_State", "10");
        GotoLabel(c, s.movie, s.inst, "OptionOff");
        ps2host::HoldGameInput(false);
    }
}

// Controller Display: the game's own page (the pause: PauseOptions_State 7 and the Cross passed on; the title: row 7
// and 'OptionOff'); its way back sets the row 1 again - our CONTROLS come back then.
void GoControllerPage(lifted::Context& c) {
    Screen& s = *g_go;
    GoSound(c, "SND_MM_SELECT");
    GoClose();
    g_go_away = true;
    g_go_return_controls = true;
    if (s.pause) {
        SetVarText(c, s, "PauseOptions_State", "7");
        g_pass = kPassPictures;
        ps2host::HoldGameInput(false);
    } else {
        SetVarText(c, s, "ShellOptions_State", "7");
        GotoLabel(c, s.movie, s.inst, "OptionOff");
        ps2host::HoldGameInput(false);
    }
}

void GoFrame(lifted::Context& c) {
    if (!g_go) return;
    if (!MovieValid(g_go->movie)) {
        g_go = nullptr;
        ps2host::SetGameTexts({});
        ps2host::HoldGameInput(false);
        return;
    }
    if (ps2host::PcPanelOpen()) {       // BUTTON MAPPING up: the engine's page
        g_held_before = ps2host::PadMenuHeld();
        return;
    }
    const u16 held = ps2host::PadMenuHeld();
    const u16 pressed = u16(held & ~g_held_before);
    g_held_before = held;
    const std::vector<GLine>& lines = GLines(g_go_page);
    const int n = int(lines.size());
    const GLine& l = lines[std::size_t(std::clamp(g_go_row, 0, n - 1))];
    const int lr = (pressed & 0x20u) ? 1 : (pressed & 0x80u) ? -1 : 0;   // right / left
    if (pressed & 0x50u) {
        g_go_row = (g_go_row + ((pressed & 0x40u) ? 1 : n - 1)) % n;
        GoSound(c, "SND_MM_NAV_UPDN");
    } else if (lr && l.kind == GKind::kBar) {
        const int v = std::clamp(GameOption(l) + lr, 0, l.count);
        SetGameOption(c, *g_go, l, v);
        GoSound(c, "SND_MM_SFX_SLIDER");
    } else if ((lr || (pressed & 0x4000u)) && l.kind == GKind::kValue) {
        SetGameOption(c, *g_go, l, (GameOption(l) + (lr ? lr : 1) + l.count) % l.count);
        GoSound(c, "SND_MM_NAV_LR");
    } else if ((lr || (pressed & 0x4000u)) && l.kind == GKind::kLanguage) {
        StepLanguage(lr ? lr : 1);
        GoSound(c, "SND_MM_NAV_LR");
    } else if (pressed & 0x8000u) {     // Square: the line to its default
        if (l.kind == GKind::kValue || l.kind == GKind::kBar) SetGameOption(c, *g_go, l, l.dflt);
        if (l.kind == GKind::kLanguage) ps2host::SetSetting("game_language", "");
        GoSound(c, "SND_MM_NAV_LR");
    } else if (pressed & 0x4000u) {
        if (l.kind == GKind::kPage) {
            GoSound(c, "SND_MM_SELECT");
            g_go_page = l.page;
            g_go_row = 0;
        } else if (l.kind == GKind::kGamePage) {
            GoControllerPage(c);
            return;
        } else if (l.kind == GKind::kRecomp) {
            GoSound(c, "SND_MM_SELECT");
            g_open = g_go;
            g_page_pictures = 0;
            ps2host::SetGameTexts({});
            opt::Open(opt::kTop, 0);
            return;
        } else if (l.kind == GKind::kMapping) {
            GoSound(c, "SND_MM_SELECT");
            ps2host::OpenPcMenuControls();
            return;
        } else if (l.kind == GKind::kRestartNow) {
            GoSound(c, "SND_MM_SELECT");
            std::fprintf(stderr, "[menu] RESTART NOW (language %s)\n", ps2host::Setting("game_language", "").c_str());
            ps2host::RequestRestart();
            return;
        } else if (l.kind == GKind::kRestartLater) {
            GoLeave(c);
            return;
        }
    } else if (pressed & 0x1000u) {
        if (g_go_page == kGTop && RestartChanged()) {      // RESTART NEEDED first, on LATER (ZOE's default row)
            GoSound(c, "SND_MM_SELECT");
            g_go_page = kGRestart;
            g_go_row = 1;
            DrawGameOptions();
            return;
        }
        if (g_go_page == kGTop || g_go_page == kGRestart) {
            GoLeave(c);
            return;
        }
        GoSound(c, "SND_MM_BACK");
        g_go_row = g_go_page == kGSound ? 1 : 2;     // back on the page's own row
        g_go_page = kGTop;
    }
    DrawGameOptions();
}
