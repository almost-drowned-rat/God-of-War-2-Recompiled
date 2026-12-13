// RECOMP OPTIONS inside God of War II's OPTIONS screen (options_page.h; docs/FINDINGS.md "M4: the game's menus").
//
// The screen is a movie of the game's own player (FLP, the shell WAD), its logic all script: /:ShellOptions_State
// is the cursor's row (1 Widescreen, 3 Hints, 4 Music, 5 SFX, 6 Sound Mode, 7 Controller, 8 Flight, 9 Vibration,
// 10 Return), Cross on row 7 runs the root's 'OptionOff' (the rows fade out, frames 76-80) and frame 80 picks the
// next screen by the row (7: the controller page); any row it does not know leaves the movie standing on the bare
// background. Back from there is 'OptionMainOn' (fade in, the camera, row 1 again).
//
// Since the maintainer's layout of 2026-11-26 (14:05), with nothing of the movies' logic changed:
//  - OPTIONS (title and pause alike) are ours (options_game.inc): the game's rows and legend hidden (their
//    keyframes given the movie's own fully transparent colour), ours drawn in its lettering (menu_font.cpp), its
//    pad held; its settings set through the movies' PS2_ variables; Recomp Options the engine's pages
//    (ps2host/recomp_options.h); Controller Display the game's own page; leaving as its Return row did;
//  - the pause's main rows are ours too (Continue, Options, Restart, Exit Game, Quit Game): a game row's Cross sets
//    PauseMenu_State and goes through to the game's own handler.
// All through the player's set-variable call (0x151FB0: instance, name, type, value - the interpreter's setvar,
// opcode 0x1D) and its label lookup (0x1520E8: label, instance -> frame; GotoLabel then stores the frame at
// instance +0x14 and 0x82 at +0x18, as the opcode 0x8C at 0x153154 does).
#include "options_page.h"

#include "menu_font.h"

#include <ps2host/host.h>
#include <ps2host/prompts.h>
#include <ps2host/recomp_options.h>
#include <ps2host/run.h>
#include <ps2host/settings.h>
#include <ps2rt/generated.h>
#include <ps2rt/lifted.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <cstring>
#include <string>
#include <vector>

void F_001E17B0(lifted::Context& c);   // the game's SetWideScreen(object, on) (lifted)
void F_00151FB0(lifted::Context& c);   // the movie player's set-variable (lifted)
void F_001520E8(lifted::Context& c);   // the movie player's label -> frame (lifted)

namespace gow2 {
namespace {

namespace opt = ps2host::options;

// ---- guest memory ----
std::string GuestString(u32 a, std::size_t max = 96) {
    std::string s;
    for (std::size_t i = 0; i < max; ++i) {
        const char ch = char(generated::ReadU8(a + u32(i)));
        if (!ch) break;
        s += ch;
    }
    return s;
}

bool EndsWith(const std::string& s, const char* tail) {
    const std::size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

// A NUL-terminated string `s` in the guest's memory within `span` bytes of `near` (the movie's string pool), or 0.
u32 FindNear(u32 near, const char* s, u32 span = 0x8000) {
    const std::size_t n = std::strlen(s) + 1;
    const u32 from = near > span ? near - span : 0;
    const u8* p = generated::RamPointer(from, 2 * span);
    if (!p) return 0;
    for (u32 i = 1; i + n <= 2 * span; ++i)
        if (p[i - 1] == 0 && std::memcmp(p + i, s, n) == 0) return from + i;
    return 0;
}

// ---- the movies in memory (FLP as loaded: the WAD's bytes with their pointer slots filled) ----
// Two screens carry the nine rows: the title's OPTIONS (the shell movie, /:ShellOptions_State) and the PAUSE menu's
// Options in play (Select; the HUD/pause movie, PauseOptions_State, its page switcher /PauseMenu - FINDINGS).
struct Movie {
    u32 base = 0;                       // its header (magic 0x1B, +4 = base + 0x5C)
    u32 pool = 0, pool_size = 0;        // its string pool
    std::vector<u32> hide;              // keyframes (their colour field) of our row's value and arrows
    std::vector<std::pair<u32, u16>> rows;   // the rows' keyframes (colour field, its own colour) - the pause's
    std::vector<std::pair<u32, u16>> main_rows;   // the pause's main rows' keyframes
    std::vector<std::pair<u32, u16>> restart_row; // of them Restart's: the one its "are you sure" page shows
    std::vector<std::pair<u32, u16>> title_rows;  // the title's main rows' keyframes (NG LO OP TR, any timeline)
    std::vector<u32> gone;              // the pause's Options rows taken away (WideScreen, Return to Pause Menu)
    u16 transparent = 0xFFFF;           // the movie's colour (256, 256, 256, 0)
};
struct Screen {
    const char* state;                  // its cursor variable (the name ends with it)
    bool pause;                         // the pause menu's (our page hides its rows; the game held meanwhile)
    Movie movie;
    int row = 0;                        // the cursor's row as the movie last set it
    u32 inst = 0;                       // the instance its scripts run on
};
Screen g_shell{"ShellOptions_State", false, {}, 0, 0}, g_pause{"PauseOptions_State", true, {}, 0, 0};
Screen* g_active = nullptr;             // the screen whose cursor moved last
Screen* g_open = nullptr;               // the screen our pages are open on

u16 G16(u32 a) { return u16(generated::ReadU16(a)); }
u32 G32(u32 a) { return u32(generated::ReadU32(a)); }
u32 Pad4(u32 o) { return (o + 3u) & ~3u; }

bool MovieValid(const Movie& m) { return m.base && G32(m.base) == 0x1Bu && G32(m.base + 4) == m.base + 0x5Cu; }

bool PoolHas(const Movie& m, const char* s) {
    const std::size_t n = std::strlen(s);
    const u8* p = generated::RamPointer(m.pool, m.pool_size);
    if (!p) return false;
    for (u32 i = 0; i + n <= m.pool_size; ++i)
        if (std::memcmp(p + i, s, n) == 0) return true;
    return false;
}

// The row names of a page switcher's option rows (the pause's /PauseMenu: frames 9-10), hidden under our page.
constexpr const char* kRowNames[] = {"WideScreen", "MessageTips", "MusicVolume", "SFXVolume", "SoundMode", "Controller",
                                     "FlightControls", "Vibration", "Return", "ButtonBack", "ButtonSelectBack"};
// The pause's main rows (frames 5-8 of /PauseMenu), hidden while ours stand in their place.
constexpr const char* kMainRowNames[] = {"Continue", "Options", "Restart", "Exit", "ExitOlympus"};

// Walks the movie (own code from the format: header 0x5C; element sizes in FINDINGS) to the keyframes named
// `row` (in the root or a sprite), their sprite's Opt / ArrowLeft / ArrowRight keyframes, the transparent colour and
// (with `rows`) the option rows' keyframes of the timeline holding them.
bool WalkMovie(Movie& m, const char* row, bool rows) {
    const u32 b = m.base;
    const u32 n_gh = G32(b + 0x38), n_mesh = G32(b + 0x3C), n_font = G32(b + 0x40), n_static = G32(b + 0x44),
              n_dyn = G32(b + 0x48), n_d6 = G32(b + 0x4C), n_d7 = G32(b + 0x50);
    const u32 n_tr = G16(b + 0x54), n_col = G16(b + 0x56);
    if (n_gh > 8192 || n_mesh > 8192 || n_font > 16 || n_static > 4096 || n_dyn > 8192 || n_d6 > 4096 ||
        n_d7 > 8192)
        return false;
    u32 o = b + 0x5C;
    const u32 gh = o;
    o += 4 * n_gh;
    u32 mats = 0;
    for (u32 i = 0; i < n_mesh; ++i, o += 8) mats += G16(o + 6);
    o += 8 * mats;
    for (u32 i = 0; i < n_font; ++i) {
        const u32 f = o;
        o += 0x24;
        const u32 count = G32(f + 0x10), flags = G16(f + 0x20);
        if (flags & 6) {
            u32 m2 = 0;
            for (u32 k = 0; k < count; ++k, o += 8) m2 += G16(o + 6);
            o += 8 * m2;
        }
        o = Pad4(o + 2 * count);
        o = Pad4(o + 2 * ((flags & 1) ? 0x100 : count));
    }
    {   // static labels: the headers (0x1C, the render commands' length at +0x18), then their data
        std::vector<u32> len(n_static);
        for (u32 i = 0; i < n_static; ++i, o += 0x1C) len[i] = G32(o + 0x18);
        for (u32 i = 0; i < n_static; ++i) o = Pad4(o + len[i]);
    }
    o += 0x20 * n_dyn;
    struct Key { u32 at; u16 eh; u16 name; };
    using Keys = std::vector<std::vector<Key>>;
    auto timeline = [&](u32 h, u32 o, Keys* keys) -> u32 {
        const u32 n_el = G16(h + 0xA), n_lab = G16(h + 0xC);
        std::vector<u32> nk(n_el);
        for (u32 e = 0; e < n_el; ++e, o += 8) nk[e] = G16(o + 6);
        for (u32 e = 0; e < n_el; ++e) {
            std::vector<Key> ks;
            for (u32 k = 0; k < nk[e]; ++k, o += 0xA) ks.push_back({o, G16(o + 2), G16(o + 8)});
            o = Pad4(o);
            if (keys) keys->push_back(std::move(ks));
        }
        o = Pad4(o);
        std::vector<u32> cnt(n_lab);
        for (u32 l = 0; l < n_lab; ++l, o += 0xC) cnt[l] = G16(o + 6);
        for (u32 l = 0; l < n_lab; ++l) {
            std::vector<u32> len(cnt[l]);
            for (u32 j = 0; j < cnt[l]; ++j, o += 8) len[j] = G32(o + 4);
            for (u32 j = 0; j < cnt[l]; ++j) o = Pad4(o + len[j]);
        }
        return o;
    };
    const u32 d6 = o;
    o += 12 * n_d6;
    for (u32 i = 0; i < n_d6; ++i) {
        const u32 h = o;
        o = timeline(h, o + 0x18, nullptr);
        const u32 subs = G16(d6 + 12 * i + 8);
        std::vector<u32> len(subs);
        for (u32 j = 0; j < subs; ++j, o += 0x10) len[j] = G32(o + 4);
        for (u32 j = 0; j < subs; ++j) o = Pad4(o + len[j]);
    }
    o = Pad4(o);
    const u32 d7 = o;
    o += 0x18 * n_d7;
    std::vector<Keys> timelines(n_d7 + 1);      // the sprites, then the root
    for (u32 i = 0; i < n_d7; ++i) o = timeline(d7 + 0x18 * i, o, &timelines[i]);
    o = Pad4(o);
    o = timeline(o, o + 0x18, &timelines[n_d7]);
    const u32 colours = o + 0x14 * n_tr;
    m.pool = colours + 8 * n_col;
    m.pool_size = G32(b + 0x58);
    if (m.pool_size > 0x40000) return false;
    for (u32 i = 0; i < n_col; ++i)
        if (G16(colours + 8 * i) == 256 && G16(colours + 8 * i + 2) == 256 && G16(colours + 8 * i + 4) == 256 &&
            G16(colours + 8 * i + 6) == 0) {
            m.transparent = u16(i);
            break;
        }
    if (m.transparent == 0xFFFF) return false;
    auto name = [&](u16 off) {
        return off == 0xFFFF || off >= m.pool_size ? std::string() : GuestString(m.pool + off, 48);
    };
    int sprite = -1;
    std::size_t holder = 0;
    for (std::size_t t = timelines.size(); t-- > 0 && sprite < 0;)
        for (const auto& el : timelines[t])
            for (const Key& k : el)
                if (sprite < 0 && name(k.name) == row && k.eh < n_gh && G16(gh + 4 * k.eh) == 7) {
                    sprite = G16(gh + 4 * k.eh + 2);
                    holder = t;
                }
    if (sprite < 0 || u32(sprite) >= n_d7) return false;
    for (const auto& el : timelines[std::size_t(sprite)])
        for (const Key& k : el) {
            const std::string n = name(k.name);
            if (n == "Opt" || n == "ArrowLeft" || n == "ArrowRight") m.hide.push_back(k.at);
        }
    if (rows)
        for (const auto& el : timelines[holder])
            for (const Key& k : el) {
                const std::string n = name(k.name);
                for (const char* r : kRowNames)
                    if (n == r) m.rows.push_back({k.at, G16(k.at + 6)});
                for (const char* r : kMainRowNames)
                    if (n == r) m.main_rows.push_back({k.at, G16(k.at + 6)});
                if (n == "Restart") m.restart_row.push_back({k.at, G16(k.at + 6)});
                if (n == "WideScreen" || n == "Return") m.gone.push_back(k.at);
            }
    // The keyframe names of the rows' timeline, logged once per movie (to find a page's parts: Restart's "are you
    // sure", 2026-12-08).
    if (rows) {
        std::string names;
        for (const auto& el : timelines[holder])
            for (const Key& k : el) {
                const std::string n = name(k.name);
                if (!n.empty() && names.find("|" + n + "|") == std::string::npos) names += "|" + n + "|";
            }
        std::fprintf(stderr, "[menu] movie %08X row timeline %zu names: %s\n", m.base, holder, names.c_str());
    }
    // The title's main rows (the shell movie: sprites NG / LO / OP / TR, keyed in a timeline of their own -
    // build/shell_wad/shell_flp.txt el11-el15), hidden while ours stand in their place (EXIT GAME, 2026-12-06).
    if (rows)
        for (const auto& t : timelines)
            for (const auto& el : t)
                for (const Key& k : el) {
                    const std::string n = name(k.name);
                    if (n == "NG" || n == "LO" || n == "OP" || n == "TR") m.title_rows.push_back({k.at, G16(k.at + 6)});
                }
    return !m.hide.empty();
}

// The loaded movie of `s`: a header (magic 0x1B, its first pointer slot = base + 0x5C) anywhere in main RAM whose
// walk finds the Widescreen row and whose pool names the screen's cursor variable - the set-variable call's name is a
// copy on the interpreter's stack, not in the movie, so it cannot lead there.
bool FindMovie(Screen& s) {
    const u32 lo = 0x00100000u, size = 0x01F00000u;
    const u8* ram = generated::RamPointer(lo, size);
    if (!ram) return false;
    for (u32 i = 0; i + 0x60 <= size; i += 4) {
        u32 w0, w1;
        std::memcpy(&w0, ram + i, 4);
        if (w0 != 0x1Bu) continue;
        std::memcpy(&w1, ram + i + 4, 4);
        if (w1 != lo + i + 0x5Cu) continue;
        Movie c;
        c.base = lo + i;
        if (WalkMovie(c, "WideScreen", true) && PoolHas(c, s.state)) {
            s.movie = std::move(c);
            return true;
        }
    }
    return false;
}

// ---- state ----
u32 g_string_type = 0;                  // a string's type word in a set-variable call
int g_page_pictures = 0;                // pictures since our pages opened
u16 g_held_before = 0;

// The pause's own variables as its scripts last set them (names without "/:"; FINDINGS "the pause menu").
struct PauseVars {
    int menu = 0;           // PauseMenu_State: 0 closed, 1 Continue, 2 Options, 3 Restart, 4 Quit Game, 5 ExitOlympus
    int restart = 0;        // PauseRestart_State: 2 while its "are you sure" is up
    int exit = 0;           // PauseExit_State (Quit Game's "are you sure"): its row 2 / 1 while up, 0 closed - not
                            // only 2 (the maintainer's session 2026-12-06: our rows came back over it at 1)
    int psm = 0;            // PSMPause_Check: the Start screens (Power Up, Status, ...)
    int challenge = 0;      // PauseChallenge_State, PauseFreeCombat_State: the arena modes' own rows (ExitOlympus)
    int free_combat = 0;
    int shell_state = 0;    // ShellState: 0 the title, 1 from the press that starts the game (SND_TM_STARTGAME)
    int no_hud = 0;         // noHUD: the HUD's own "hidden" (a scene in a level? - unconfirmed 2026-12-12)
    u32 root = 0;           // the instance the root's scripts run on (a name without "/:" set there)
} g_pv;
Screen* g_go_want = nullptr;    // a screen's OPTIONS came up (its row set to 1 by the game): ours over them

// The title's main menu with EXIT GAME as its last row, behind an "are you sure" (the maintainer 2026-12-06). The shell movie's rows NG / LO / OP / TR (New Game,
// Load, Options, Treasures) are hidden and ours stand in their place, as on the pause. Its variables (the probe
// build/title_probe, log_movie_vars=1): ShellMenu_State = the cursor's row 1-4; EnableButton 1 = the screen takes
// presses, 0 = a page switch - the main rows are up from an EnableButton 1 that follows a ShellMenu_State (the start,
// and every way back sets the row first), sub pages (Options, Load, Treasures) set EnableButton 1 without it.
// NG:text ... TR:text carry the rows' words in the game's language.
struct TitleMenu {
    bool seen_row = false;      // ShellMenu_State set since the last EnableButton 0
    bool up = false;            // the main rows take presses
    int game_row = 1;           // ShellMenu_State as the game last set it
    u32 inst = 0;               // the instance it was set on
    std::string words[4];       // NG LO OP TR :text
    bool on = false;            // our rows stand in the game's
    int row = 1;                // ours, 1-5 (5 EXIT GAME)
    bool confirm = false;       // EXIT GAME's "are you sure"
    int confirm_row = 1;        // 0 Yes, 1 No
    int pass = 0;               // pictures left while a press goes through to the game
} g_title;

// A game function called from our hooks: on the running thread's own context, its registers put back afterwards
// (as a call that keeps them) - but not its run state: the loop budget and the blank timer's 'attention' stay as the
// call left them. A copy of the context (as before) is not the scheduler's current thread: a loop head in the
// callee with its budget spent stopped the game (Linux test 2026-12-06, the sound request under 0x2C67EC after a
// change on our pause OPTIONS). Returns the callee's v0.
template <typename Setup, typename Callee>
u64 CallGame(lifted::Context& c, Setup setup, Callee callee) {
    const lifted::Context saved = c;
    setup(c);
    callee(c);
    const u64 v0 = c.r[2];
    const s64 budget = c.budget;
    const u32 attention = c.attention;
    c = saved;
    c.budget = budget;
    c.attention = attention;
    return v0;
}

void SetVar(lifted::Context& c, u32 inst, u32 name, u32 value) {
    CallGame(
        c,
        [&](lifted::Context& k) {
            k.r[4] = inst;
            k.r[5] = name;
            k.r[6] = g_string_type;
            k.r[7] = value;
        },
        [](lifted::Context& k) { F_00151FB0(k); });
}

u32 PoolString(const Movie& m, const char* s) {
    return m.pool ? FindNear(m.pool + m.pool_size / 2, s, m.pool_size / 2 + 64) : 0;
}

// The game's GotoLabel on `inst`.
bool GotoLabel(lifted::Context& c, const Movie& m, u32 inst, const char* label) {
    if (!inst) return false;
    const u32 s = PoolString(m, label);
    if (!s) return false;
    const s32 frame = s32(u32(CallGame(
        c,
        [&](lifted::Context& k) {
            k.r[4] = s;
            k.r[5] = inst;
        },
        [](lifted::Context& k) { F_001520E8(k); })));
    if (frame < 0) return false;
    generated::Write32(inst + 0x14u, u32(frame));
    generated::Write16(inst + 0x18u, 0x82u);
    return true;
}

void PlaySoundOn(lifted::Context& c, const Screen& s, const char* sound) {
    if (!s.inst) return;
    const u32 name = PoolString(s.movie, "PS2_Sound1"), value = PoolString(s.movie, sound);
    if (name && value) SetVar(c, s.inst, name, value);
}

void PlaySound(lifted::Context& c, const char* sound) {
    if (g_open) PlaySoundOn(c, *g_open, sound);
}

// The title's shell scripts read their state as '/:ShellOptions_State' - the only spelling in its string pool (the
// bare name is not there: a set by it did nothing, and leaving OPTIONS with Triangle stood on frame 80 whenever the
// game's own handler did not catch the press - the maintainer 2026-12-06). So there the rooted name first, then the
// bare; the pause's movie (its sets work) as before.
bool SetVarText(lifted::Context& c, const Screen& s, const char* name, const char* value) {
    u32 n = s.pause ? 0 : PoolString(s.movie, (std::string("/:") + name).c_str());
    if (!n) n = PoolString(s.movie, name);
    const u32 v = PoolString(s.movie, value);
    const u32 on = s.pause && g_pv.root ? g_pv.root : s.inst;
    if (n && v && on) {
        SetVar(c, on, n, v);
        return true;
    }
    std::fprintf(stderr, "[menu] %s = %s NOT SET (name %08X value %08X instance %08X)\n", name, value, n, v, on);
    return false;
}

void ShowKeys(const Movie& m, const std::vector<std::pair<u32, u16>>& keys, bool show) {
    for (const auto& [at, own] : keys) generated::Write16(at + 6u, show ? own : m.transparent);
}


std::atomic<bool> g_movie_seen{false};   // MenuMovieSeen
std::atomic<int> g_psm_now{0};           // StartScreenOpen: PSMPause_Check as last set (read on the VIF1 worker)
std::atomic<bool> g_gameplay_hud{false}; // GameplayHud (OptionsPageFrame, once a picture)
std::atomic<bool> g_engine_scene{false}; // EngineScene (OptionsPageFrame, once a picture)

void OnMovieSetVar(lifted::Context& c) {
    g_movie_seen.store(true, std::memory_order_relaxed);
    const u32 inst = u32(c.r[4]), name_at = u32(c.r[5]), value_at = u32(c.r[7]);
    const std::string name = GuestString(name_at, 48);
    const std::string value = GuestString(value_at, 48);
    const bool rooted = name.compare(0, 2, "/:") == 0;
    const std::string bare = rooted ? name.substr(2) : name;
    struct Tracked {
        const char* name;
        int* at;
    };
    for (const Tracked& t : {Tracked{"PauseMenu_State", &g_pv.menu}, Tracked{"PauseRestart_State", &g_pv.restart},
                             Tracked{"PauseExit_State", &g_pv.exit}, Tracked{"PSMPause_Check", &g_pv.psm},
                             Tracked{"PauseChallenge_State", &g_pv.challenge},
                             Tracked{"PauseFreeCombat_State", &g_pv.free_combat},
                             Tracked{"ShellState", &g_pv.shell_state}, Tracked{"noHUD", &g_pv.no_hud}})
        if (bare == t.name) {
            const int v = std::atoi(value.c_str());
            if (v != *t.at) std::fprintf(stderr, "[menu] pause %s = %d\n", t.name, v);
            // Restart's "are you sure" up (PauseRestart_State 2): of the game's main rows only Restart's shown, the
            // one its page shows (all shown, the others stood a moment as the page came - the maintainer's session
            // 2026-12-08 21:25); closed (Yes or No): hidden at once (on No ours come back in MainFrame).
            // The maintainer 2026-12-08 22:20: that page still flashed for a few frames and nothing can be chosen on
            // it (Restart goes on by itself) - it stays hidden now: the Restart row (its page, frames 7-8) never shown.
            if (t.at == &g_pv.restart && (*t.at == 2) != (v == 2) && MovieValid(g_pause.movie))
                ShowKeys(g_pause.movie, g_pause.movie.restart_row, false);
            // Yes on Restart closes the pause (PauseMenu_State 0) BEFORE PauseRestart_State goes back to 0 - the row
            // shown for its page stood while the pause faded (his session 2026-12-08 21:45, the frame dump): hidden
            // as the pause closes.
            if (t.at == &g_pv.menu && v == 0 && *t.at != 0 && MovieValid(g_pause.movie))
                ShowKeys(g_pause.movie, g_pause.movie.restart_row, false);
            *t.at = v;
            if (t.at == &g_pv.psm) g_psm_now.store(v, std::memory_order_relaxed);
            if (!rooted && bare == "PauseMenu_State") g_pv.root = inst;
        }
    for (Screen* s : {&g_shell, &g_pause}) {
        if (!EndsWith(name, s->state)) continue;
        s->row = std::atoi(value.c_str());
        if (s->pause && !rooted) g_pv.root = inst;
        if (!s->pause) s->inst = inst;
        // The game's OPTIONS came up (the title's OptionOn / OptionMainOn, the pause's 'Options' label: row 1) -
        // ours stand in their place (the game's own rows move only on its pad, held under ours).
        if (s->row == 1) g_go_want = s;
        if (s->pause) s->inst = inst;
        g_active = s;
        g_string_type = u32(c.r[6]);
        if (!MovieValid(s->movie)) {
            s->movie = Movie{};
            FindMovie(*s);
            std::fprintf(stderr, "[menu] %s movie at %08X, %zu keyframes to hide, %zu row keyframes, colour %u\n",
                         s->state, s->movie.base, s->movie.hide.size(), s->movie.rows.size(),
                         unsigned(s->movie.transparent));
        }
        if (s->movie.base) {
            for (u32 at : s->movie.hide) generated::Write16(at + 6u, s->movie.transparent);
            for (u32 at : s->movie.gone) generated::Write16(at + 6u, s->movie.transparent);
        }
    }
    if (bare == "ShellMenu_State") {
        g_title.game_row = std::atoi(value.c_str());
        g_title.seen_row = true;
        g_title.inst = inst;
        g_string_type = u32(c.r[6]);
        if (!MovieValid(g_shell.movie)) {
            g_shell.movie = Movie{};
            FindMovie(g_shell);
            std::fprintf(stderr, "[menu] title: shell movie at %08X, %zu main row keyframes\n", g_shell.movie.base,
                         g_shell.movie.title_rows.size());
        }
    } else if (bare == "EnableButton") {
        if (std::atoi(value.c_str()) == 0) {
            g_title.up = false;
            g_title.seen_row = false;
        } else {
            g_title.up = g_title.seen_row;
        }
    } else if (bare.size() == 7 && bare.compare(2, 5, ":text") == 0) {
        static const char* const kTags[] = {"NG", "LO", "OP", "TR"};
        for (int i = 0; i < 4; ++i)
            if (bare.compare(0, 2, kTags[i]) == 0) g_title.words[i] = value;
    }
    // The title's main menu (EXIT GAME as its last row, the maintainer 2026-12-06): its variables logged on a change -
    // ShellMenu_State (the cursor?), ShellState, Startup_State - to map its rows (NG New Game, LO Load, OP Options,
    // TR Treasures; LO / TR only once a save / the treasures are there: 'End: Turn Load On', '... Treasures On').
    static const bool log_all = ps2host::SettingOn("log_movie_vars");     // probes: every set-variable, changed
    if (log_all || bare.compare(0, 5, "Shell") == 0 || bare == "Startup_State" || bare == "PS2_Menu_Choice") {
        static std::vector<std::pair<std::string, std::string>> last;
        bool same = false;
        for (auto& [n, v] : last)
            if (n == bare) {
                same = v == value;
                v = value;
            }
        if (std::none_of(last.begin(), last.end(), [&](const auto& p) { return p.first == bare; }))
            last.push_back({bare, value});
        if (!same) std::fprintf(stderr, "[menu] title %s = %s\n", bare.c_str(), value.c_str());
    }
    // The pause's main rows set before its Options cursor ever moved: find its movie from there too.
    if (bare == "PauseMenu_State" && !MovieValid(g_pause.movie)) {
        g_pause.movie = Movie{};
        g_string_type = u32(c.r[6]);
        if (FindMovie(g_pause)) {
            g_pause.inst = inst;
            for (u32 at : g_pause.movie.gone) generated::Write16(at + 6u, g_pause.movie.transparent);
        }
    }
    // The pause's main rows hidden from its first picture on (ours stand there; its opening animation showed them).
    if (bare == "PauseMenu_State" && MovieValid(g_pause.movie) && std::atoi(value.c_str()) != 3) {
        ShowKeys(g_pause.movie, g_pause.movie.main_rows, false);
    }
    F_00151FB0(c);
}

// ---- our pages, drawn ----
constexpr float kLeft = 47.0f, kRight = 465.0f, kFirstRow = 109.2f, kRowStep = 35.8f;
constexpr float kPauseRowsLower = 6.8f;             // the pause's rows (measured, build/m1_frames_pause_opt)
constexpr u32 kPauseRow = 0x4F3B31, kPauseChosen = 0xB7B7B7;
constexpr int kRowsShown = 9;

// The game's words are Title Case ("Controller Display"); abbreviations and words with digits stay as they are
// (FPS, FSR, 1920X1080; on BUTTON MAPPING L1, R2, the keys' short names).
std::string TitleWords(const std::string& s) {
    static const char* const kKeep[] = {"FPS", "FSR", "FOV", "HUD", "AA", "MSAA", "FXAA", "SMAA", "TV", "CRT",
                                        "HDR", "VSYNC", "UI", "GPU", "CPU", "OK", "ID", "LB", "RB", "LT", "RT",
                                        "LS", "RS", "DS4", "DS5"};
    std::string t, word;
    auto flush = [&]() {
        bool keep = false;
        for (const char* k : kKeep) keep = keep || word == k;
        for (char ch : word) keep = keep || (ch >= '0' && ch <= '9');
        for (std::size_t i = 0; i < word.size(); ++i)
            t += (keep || i == 0) ? word[i] : char((word[i] >= 'A' && word[i] <= 'Z') ? word[i] - 'A' + 'a' : word[i]);
        word.clear();
    };
    for (char ch : s) {
        if (ch == ' ' || ch == '/' || ch == '(' || ch == ')' || ch == '-' || ch == ':') {
            flush();
            t += ch;
        } else {
            word += ch;
        }
    }
    flush();
    return t;
}

void Draw() {
    const bool pause = g_open && g_open->pause;
    // In the game's wide picture its letters are squeezed by (4/3) / the shape: ours too.
    const float aspect = ps2host::WideAspect();
    SetMenuSqueeze(aspect > 1.34f ? (4.0f / 3.0f) / aspect : 1.0f);
    std::vector<ps2host::GameText> texts;
    const int page = opt::CurrentPage();
    const std::string head = page == opt::kTop ? "Recomp Options" : opt::PageName(page);
    auto title = [](const std::string& s) { return TitleWords(s); };
    const std::string header = title(head);
    // Both screens keep their own title ("Options"): the page's name in the first row's place, left, gold, its rows
    // one row lower (the whole 512-line frame is shown now - room below; centred under the pause's plate the name
    // sat on its lower edge, build/pause_recomp_win 46).
    MenuText(texts, header, kLeft, kFirstRow + (pause ? kPauseRowsLower : 0.0f), kMenuGold);
    const std::vector<opt::Line> lines = opt::Lines(page);
    const int row = opt::CurrentRow();
    const int first = std::max(0, std::min(row - kRowsShown / 2, int(lines.size()) - kRowsShown));
    for (int i = first; i < int(lines.size()) && i < first + kRowsShown; ++i) {
        const opt::Line& l = lines[std::size_t(i)];
        const float y = kFirstRow + (pause ? kPauseRowsLower : 0.0f) + kRowStep * float(1 + i - first);
        const u32 colour = pause ? (i == row ? kPauseChosen : kPauseRow) : (i == row ? kMenuChosen : kMenuBlue);
        const bool has_value = l.kind == opt::Kind::kSetting || l.kind == opt::Kind::kPort;
        MenuText(texts, title(l.label) + (has_value ? ":" : ""), kLeft, y, colour);
        if (has_value) MenuText(texts, title(l.value), kRight, y, colour, true);
    }
    // The legend as on our OPTIONS (the maintainer 2026-11-26: Square for the default, next to Triangle).
    MenuLegend(texts, {{0x4000u, "Select"}, {0x1000u, "Back"}, {0x8000u, "Default"}}, 462.0f,
               pause ? kPauseChosen : kMenuChosen);
    ShowMenuTexts(texts);
}

// ---- the pause's main rows (the maintainer 2026-11-26) ----
// Continue, Options, RECOMP OPTIONS, Restart from last checkpoint, EXIT GAME, Quit Game - closer together than the
// game's four (step 65, ours 40: the first where Continue was, the last where Quit Game was). The game's rows are
// hidden and ours drawn in their lettering and colours, the game's words from its own text table (so in the
// language it runs in). Ours: our cursor; a game row's Cross sets PauseMenu_State to it and lets the press through
// to the game, whose own handler then does the rest (its "are you sure" pages included). The arena modes (a fifth
// row, ExitOlympus) keep the game's own rows.
// (Recomp Options went back into OPTIONS: the maintainer's layout of 2026-11-26 14:05 - five rows, step 48.5.)
constexpr float kMainFirst = 143.0f, kMainStep = 48.5f;    // frame lines; the game's first row's top at 139
enum MainRow { kContinue, kOptions, kRestart, kExitGame, kQuit, kMainRows };
struct MainWords {
    int id;                 // the game's text id (0: ours)
    const char* english;    // ours, or the game's in English when its own cannot be shown by our letters
    int state;              // PauseMenu_State for the game's rows
};
constexpr MainWords kMain[kMainRows] = {{4010, "Continue", 1}, {4006, "Options", 2},
                                        {4011, "Restart from last checkpoint", 3}, {0, "Exit Game", 0},
                                        {4012, "Quit Game", 4}};

bool g_main_on = false;     // our main rows stand in the game's
int g_main_row = 0;
int g_pass = 0;             // pictures left while a press goes through to the game
// How long: its page switch takes more than 8 pictures (Options: our rows came back over its switch and stayed on -
// build/pause_main.log of 14:50).
constexpr int kPassPictures = 30;
bool g_confirm = false;     // EXIT GAME's "are you sure"
int g_confirm_row = 1;      // 0 Yes, 1 No

// The game's words for `id` ("*<id>*\0<words>\0", FINDINGS), or `english` when they are not found or hold a letter
// our lettering lacks. `nth`: the words after the first ones under the same id (4166: None, Hints Only, ...).
// `legend`: a button legend's words ("[XButton] = Select", Russian " - "): without the button's tag and the " = ",
// as MenuLegend draws the button itself.
std::string GameWords(int id, const char* english, int nth = 0, bool legend = false) {
    if (!id) return english;
    static std::vector<std::pair<int, u32>> found;
    char tag[16];
    std::snprintf(tag, sizeof tag, "*%d*", id);
    const std::size_t n = std::strlen(tag) + 1;
    u32 at = 0;
    for (const auto& [i, a] : found)
        if (i == id) at = a;
    const u8* p = at ? generated::RamPointer(at, u32(n)) : nullptr;
    if (!p || std::memcmp(p, tag, n) != 0) {
        at = 0;
        const u8* ram = generated::RamPointer(0x00100000u, 0x01E00000u);
        for (std::size_t i = 0; ram && i + n <= 0x01E00000u && !at; ++i)
            if (ram[i] == '*' && std::memcmp(ram + i, tag, n) == 0) at = 0x00100000u + u32(i);
        if (!at) {
            static std::vector<int> missing;    // once per id: not in RAM (its table not loaded on this screen)
            if (std::find(missing.begin(), missing.end(), id) == missing.end()) {
                missing.push_back(id);
                std::fprintf(stderr, "[menu] text %d not in RAM, English instead\n", id);
            }
            return english;
        }
        found.erase(std::remove_if(found.begin(), found.end(), [&](const auto& f) { return f.first == id; }),
                    found.end());
        found.push_back({id, at});
    }
    // All six tables (R_PLOC F G I R S U) are UTF-8, as MenuText takes it (checked 2026-12-01: every byte run
    // above 0x7F decodes; the western ones were taken for Latin-1 before, so accented words fell back to English).
    u32 from = at + u32(n);
    for (int k = 0; k < nth; ++k) {
        const std::string skip = GuestString(from, 160);
        if (skip.empty() || skip[0] == '*') return english;     // fewer words under this id than asked
        from += u32(skip.size()) + 1;
    }
    std::string words = GuestString(from, 80);
    if (words.empty() || words[0] == '*') return english;      // the next id's tag: no such words
    if (legend && words[0] == '[') {
        const std::size_t close = words.find(']');
        const std::size_t start = close == std::string::npos ? close : words.find_first_not_of(" =-", close + 1);
        if (start == std::string::npos) return english;
        words.erase(0, start);
    }
    if (MenuTextCovers(words)) return words;
    static std::vector<std::pair<int, int>> told;   // once per id / nth: which words our lettering lacks
    if (std::find(told.begin(), told.end(), std::make_pair(id, nth)) == told.end()) {
        told.push_back({id, nth});
        std::fprintf(stderr, "[menu] text %d/%d not in our lettering, English instead: %s\n", id, nth, words.c_str());
    }
    return english;
}

bool MainWanted() {
    return MovieValid(g_pause.movie) && !g_open && g_pv.menu >= 1 && g_pv.menu <= 4 && g_pause.row == 0 && g_pv.restart != 2 &&
           g_pv.exit == 0 && (g_pv.psm < 1 || g_pv.psm > 4) && g_pv.challenge != 1 && g_pv.free_combat != 1;
    // (PSMPause_Check 1-4: the Start screens; the HUD sets 8 as it loads - build/pause_main.log.)
}

// EXIT GAME's question, English in every language (the maintainer 2026-12-08: the game's 4017 words + our "Exit
// Game?" read "Möchten Sie wirklich den EXIT GAME?" in German; his text: "EXIT GAME?", rows "YES" / "NO", in the
// game's lettering - its small capitals make "Exit Game?" read so).
std::pair<std::string, std::string> ExitQuestion() { return {"Exit Game?", ""}; }

void DrawMain() {
    const float aspect = ps2host::WideAspect();
    SetMenuSqueeze(aspect > 1.34f ? (4.0f / 3.0f) / aspect : 1.0f);
    std::vector<ps2host::GameText> texts;
    auto centred = [&](const std::string& s, float y, u32 colour) {
        MenuText(texts, s, 256.0f - MenuTextWidth(s) / 2, y, colour);
    };
    if (g_confirm) {
        // As the game asks before Quit Game: its "Are you sure you want to" (4017), then the deed, Yes / No.
        const auto [first, second] = ExitQuestion();
        centred(first, kMainFirst, kPauseChosen);
        if (!second.empty()) centred(second, kMainFirst + kMainStep, kPauseChosen);
        centred(std::string("Yes"), kMainFirst + 3 * kMainStep, g_confirm_row == 0 ? kPauseChosen : kPauseRow);
        centred(std::string("No"), kMainFirst + 4 * kMainStep, g_confirm_row == 1 ? kPauseChosen : kPauseRow);
    } else {
        for (int i = 0; i < kMainRows; ++i)
            centred(GameWords(kMain[i].id, kMain[i].english), kMainFirst + kMainStep * float(i),
                    i == g_main_row ? kPauseChosen : kPauseRow);
    }
    ShowMenuTexts(texts);
}

// The game hears the next presses (its handler runs on the press it now sees begin) for a few pictures, its rows
// back meanwhile; if it is still on its main rows after them, ours come back (the cursor where PauseMenu_State is).
void PassToGame(lifted::Context& c, int state) {
    static const char* const kDigits[] = {"0", "1", "2", "3", "4"};
    std::fprintf(stderr, "[menu] PAUSE: the press to the game (PauseMenu_State %d)\n", state);
    SetVarText(c, g_pause, "PauseMenu_State", kDigits[state]);
    g_pv.menu = state;      // our call goes past the hook
    g_pass = kPassPictures;
    g_main_on = false;
    // The game's main rows stay hidden (shown, they flashed up as the pause opened and closed - the maintainer
    // 2026-11-26) but on Restart's "are you sure", whose page shows its row (frames 7-8): OnMovieSetVar shows them
    // once PauseRestart_State is 2, only Restart's - shown here at once, the old menu stood ~1 s while the game
    // went to that page (the maintainer's session 2026-12-08).
    ShowKeys(g_pause.movie, g_pause.movie.main_rows, false);
    ps2host::SetGameTexts({});
    ps2host::HoldGameInput(false);
}

void MainFrame(lifted::Context& c) {
    if (g_pass > 0) {
        --g_pass;
        return;
    }
    const bool wanted = MainWanted();
    if (wanted && !g_main_on) {
        std::fprintf(stderr, "[menu] PAUSE rows ours (PauseMenu_State %d)\n", g_pv.menu);
        g_main_on = true;
        g_confirm = false;
        g_main_row = g_pv.menu == 2 ? kOptions : g_pv.menu == 3 ? kRestart : g_pv.menu == 4 ? kQuit : kContinue;
        ShowKeys(g_pause.movie, g_pause.movie.main_rows, false);
        ps2host::HoldGameInput(true);
        g_held_before = ps2host::PadMenuHeld();
    } else if (!wanted && g_main_on) {
        std::fprintf(stderr, "[menu] PAUSE rows the game's (menu %d options %d restart %d exit %d psm %d)\n",
                     g_pv.menu, g_pause.row, g_pv.restart, g_pv.exit, g_pv.psm);
        g_main_on = false;
        ps2host::SetGameTexts({});
        ps2host::HoldGameInput(false);
        return;
    }
    if (!g_main_on) return;
    // DualShock 2 bits: 0x10 up, 0x40 down, 0x1000 triangle, 0x4000 cross, 0x0008 start, 0x0001 select.
    const u16 held = ps2host::PadMenuHeld();
    const u16 pressed = u16(held & ~g_held_before);
    g_held_before = held;
    if (g_confirm) {
        if (pressed & 0x0050u) {
            g_confirm_row ^= 1;
            PlaySoundOn(c, g_pause, "SND_MM_NAV_UPDN");
        } else if (pressed & 0x4000u) {
            if (g_confirm_row == 0) {
                PlaySoundOn(c, g_pause, "SND_MM_QUIT_YES");
                ps2host::QuitGame();
            } else {
                g_confirm = false;
                PlaySoundOn(c, g_pause, "SND_MM_BACK");
            }
        } else if (pressed & 0x1000u) {
            g_confirm = false;
            PlaySoundOn(c, g_pause, "SND_MM_BACK");
        }
    } else if (pressed & 0x0050u) {
        g_main_row = (g_main_row + ((pressed & 0x40u) ? 1 : kMainRows - 1)) % kMainRows;
        PlaySoundOn(c, g_pause, "SND_MM_NAV_UPDN");
    } else if (pressed & 0x4000u) {
        if (g_main_row == kExitGame) {
            PlaySoundOn(c, g_pause, "SND_MM_SELECT");
            g_confirm = true;
            g_confirm_row = 1;
        } else {
            PassToGame(c, kMain[g_main_row].state);
            return;
        }
    } else if (pressed & 0x1009u) {
        // Triangle (and Start / Select): the game closes its pause as from Continue.
        PassToGame(c, 1);
        return;
    }
    DrawMain();
}

// ---- the title's main rows with EXIT GAME (g_title above) ----
// Places from the game's own rows (build/title_probe/shots, 960 x 720 window): their middle at x 185 of the 512-wide
// frame, the first row's small letters' top at 210, a row every 22.6; the chosen row larger and light. Their letters
// are smaller than the OPTIONS rows' (ours at 1 looked crammed): 0.72, the chosen 0.95.
// The maintainer 2026-12-06 (more space between all rows): a row every 26, not the game's 22.6.
constexpr float kTitleX = 185.0f, kTitleFirst = 206.0f, kTitleStep = 26.0f, kTitleScale = 0.72f,
                kTitleChosenScale = 0.95f;

bool GameOptionsUp();   // options_game.inc: our OPTIONS are up

Screen TitleScreen() {
    Screen s = g_shell;
    s.inst = g_title.inst;
    return s;
}

void DrawTitle() {
    const float aspect = ps2host::WideAspect();
    SetMenuSqueeze(aspect > 1.34f ? (4.0f / 3.0f) / aspect : 1.0f);
    std::vector<ps2host::GameText> texts;
    auto centred = [&](const std::string& s, float y, u32 colour, float scale) {
        MenuText(texts, s, kTitleX - MenuTextWidth(s, scale) / 2, y, colour, false, scale);
    };
    if (g_title.confirm) {
        const auto [first, second] = ExitQuestion();
        centred(first, kTitleFirst, kMenuChosen, kTitleScale);
        if (!second.empty()) centred(second, kTitleFirst + kTitleStep, kMenuChosen, kTitleScale);
        centred(std::string("Yes"), kTitleFirst + 3 * kTitleStep, g_title.confirm_row == 0 ? kMenuChosen : kMenuBlue,
                g_title.confirm_row == 0 ? kTitleChosenScale : kTitleScale);
        centred(std::string("No"), kTitleFirst + 4 * kTitleStep, g_title.confirm_row == 1 ? kMenuChosen : kMenuBlue,
                g_title.confirm_row == 1 ? kTitleChosenScale : kTitleScale);
    } else {
        static const char* const kEnglish[] = {"New Game", "Load", "Options", "Treasures"};
        for (int i = 1; i <= 5; ++i) {
            const std::string words =
                i == 5 ? std::string("Exit Game")
                       : (g_title.words[i - 1].empty() ? std::string(kEnglish[i - 1]) : g_title.words[i - 1]);
            const bool chosen = i == g_title.row;
            centred(MenuTextCovers(words) ? words : std::string(i == 5 ? "Exit Game" : kEnglish[i - 1]),
                    kTitleFirst + kTitleStep * float(i - 1) - (chosen ? 2.0f : 0.0f), chosen ? kMenuChosen : kMenuBlue,
                    chosen ? kTitleChosenScale : kTitleScale);
        }
    }
    ShowMenuTexts(texts);
}

void TitleFrame(lifted::Context& c) {
    if (g_title.pass > 0) {
        --g_title.pass;
        return;
    }
    static const bool enabled = ps2host::Setting("title_rows", "1") != "0";   // probes: the game's own rows
    const bool want = enabled && g_title.up && MovieValid(g_shell.movie) && !g_shell.movie.title_rows.empty() && !GameOptionsUp() &&
                      !g_open && !g_main_on && g_pv.menu == 0 && g_title.inst;
    if (want && !g_title.on) {
        std::fprintf(stderr, "[menu] TITLE rows ours (ShellMenu_State %d)\n", g_title.game_row);
        g_title.on = true;
        g_title.confirm = false;
        g_title.row = std::clamp(g_title.game_row, 1, 4);
        ShowKeys(g_shell.movie, g_shell.movie.title_rows, false);
        ps2host::HoldGameInput(true);
        g_held_before = ps2host::PadMenuHeld();
    } else if (!want && g_title.on) {
        std::fprintf(stderr, "[menu] TITLE rows the game's\n");
        g_title.on = false;
        // Its rows back only while its main rows stay up (ours stepping aside there); leaving them, the game's
        // animation would show them for a moment.
        if (g_title.up && MovieValid(g_shell.movie)) ShowKeys(g_shell.movie, g_shell.movie.title_rows, true);
        ps2host::SetGameTexts({});
        ps2host::HoldGameInput(false);
        return;
    }
    if (!g_title.on) return;
    const Screen s = TitleScreen();
    const u16 held = ps2host::PadMenuHeld();
    const u16 pressed = u16(held & ~g_held_before);
    g_held_before = held;
    if (g_title.confirm) {
        if (pressed & 0x0050u) {
            g_title.confirm_row ^= 1;
            PlaySoundOn(c, s, "SND_MM_NAV_UPDN");
        } else if (pressed & 0x4000u) {
            if (g_title.confirm_row == 0) {
                PlaySoundOn(c, s, "SND_MM_SELECT");
                std::fprintf(stderr, "[menu] TITLE: EXIT GAME\n");
                ps2host::QuitGame();
            } else {
                g_title.confirm = false;
                PlaySoundOn(c, s, "SND_MM_BACK");
            }
        } else if (pressed & 0x1000u) {
            g_title.confirm = false;
            PlaySoundOn(c, s, "SND_MM_BACK");
        }
    } else if (pressed & 0x0050u) {
        g_title.row = (g_title.row - 1 + ((pressed & 0x40u) ? 1 : 4)) % 5 + 1;
        PlaySoundOn(c, s, "SND_MM_NAV_UPDN");
    } else if (pressed & 0x4000u) {
        if (g_title.row == 5) {
            PlaySoundOn(c, s, "SND_MM_SELECT");
            g_title.confirm = true;
            g_title.confirm_row = 1;
        } else {
            // The game's Cross handler acts on /:ShellMenu_State (shell_flp.txt 5106-5141): set it to our row, then
            // the press (still held) goes through to the game for a few pictures.
            static const char* const kDigits[] = {"0", "1", "2", "3", "4"};
            u32 n = PoolString(g_shell.movie, "/:ShellMenu_State"), v = PoolString(g_shell.movie, kDigits[g_title.row]);
            if (!(n && v)) {
                // His session 12-09 22:28: after PAUSE > Quit Game the shell movie came back with the old handle still
                // "valid" but its strings gone ("NOT SET"), the press went to the game on a stale row and the game
                // ended on Load. Look the movie up again; if its strings are still missing, keep the press here.
                g_shell.movie = Movie{};
                FindMovie(g_shell);
                n = PoolString(g_shell.movie, "/:ShellMenu_State");
                v = PoolString(g_shell.movie, kDigits[g_title.row]);
                if (!(n && v)) {
                    std::fprintf(stderr, "[menu] TITLE: row %d not set (shell movie %08X), press kept\n", g_title.row,
                                 g_shell.movie.base);
                    DrawTitle();
                    return;
                }
                std::fprintf(stderr, "[menu] TITLE: shell movie looked up again at %08X (row %d set)\n",
                             g_shell.movie.base, g_title.row);
            }
            SetVar(c, g_title.inst, n, v);
            std::fprintf(stderr, "[menu] TITLE: the press to the game (row %d%s)\n", g_title.row, n && v ? "" : ", NOT SET");
            // The game's rows stay hidden: shown here they stood in its animation to the next page (the maintainer
            // 2026-12-06: "the old menu" flashed up on the way into OPTIONS). Back on its main rows ours take over.
            g_title.on = false;
            g_title.pass = kPassPictures;
            ps2host::SetGameTexts({});
            ps2host::HoldGameInput(false);
            return;
        }
    }
    DrawTitle();
}

// ---- ASPECT RATIO = the game's own widescreen (the maintainer's decision A) ----
// 0x1E17B0(object, on) is what the OPTIONS row did: the projection's aspect (4/3, 16/9) into 0x363210, 0x32ED38 and
// 0x32ED00, the option at object +0x3B4 (saved with the game's settings), the flag 0x2D8068 - the game draws a real
// wide picture (squeezed into the PS2's frame for a 16:9 TV), its menus too. ASPECT RATIO (the engine's line, shown
// once SetWidescreen is called) is the one switch: 4:3 off, 16:9 on; 16:10 and 21:9 on with the projection's aspect
// set to the display's shape (the engine shows the picture in that shape).
constexpr u32 kGameObject = 0x002D7F74u, kWideFlag = 0x002D8068u;
constexpr u32 kAspect[] = {0x00363210u, 0x0032ED38u, 0x0032ED00u};

void WidescreenFrame(lifted::Context& c) {
    const float want_aspect = ps2host::WideAspect();
    const bool want = want_aspect > 1.34f;
    const u32 object = G32(kGameObject);
    if (!object || object >= 0x02000000u) return;
    const bool on = G32(kWideFlag) != 0;
    if (on != want || (want && G32(object + 0x3B4u) == 0)) {
        CallGame(
            c,
            [&](lifted::Context& k) {
                k.r[4] = object;
                k.r[5] = want ? 1u : 0u;
            },
            [](lifted::Context& k) { F_001E17B0(k); });
    }
    if (want) {
        u32 bits;
        std::memcpy(&bits, &want_aspect, 4);
        // All three (0x363210, 0x32ED38, 0x32ED00) get the wide aspect.
        for (int i = 0; i < 3; ++i)
            if (G32(kAspect[i]) != bits) generated::Write32(kAspect[i], bits);
    }
}

}  // namespace

bool MoviePlaying();   // overrides.cpp
bool HudRanRecently(); // overrides.cpp: the HUD's update ran in the last pictures

bool MenuMovieSeen() { return g_movie_seen.load(std::memory_order_relaxed); }

bool GameplayHud() { return g_gameplay_hud.load(std::memory_order_relaxed); }
bool EngineScene() { return g_engine_scene.load(std::memory_order_relaxed); }

bool StartScreenOpen() {
    const int v = g_psm_now.load(std::memory_order_relaxed);
    return v >= 1 && v <= 4;
}

namespace {
// The game's languages (FINDINGS "Language": LanguageLetter's table AFGIJKRSU; the EU disc has F G I R S U), each
// in its own words - Russian in Latin letters until the line can use the Russian shell's Cyrillic font.
struct GameLanguage {
    const char* code;
    const char* name;
    int id;
};
constexpr GameLanguage kLanguages[] = {
    {"en", "English", 8}, {"fr", "Fran\xC3\xA7" "ais", 1}, {"de", "Deutsch", 2},
    {"it", "Italiano", 3}, {"es", "Espa\xC3\xB1ol", 7},
    {"ru", "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9", 6},   // Русский ("Russkij" in western letters)
};

int GameLanguageIdOf(const std::string& code) {
    for (const auto& l : kLanguages)
        if (code == l.code) return l.id;
    return 0;
}

#include "options_game.inc"
}  // namespace

int GameLanguageId() {
    const std::string v = ps2host::Setting("game_language", "");
    for (const auto& l : kLanguages)
        if (v == l.code) return l.id;
    return 0;
}

// The shadows' GAME ENHANCEMENTS (off = the original): the characters' shadows are stencil volumes counted into G,
// moved to alpha, then a DATE-tested darkening of the picture at FBP 0x108 that takes 38 off each channel (FINDINGS
// "Character shadows"; dark floors go black, on the PS2 too). At once, no restart.
// - BETTER SHADOWS (the maintainer 2026-11-27): that darkening's edges softened over 2 GS pixels (a comparison
//   2026-12-01: 2 = clean soft edges; a softer third value not wanted, the maintainer 2026-12-01).
// - NATURAL SHADOWS (the maintainer 2026-12-01): the darkening as a share of the floor's brightness, 80/128 = 62.5 %
//   off - the picture at 0x108 is dark before the game's post-processing brightens it (the hall's floor ~57: the
//   original takes it to 19, -67 %); so as dark as the original in the hall, the storeroom's floor 35 -> 13 instead
//   of black, the floor's own hue kept (replays 2026-12-01; 38/128 was far too light).
void ApplyShadows() {
    ps2host::GpuSetSoftDate(0x108u, ps2host::SettingOn("better_shadows", false) ? 2u : 0u,
                            ps2host::SettingOn("natural_shadows", false) ? 80u : 0u);
}

// ALPHA TEST (the maintainer 2026-12-03, "A now, B later"; docs\gpu_gap_pcsx2_2026-12-03.md): the game's alpha test
// that keeps the colour of failing pixels but not their depth (AFAIL RGB_ONLY, ZTST GEQUAL; ~1,500 a frame in the
// fight, characters overlapping themselves). ACCURATE = exact, a batch break wherever a primitive overlaps an
// earlier one (~3,200 GPU draws a frame); FAST = PCSX2's default, both passes over the whole batch (~225 draws,
// +9 % at 1080p; ~0.9 % of pixels differ, invisible side by side). At once, no restart.
constexpr const char* kAlphaTestDefault = "fast";
void ApplyAlphaTest() {
    ps2host::GpuSetAlphaTestFast(ps2host::Setting("alpha_test", kAlphaTestDefault) == "fast");
}

// FEEDBACK (P1/P 2026-12-10, engine 0b2706c; his fight recording's lightning casts): the heat-haze fans that read the
// picture they draw on (~5,600 a cast frame, each a batch end + copy, 21-26 pictures a second). ACCURATE = exact;
// FAST = PCSX2's way, a run of same-state fans stays one batch reading the picture as it was at the run's start
// (his fight 77.5 -> 98.2 pics/s, worst 22.9 -> 61.1; only the haze's wobble differs, invisible on stills).
// pc_settings.ini feedback=fast|accurate, no menu line yet. Default FAST PENDING HIS OK (his eye on the moving haze).
constexpr const char* kFeedbackDefault = "fast";
void ApplyFeedback() {
    ps2host::GpuSetFeedbackFast(ps2host::Setting("feedback", kFeedbackDefault) == "fast");
}

void TakeSettingsAtStart() {
    g_language_at_start = ps2host::Setting("game_language", "");
    opt::AddRestartKey("game_language", [] { return ps2host::Setting("game_language", ""); });
    ApplyShadows();
    ApplyAlphaTest();
    ApplyFeedback();
}

// A GAME ENHANCEMENTS line ON / OFF over `setting` (off by default = the original), applied at once (the shadows'
// through ApplyShadows; BLOOD STAYS reads its setting each time it acts, overrides.cpp BloodDraw).
opt::PortLine EnhancementLine(const char* label, const char* setting) {
    opt::PortLine line;
    line.page = opt::kEnhance;
    line.label = label;
    line.values = {"OFF", "ON"};
    // ON for "1" and the launcher's "on" alike (SettingOn; before 2026-12-08 the launcher's blood_stays=on showed OFF).
    line.get = [setting] { return ps2host::SettingOn(setting, false) ? std::string("ON") : std::string("OFF"); };
    line.step = [setting](int) {
        ps2host::SetSetting(setting, ps2host::SettingOn(setting, false) ? "0" : "1");
        ApplyShadows();
    };
    line.reset = [setting] {
        ps2host::SetSetting(setting, "0");
        ApplyShadows();
    };
    return line;
}

void RegisterOptionsPage() {
    // The game's own wide picture: wide whenever its widescreen is on, but for the 4:3 movies.
    // A movie (4:3 PSS) between bars, or stretched with STRETCH CUTSCENES on (issue #4, 12-08: "i choosed to play the
    // cutscenes in fullscreen but they still play in 4:3" - the setting was never read here).
    ps2host::SetWidescreen([] {
        return G32(kWideFlag) != 0 && (!MoviePlaying() || ps2host::SettingOn("stretch_cutscenes", false));
    });
    // CUTSCENE ASPECT RATIO (his order 2026-12-12; P's engine row + bars, af6ac42): the in-engine scenes - staged to
    // the 4:3 edge only - between bars of the shape he picks (default: the ASPECT RATIO, no bars).
    ps2host::SetEngineCutscene([] { return EngineScene(); });
    // The release's defaults are the engine's but CUTSCENE ENHANCEMENT on (his decision 2026-12-12: "alles auf
    // standard außer cutscene enhancements das auf on"): a port default, never written (reset gives it too).
    ps2host::SetSettingDefault("cutscene_enhancement", "on");
    // VOICE VOLUME at its most (400 %) unless the player moves it (his decision 2026-12-13: for this game only - the
    // engine's own fallback is the game's level, 100 %).
    ps2host::SetSettingDefault("voice_volume", "10");
    ps2host::Override(0x00151FB0u, OnMovieSetVar,
                      "menu movie set-variable - RECOMP OPTIONS on the OPTIONS screen's Widescreen row (M4)");
    // GoW's buttons on its menus: Cross chooses, Triangle goes back; Square resets a line to its default.
    opt::SetButtons(0x4000u, 0x1000u, 0x8000u);
    // BUTTON MAPPING (CONTROLS) in the game's look, not the engine's overlay (his session 2026-12-09).
    ps2host::SetControlsLook(ControlsLook);
    // FRAME RATE (M3/M4, the maintainer 2026-11-24: 60 Hz, a 120 Hz mode as with Tony Hawk): the game's logic rate,
    // logic_hz - taken at the next start (MainRoutine writes the 28 timing values and the guest rate once). First on
    // PERFORMANCE (port lines come before the engine's there), as the standard order has it. Added at boot, before
    // the pages first open (RESTART NEEDED compares against the values then).
    opt::PortLine rate;
    rate.page = opt::kRate;
    rate.label = "FRAME RATE";
    rate.values = {"60", "120"};
    rate.get = [] { return ps2host::Setting("logic_hz", "60") == "120" ? std::string("120") : std::string("60"); };
    rate.step = [](int) {
        ps2host::SetSetting("logic_hz", ps2host::Setting("logic_hz", "60") == "120" ? "60" : "120");
    };
    rate.reset = [] { ps2host::SetSetting("logic_hz", "60"); };
    rate.restart = true;
    opt::AddPortLine(rate);
    // VU FLOAT on PERFORMANCE (the maintainer 2026-12-05: "as long as no visible difference, the logical choice"):
    // the VU1 programs' floats relaxed (FAST, the default, +13 % at 1080p/120; a few geometry pixels differ by up to 4
    // levels, never the HUD) or EXACT (the console's, every pixel; the pixel references run with it). Both VU1 code
    // variants are in the exe (game.json vu_float_option); the host chooses once at start, so after a restart. VU0
    // micro and the EE's macro VU0 stay exact either way. The value was "PCSX2" until 2026-12-06 (the maintainer: no
    // emulator name): an ini with "pcsx2" still reads as FAST (anything but "exact" is).
    opt::PortLine vu_float;
    vu_float.page = opt::kOptionP;     // (OPTION-P since 12-10, his OK 22:50: the emulation's own settings)
    vu_float.label = "VU FLOAT";
    vu_float.values = {"FAST", "EXACT"};
    vu_float.get = [] {
        return ps2host::Setting("vu_float", "fast") == "exact" ? std::string("EXACT") : std::string("FAST");
    };
    vu_float.step = [](int) {
        ps2host::SetSetting("vu_float", ps2host::Setting("vu_float", "fast") == "exact" ? "fast" : "exact");
    };
    vu_float.reset = [] { ps2host::SetSetting("vu_float", "fast"); };
    vu_float.restart = true;
    opt::AddPortLine(vu_float);
    // ALPHA TEST on OPTION-P (was RENDERING until 12-10; ApplyAlphaTest): ACCURATE / FAST.
    opt::PortLine alpha;
    alpha.page = opt::kOptionP;
    alpha.label = "ALPHA TEST";
    alpha.values = {"ACCURATE", "FAST"};
    alpha.get = [] {
        return ps2host::Setting("alpha_test", kAlphaTestDefault) == "fast" ? std::string("FAST")
                                                                            : std::string("ACCURATE");
    };
    alpha.step = [](int) {
        ps2host::SetSetting("alpha_test",
                            ps2host::Setting("alpha_test", kAlphaTestDefault) == "fast" ? "accurate" : "fast");
        ApplyAlphaTest();
    };
    alpha.reset = [] {
        ps2host::SetSetting("alpha_test", kAlphaTestDefault);
        ApplyAlphaTest();
    };
    opt::AddPortLine(alpha);
    // GAME ENHANCEMENTS' lines - the group appears with them. BLOOD STAYS (the maintainer 2026-11-26 / 12-01: the
    // blood on floors no longer fades; overrides.cpp BloodDraw).
    opt::AddPortLine(EnhancementLine("BETTER SHADOWS", "better_shadows"));
    opt::AddPortLine(EnhancementLine("NATURAL SHADOWS", "natural_shadows"));
    opt::AddPortLine(EnhancementLine("BLOOD STAYS", "blood_stays"));
    // AUTO QTE (the maintainer 2026-12-06 / 12-08; overrides.cpp QteCheck): the button prompts and stick turns - OFF the
    // original, ANY INPUT any button / any stick turn counts as the asked one, AUTO they pass without input. At once.
    opt::PortLine qte;
    qte.page = opt::kEnhance;
    qte.label = "AUTO QTE";
    qte.values = {"OFF", "ANY INPUT", "AUTO"};
    qte.get = [] {
        const std::string v = ps2host::Setting("auto_qte", "off");
        return v == "auto" ? std::string("AUTO") : v == "any" ? std::string("ANY INPUT") : std::string("OFF");
    };
    qte.step = [](int dir) {
        static const char* const kKeys[] = {"off", "any", "auto"};
        const std::string v = ps2host::Setting("auto_qte", "off");
        const int at = v == "auto" ? 2 : v == "any" ? 1 : 0;
        ps2host::SetSetting("auto_qte", kKeys[(at + (dir < 0 ? 2 : 1)) % 3]);
    };
    qte.reset = [] { ps2host::SetSetting("auto_qte", "off"); };
    opt::AddPortLine(qte);
    // ONE-PRESS MASH (the maintainer 2026-12-08; overrides.cpp MashScene/MashMeter): the mash scenes - OFF the original,
    // ON one press does it, AUTO no press. At once.
    opt::PortLine mash;
    mash.page = opt::kEnhance;
    mash.label = "CIRCLE MASH";     // (ONE-PRESS MASH until 12-09: his "button mash kreis", Circle only)
    mash.values = {"OFF", "ON", "AUTO"};
    mash.get = [] {
        const std::string v = ps2host::Setting("one_press_mash", "off");
        return v == "auto" ? std::string("AUTO") : v == "on" ? std::string("ON") : std::string("OFF");
    };
    mash.step = [](int dir) {
        static const char* const kKeys[] = {"off", "on", "auto"};
        const std::string v = ps2host::Setting("one_press_mash", "off");
        const int at = v == "auto" ? 2 : v == "on" ? 1 : 0;
        ps2host::SetSetting("one_press_mash", kKeys[(at + (dir < 0 ? 2 : 1)) % 3]);
    };
    mash.reset = [] { ps2host::SetSetting("one_press_mash", "off"); };
    opt::AddPortLine(mash);
    // ONE-PRESS HOLD (the maintainer 2026-12-08; overrides.cpp HoldPad): "R1 hold" prompts (chests) take one press.
    opt::AddPortLine(EnhancementLine("ONE PRESS CHESTS", "one_press_hold"));   // (ONE-PRESS HOLD until 12-09, his naming)
    // NO KICK CHARGE (the maintainer 2026-12-13; overrides.cpp KickCharge): a held block's kick (Cross held) at full
    // strength at once. (INSTANT KICK until 12-13 - his renaming; the ini key stays instant_kick, so a saved choice
    // carries over.)
    opt::AddPortLine(EnhancementLine("NO KICK CHARGE", "instant_kick"));
    // SKIP CUTSCENES (issue #8, the maintainer 2026-12-13; overrides.cpp SetMovieSkippable): every movie skippable
    // with the game's face buttons on its first viewing too (the original: from the second on). Next movie on.
    opt::AddPortLine(EnhancementLine("SKIP CUTSCENES", "skip_cutscenes"));
    // LANGUAGE (the maintainer 2026-11-23: no goLangSelect, the language here; Russian included): texts and voices,
    // the game's six (its shell, texts and voices per language) - set at its boot screen (overrides.cpp BootScreens),
    // so taken at the next start. Unset: the console's language (the game's own mapping); Square: back to that.
    // Since the maintainer's layout of 2026-11-26 a row of the game's OPTIONS (options_game.inc), not Recomp
    // Options' - which leaves LANGUAGE and BUTTON MAPPING (now under CONTROLS) off its top page. The language this
    // run starts with: TakeSettingsAtStart (the main routine), once the settings are in.
    opt::SetTopLines(false, false);
    // The game's own "Sound Mode: Surround" (its Dolby Pro Logic II matrix in the stereo pair) out as 5.1 on a
    // 5.1 device (the maintainer 2026-11-26: no option of ours, the game's bridged; engine 8d62922). Its value is
    // the game object's +0x3BC (0 Mono, 1 Stereo, 2 Surround) - read by the audio thread, a plain word.
    ps2host::SetSurroundSource([]() -> bool {
        const u32 object = G32(kGameObject);
        return object && object < 0x02000000u && G32(object + 0x3BCu) == 2;
    });
}

void OptionsPageFrame(lifted::Context& c) {
    WidescreenFrame(c);
    // GameplayHud: no page of ours, no pause menu, no Start screen, the title's shell movie gone (once a picture).
    {
        // (Not the title's shell movie: it stays loaded in play - run 2026-12-12 horplus_329hor.)
        const bool shell = !HudRanRecently();
        const bool hud = !g_open && !g_go && g_pv.menu == 0 && !(g_pv.psm >= 1 && g_pv.psm <= 4) && !shell;
        if (hud != g_gameplay_hud.load(std::memory_order_relaxed))
            std::fprintf(stderr, "[menu] gameplay HUD %d (open %d go %d pause %d psm %d shell %d)\n", int(hud),
                         int(g_open != nullptr), int(g_go != nullptr), g_pv.menu, g_pv.psm, int(shell));
        g_gameplay_hud.store(hud, std::memory_order_relaxed);
        // An in-engine scene (CUTSCENE ASPECT RATIO, his wish 2026-12-12: the scenes are staged to the 4:3 edge only -
        // the throne scene's servants walk in from off-screen): the game started (ShellState 1; the title is 0), its
        // HUD not at work or hidden (noHUD), no menu or Start screen, no movie (those are 4:3 PSS of their own). The
        // opening's throne scene: before the HUD loads (run cutvars_329). Logged with the picture for his sessions.
        // ...and not in the ~80 pictures after a pause or a page closed: the HUD stays still while the pause fades out
        // (his hud22/hud23 sessions: 85 / 82 pictures of bars right after PauseMenu_State 0). 150 pictures' grace.
        static u64 menu_seen = 0;
        const u64 now = ps2host::GuestFrame();
        const bool menu_up = g_open || g_go || g_pv.menu != 0 || (g_pv.psm >= 1 && g_pv.psm <= 8);
        if (menu_up) menu_seen = now;
        const bool scene = g_pv.shell_state == 1 && (shell || g_pv.no_hud != 0) && !menu_up &&
                           now - menu_seen > 150 && !MoviePlaying();
        if (scene != g_engine_scene.load(std::memory_order_relaxed))
            std::fprintf(stderr, "[menu] in-engine scene %d at picture %llu (hud %d noHUD %d psm %d)\n", int(scene),
                         (unsigned long long)ps2host::GuestFrame(), int(!shell), g_pv.no_hud, g_pv.psm);
        g_engine_scene.store(scene, std::memory_order_relaxed);
    }
    // A screen's OPTIONS came up: ours over them (back from Controller Display: on CONTROLS, its row).
    if (g_go_want) {
        Screen* want = g_go_want;
        g_go_want = nullptr;
        if (!g_go && !g_open && MovieValid(want->movie)) {
            std::fprintf(stderr, "[menu] OPTIONS (%s): ours\n", want->state);
            GoOpen(*want, g_go_return_controls ? kGControls : kGTop, 0);
            g_go_return_controls = false;
            g_pass = 0;
        }
    }
    // The legend's button symbols follow the player's device and bindings (Option P prompts): redrawn when they
    // change - our OPTIONS and RECOMP OPTIONS pages (the engine's own pages draw themselves).
    static std::uint64_t prompts_seen = 0;
    if (const std::uint64_t now = ps2host::prompts::Generation(); now != prompts_seen) {
        prompts_seen = now;
        if (g_open && opt::IsOpen()) Draw();
        else if (g_go && !ps2host::PcPanelOpen()) DrawGameOptions();
    }
    if (!g_open) {
        if (g_go) {
            GoFrame(c);
        } else {
            MainFrame(c);
            TitleFrame(c);
        }
        return;
    }
    Screen& s = *g_open;
    // The movie gone under us (a load, the pause closed by the game): our pages close, the game hears again.
    if (!MovieValid(s.movie)) {
        opt::Close();
        g_open = nullptr;
        g_go = nullptr;
        g_main_on = false;
        ps2host::SetGameTexts({});
        ps2host::HoldGameInput(false);
        return;
    }
    // DualShock 2 bits (libpad's order): 4 up, 5 right, 6 down, 7 left, 12 triangle, 13 circle, 14 cross, 15 square.
    const u16 held = ps2host::PadMenuHeld();
    const u16 pressed = u16(held & ~g_held_before);
    g_held_before = held;
    opt::Input(held, pressed, [&](opt::Sound snd) {
        PlaySound(c, snd == opt::Sound::kMove ? "SND_MM_NAV_UPDN" : "SND_MM_SELECT");
    });
    if (!opt::IsOpen()) {
        // Back from Recomp Options' top page: on our OPTIONS, its row, the game still held.
        PlaySound(c, "SND_MM_BACK");
        g_open = nullptr;
        g_held_before = held;
        if (g_go) {
            g_go_page = kGTop;
            g_go_row = kTopRecompRow;
            DrawGameOptions();
        } else {
            ps2host::SetGameTexts({});
        }
        return;
    }
    Draw();
}

}  // namespace gow2
