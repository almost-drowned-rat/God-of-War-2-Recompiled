/*
 * God of War II's host implementations of guest functions.
 *
 * An override replaces the translated function at its address: the way a port
 * redirects code that drives hardware the host provides differently, and the
 * way the PC features hook in (a settings menu in the game's own menus,
 * widescreen, the mouse's targets). Register them here with
 * ps2host::Override(address, function, "why"); the original stays callable as
 * F_<ADDRESS>(c). See the engine's docs/PORTING.md and the ps2-port skill.
 *
 * Override as little as possible: the game's own code is the point.
 */

#include "menu_font.h"
#include "options_page.h"
#include "ps2host/disc.h"
#include "ps2host/host.h"
#include "ps2host/iop_vm.h"
#include "ps2host/mc2.h"
#include "ps2host/memory.h"
#include "ps2host/prompts.h"
#include "ps2host/run.h"
#include "ps2host/settings.h"
#include "ps2host/texture_pack.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <condition_variable>
#include <cstdarg>
#include <string>
#include <thread>
#include <vector>

void F_00191978(lifted::Context& c);   // the movie loop's "finished?" (lifted)
void F_00190CF8(lifted::Context& c);   // the movie's "skippable" flag 0x2D7B24 = a0 (lifted)
void F_001904C8(lifted::Context& c);   // the movie's read callback (lifted)
void F_002AFAE8(lifted::Context& c);   // sceMpegDemuxPss (lifted)
void F_00192788(lifted::Context& c);   // the movie's audio stream callback (lifted; registered via 0x2AFB08)
void F_00191900(lifted::Context& c);   // the movie's audio ring drain (lifted; calls its sender a0)
void F_002A8300(lifted::Context& c);   // the IOP voice's play position (989snd sync RPC, command 0x5B) (lifted)
void F_001584B0(lifted::Context& c);   // the HUD's item swap free (a0 owner, a1 the item -> pool free at 0x158504) (lifted)
void F_00216270(lifted::Context& c);   // spend magic (a0 the character, f12 the amount) (lifted)
void F_00216388(lifted::Context& c);   // "enough magic for this?" (lifted)
void F_002A78D0(lifted::Context& c);   // the 989snd command queue (lifted)
void F_0025BBA8(lifted::Context& c);   // the boot screens' state machine (lifted)
void F_0026E858(lifted::Context& c);   // a save's screen bits -> BootUp_WideScreen / BootUp_ProgressiveScan (lifted)
void F_00146388(lifted::Context& c);   // the game's main routine, called once from the entry (lifted)
void F_002A8930(lifted::Context& c);   // the movie player's vertical-blank handlers (lifted)
void F_002A8A58(lifted::Context& c);
void F_001EF7D0(lifted::Context& c);   // SetLanguage(id) (lifted)
void F_00174B08(lifted::Context& c);   // a movie object's resource list: each one's reference added (lifted)
void F_00189ED8(lifted::Context& c);   // the timing core, once a picture (lifted)
void F_0017F370(lifted::Context& c);   // the loader's wait-loop body: 0x2A72C0 (SIF) + 0x17EF68 (stream) (lifted)
void F_0024AC80(lifted::Context& c);   // a pair test over two objects' rings (lifted; the --gpu stall, check_rings)
void F_001757B8(lifted::Context& c);   // an object's VIF1 packet (lifted; the fans, check_palette)
void F_00186C00(lifted::Context& c);   // the frame's end: waits for the previous picture's end (lifted)
void F_0018AB28(lifted::Context& c);   // its calls, in its order (lifted)
void F_0018ABC8(lifted::Context& c);   // the wait for the picture's end as a function of its own (lifted)
void F_0014D800(lifted::Context& c);
void F_0025ED38(lifted::Context& c);
void F_00186B30(lifted::Context& c);
void F_00186A40(lifted::Context& c);   // the next picture's start: 0x2D7A94 = 1 (0x186A80)
void F_0016C498(lifted::Context& c);   // a drawing routine; its blood marks' group among them (lifted)
void F_001A9F10(lifted::Context& c);   // the QTE prompt's check, each frame (lifted)
void F_001F11E0(lifted::Context& c);   // the push-block move's update: the kick's charge timer among it (lifted)
void F_00177008(lifted::Context& c);   // a camera's projection: its extents +0x380 / +0x384 (lifted)
void F_0025CE20(lifted::Context& c);   // the HUD's update (calls the prompt slots 0x25BAD0) (lifted)
void F_00216530(lifted::Context& c);   // the left stick's direction as one of 8 (lifted)
void F_00239CF8(lifted::Context& c);   // (stick / camera helpers: counted by the prompt log)
void F_00239BC0(lifted::Context& c);
void F_002164D8(lifted::Context& c);
void F_00216508(lifted::Context& c);
void F_0019BB38(lifted::Context& c);   // a Circle mash meter, each frame (meter 0x2D7B68, lifted)
void F_001A55D8(lifted::Context& c);   // the other Circle mash meter, each frame (meter 0x36A280, lifted)
void F_001A99E8(lifted::Context& c);   // the mash meter of doors, levers, struggles, each frame (meter 0x32FDC4, lifted)
void F_002165B8(lifted::Context& c);   // "was button a1 just pressed?" for an object (lifted)
void F_001E75B8(lifted::Context& c);   // the HUD symbol: made an instance of its movie (a0 hud, a1 symbol) (lifted)
void F_0025A9A0(lifted::Context& c);   // a HUD button symbol: slot a0 shows symbol a1 (0 hides it) (lifted)

namespace {

// AUTO QTE (GAME ENHANCEMENTS, the maintainer 2026-12-06 / 12-08; OFF = the original). The prompts' check
// 0x1A9F10 runs each frame while a QTE asks for something; its state at 0x337120: +0 the prompt's data, +4 (u16) the
// kind - 0..3 a button (the press bit 1 << (kind + 4) in the pad's new presses, pad +0x28 & (pad +0x28 ^ pad +0x2C);
// any other new press fails it), 4 and up a turn of the stick (0x216530 gives the stick's direction 0..7, the turn's
// directions at 0x32FD98 + (kind - 4) * 5, +8 the step reached, +9 the last direction). The pad: **(*(0x2D80C4) + 4).
// ANY INPUT: any new press is the asked button, any change of the stick's direction the next one asked. AUTO: both
// each frame without input. The game's own check runs and decides (its sound, its success); only what it reads is
// set, for the call alone - the pad's words put back after it.
constexpr u32 kQteState = 0x00337120u, kQteTurns = 0x0032FD98u, kQtePlayer = 0x002D80C4u;
int g_qte_mode = 0;          // during the check: 1 ANY INPUT, 2 AUTO (0: not in it)

int QteMode() {
    const std::string v = ps2host::Setting("auto_qte", "off");
    return v == "auto" ? 2 : v == "any" ? 1 : 0;
}

void QteCheck(lifted::Context& c) {
    const int mode = QteMode();                                 // read each time: the menu line acts at once
    const u32 player = u32(generated::ReadU32(kQtePlayer));
    if (mode == 0 || player == 0) {
        F_001A9F10(c);
        return;
    }
    const u32 kind = u32(generated::ReadU32(kQteState + 4)) & 0xFFFFu;
    if (kind >= 4) {                                            // a stick turn: 0x216530's answer (StickDirection)
        g_qte_mode = mode;
        F_001A9F10(c);
        g_qte_mode = 0;
        return;
    }
    const u32 pad = u32(generated::ReadU32(u32(generated::ReadU32(player + 4))));
    if (pad == 0) {
        F_001A9F10(c);
        return;
    }
    const u32 now = u32(generated::ReadU32(pad + 0x28)), before = u32(generated::ReadU32(pad + 0x2C));
    const u32 asked = 1u << (kind + 4);
    if (mode == 1 && (now & (now ^ before)) == 0) {             // ANY INPUT: nothing pressed this frame
        F_001A9F10(c);
        return;
    }
    generated::Write32(pad + 0x2C, before & ~asked);            // the asked button alone, new this frame
    generated::Write32(pad + 0x28, (before & ~asked) | asked);
    F_001A9F10(c);
    generated::Write32(pad + 0x28, now);
    generated::Write32(pad + 0x2C, before);
}

// The prompt log's input questions: which code asks the stick / buttons (function, asker) - counted on the EE
// thread, written with each state line (the statue's second stage, "stick left and right", 12-08 23:25: unknown).
std::vector<std::pair<u64, u32>> g_asks;
void CountAsk(u32 fn, u32 ra) {
    const u64 key = (u64(fn) << 32) | ra;
    for (auto& [k, n] : g_asks)
        if (k == key) { ++n; return; }
    if (g_asks.size() < 64) g_asks.push_back({key, 1});
}
template <u32 Fn, void (*Lifted)(lifted::Context&)>
void Counted(lifted::Context& c) {
    CountAsk(Fn, u32(c.r[31]));
    Lifted(c);
}

// The stick's direction (0..7); inside an AUTO QTE / ANY INPUT turn: the direction the turn asks next (ANY INPUT:
// once the stick's direction changed).
void StickDirection(lifted::Context& c) {
    CountAsk(0x00216530u, u32(c.r[31]));
    F_00216530(c);
    if (g_qte_mode == 0) return;
    const u32 kind = u32(generated::ReadU32(kQteState + 4)) & 0xFFFFu;
    const u32 steps = u32(generated::ReadU32(kQteState + 8));
    const u32 step = steps & 0xFFu, last = (steps >> 8) & 0xFFu;
    if (kind < 4 || step >= 5) return;
    const u32 asked = generated::ReadU8(kQteTurns + (kind - 4) * 5 + step);
    if (asked == 0xFFu) return;
    if (g_qte_mode == 2 || (u32(c.r[2]) & 0xFFu) != last) c.r[2] = asked;
}

// ONE-PRESS MASH (GAME ENHANCEMENTS, the maintainer 2026-12-08; OFF = the original): the mash scenes fill a meter
// per new press that drains each frame. Doors, levers, the Colossus' foot (his session 12-08: only this one ran):
// 0x1A99E8, which asks 0x2165B8 "was the scene's button (its data +0x18) just pressed?" - MashAsk answers yes.
// Two more handlers, 0x19BB38 and 0x1A55D8 (Circle, +1.0 a press), read the press themselves
// (pad+0x28 & (pad+0x28 ^ pad+0x2C), bit 0x20) - MashMeter sets the pad words. ON: after one real press the
// handler sees a new press every frame until the scene ends (no call for half a second ends the latch); AUTO: from
// the first frame, no press at all. The pad words are set for the call alone and put back; the game's own meter,
// animation and sound decide.
constexpr u32 kMashCircle = 0x20u;
int MashMode() { const std::string v = ps2host::Setting("one_press_mash", "off"); return v == "auto" ? 2 : v == "on" ? 1 : 0; }
template <void (*Handler)(lifted::Context&)>
void MashMeter(lifted::Context& c) {
    static std::chrono::steady_clock::time_point last_call{};
    static bool latched = false;
    const auto now_t = std::chrono::steady_clock::now();
    const int mode = MashMode();
    if (now_t - last_call > std::chrono::milliseconds(500)) {
        latched = false;
        std::fprintf(stderr, "[mash] Circle meter %s starts, one_press_mash %s\n",
                     Handler == F_0019BB38 ? "0x19BB38" : "0x1A55D8", mode == 2 ? "auto" : mode == 1 ? "on" : "off");
    }
    last_call = now_t;
    const u32 player = u32(generated::ReadU32(kQtePlayer));
    if (mode == 0 || player == 0) { latched = false; Handler(c); return; }
    const u32 pad = u32(generated::ReadU32(u32(generated::ReadU32(player + 4))));
    if (pad == 0) { Handler(c); return; }
    const u32 now = u32(generated::ReadU32(pad + 0x28)), before = u32(generated::ReadU32(pad + 0x2C));
    if ((now & (now ^ before)) & kMashCircle) latched = true;
    if (mode == 1 && !latched) { Handler(c); return; }
    generated::Write32(pad + 0x2C, before & ~kMashCircle);
    generated::Write32(pad + 0x28, (before & ~kMashCircle) | kMashCircle);
    Handler(c);
    generated::Write32(pad + 0x28, now);
    generated::Write32(pad + 0x2C, before);
}

void PLog(const char* fmt, ...);
std::atomic<u32> g_given[8] = {};      // each HUD slot's symbol as the game gave it (the prompt log)
// The scene meter 0x1A99E8: while it runs, its button question goes to MashAsk.
int g_mash_scene = 0;                                  // the mode while 0x1A99E8 runs, else 0
bool g_mash_latched = false;
std::chrono::steady_clock::time_point g_mash_last{};
bool GameStick(float* x, float* y);
// The meter's setting (his decision 12-09 00:15: "die kreisbewegung und halbkreise gehören nicht zu one press mash,
// unter one press mash fallen die mash circle"): a stick-turning meter (button 4) is AUTO QTE's (off / any input /
// auto), the button ones (Circle, ..., L1 / R1 in turn) ONE-PRESS MASH's.
int MeterMode(u32 cfg) {
    return cfg != 0 && generated::ReadU8(cfg + 0x18) == 4 ? QteMode() : MashMode();
}
void MashScene(lifted::Context& c) {
    const int mode = MeterMode(u32(generated::ReadU32(0x0032FDB8u)));
    const auto now_t = std::chrono::steady_clock::now();
    if (now_t - g_mash_last > std::chrono::milliseconds(500)) {
        g_mash_latched = false;
        const u32 cfg = u32(generated::ReadU32(0x0032FDB8u));
        const bool stick = cfg != 0 && generated::ReadU8(cfg + 0x18) == 4;
        std::fprintf(stderr, "[mash] scene meter 0x1A99E8 starts: button %u, %s %s\n",
                     cfg ? unsigned(generated::ReadU8(cfg + 0x18)) : 0xFFu, stick ? "auto_qte" : "one_press_mash",
                     mode == 2 ? "auto" : mode == 1 ? (stick ? "any" : "on") : "off");
    }
    g_mash_last = now_t;
    {   // the prompt log: each meter's data as it comes (a scene may run several, one after the other)
        static u32 cfg_was = 0;
        const u32 cfg_now = u32(generated::ReadU32(0x0032FDB8u));
        if (cfg_now != cfg_was && cfg_now != 0) {
            auto fl = [](u32 at) { const u32 v = u32(generated::ReadU32(at)); float r; std::memcpy(&r, &v, 4); return r; };
            PLog("scene meter data %08X: limit %.2f, idle limit %.2f, pace %.3f, step %.3f, drain %.3f, button %u, flags %02X; "
                 "one_press_mash %d", unsigned(cfg_now), fl(cfg_now), fl(cfg_now + 4), fl(cfg_now + 8), fl(cfg_now + 0xC),
                 fl(cfg_now + 0x10), unsigned(generated::ReadU8(cfg_now + 0x18)), unsigned(generated::ReadU8(cfg_now + 0x19)), mode);
        }
        cfg_was = cfg_now;
    }
    // A press adds the scene's step (data +0xC) times (time since the last press (0x32FDBC) / the scene's pace
    // (data +8)), capped at the full step, and sets that time to 0 - so a press every frame adds nothing (his session
    // 12-08: [mash] first press seen, the door stayed). While we answer the presses, the time is the pace: every
    // press a full step.
    const u32 cfg = u32(generated::ReadU32(0x0032FDB8u));
    // ON on an L1 / R1 meter (button 5), and ANY INPUT on a stick-turning one (4) once the stick moves: answered from
    // then - the statue's (his session 12-08 23:12) gives 1 s to begin (its idle limit) and no turn of his was
    // counted in time; the symbol stays.
    if (cfg != 0 && mode == 1 && !g_mash_latched) {
        const u32 button = generated::ReadU8(cfg + 0x18);
        float x = 0, y = 0;
        if (button == 5 || (button == 4 && GameStick(&x, &y) && x * x + y * y > 0.25f)) {
            g_mash_latched = true;
            PLog("scene meter button %u: answered from now on (%s)", unsigned(button),
                 button == 4 ? "auto_qte any input, the stick moved" : "one_press_mash on");
        }
    }
    if (cfg != 0 && (mode == 2 || g_mash_latched))
        generated::Write32(0x0032FDBCu, u32(generated::ReadU32(cfg + 0x8)));
    g_mash_scene = mode;
    F_001A99E8(c);
    g_mash_scene = 0;
}
// Doors (his words 12-08: "first R1, then the prompt to spam Circle"): the grab handler 0x1F11E0 asks, while the
// grabbed object waits in its pose 0x60, at 0x1F1B3C "was its button (object +0x70) just pressed?" - each yes one
// lift step. The object is the grabber's +0x18C (the grabber in s1 there). ON: after one real press on this object
// (a new object, or 3 s without the question, start over); AUTO: always.
void MashGrab(lifted::Context& c, u32 button) {
    static u32 object_was = 0;
    static bool latched = false;
    static std::chrono::steady_clock::time_point last{};
    const int mode = MashMode();
    const u32 grabber = u32(c.r[17]);
    const u32 object = grabber ? u32(generated::ReadU32(grabber + 0x18C)) : 0;
    F_002165B8(c);
    if (mode == 0) return;
    const auto now_t = std::chrono::steady_clock::now();
    if (object != object_was || now_t - last > std::chrono::seconds(3)) {
        latched = false;
        object_was = object;
        std::fprintf(stderr, "[mash] grab mash 0x1F11E0 starts: object %08X button %u, one_press_mash %s\n", object,
                     button, mode == 2 ? "auto" : "on");
    }
    last = now_t;
    if (u32(c.r[2]) != 0 && !latched) {
        latched = true;
        std::fprintf(stderr, "[mash] grab: first press seen (button %u)\n", button);
    }
    if (mode == 2 || latched) c.r[2] = 1;
}
// AUTO hides the symbols (his wish 12-08: "bei auto alle symbole ausblenden, bei qte und kreis qte"): 0x25A9A0(slot,
// symbol) puts a symbol into the HUD's table (0x335A50 + slot*4), 0 hides it. Slot 3 = the QTE prompt (0x1A9E48 ..
// 0x1AA4F4: buttons, stick turns) - hidden with auto_qte=auto. Slot 4 = the mash symbol (SCR_EarthRain,
// SCR_Lightning, 0x1B6830/0x1B68D8) - hidden with one_press_mash=auto. Slot 2 = the grab prompt of 0x21C0A0 (at
// 0x21C1C8): only its Circle-mash symbol (PB_CircleBtnSmash, taken when the object's data (+0x1F0) has +0x70 == 1 and
// +0x71 bit 2) - hidden with one_press_mash=auto; other grab prompts stay. ON / ANY INPUT keep every symbol.
// A symbol's handle by its name (0x181220, as the game asks it: the Circle-mash symbol PB_CircleBtnSmash 0x2EA538, the
// plain Circle PB_CircleBtn 0x2EAC20); registers put back afterwards, the loop budget kept (as CallGame).
u32 SymbolNamed(lifted::Context& c, u32 name) {
    const lifted::Context saved = c;
    c.r[4] = name;
    c.r[5] = 0;
    lifted::Call(c, 0x00181220u, u32(saved.r[31]));
    const u32 handle = u32(c.r[2]);
    const s64 budget = c.budget;
    const u32 attention = c.attention;
    c = saved;
    c.budget = budget;
    c.attention = attention;
    return handle;
}
// The door's Circle (ONE-PRESS MASH ON, his wish 12-08 22:15: "das neue original symbol ... verkleinern und an die
// position setzen"): the game's own PB_CircleBtn, as on the Colossus, but smaller and in the old mash symbol's place
// (bottom left). The HUD makes the symbol an instance of its movie (0x1E75B8 -> 0x1582D0, kept at hud+0x1FDC, its
// symbol at hud+0x1FE0); the instance's place and size are floats of its own: +0x3C x, +0x40 y, +0x44 / +0x48 the
// scale (100 = as made). Written after each call while the door's mash is up. The numbers: door_symbol.txt in the
// play folder if there ("x y scale", read again each second - to set them in a session), else the defaults.
std::atomic<u32> g_door_plain{0};       // the plain Circle's handle while the door's mash shows it, else 0
void DoorPlace(float& x, float& y, float& scale) {
    static float px = -112.0f, py = 305.0f, ps = 60.0f;     // py 305: his "etwas tiefer" (12-08 22:33)
    static std::chrono::steady_clock::time_point read_at{};
    const auto now_t = std::chrono::steady_clock::now();
    if (now_t - read_at > std::chrono::seconds(1)) {
        read_at = now_t;
        if (FILE* f = std::fopen("door_symbol.txt", "r")) {
            float a = 0, b = 0, s = 0;
            if (std::fscanf(f, "%f %f %f", &a, &b, &s) == 3 && (a != px || b != py || s != ps)) {
                px = a, py = b, ps = s;
                std::fprintf(stderr, "[mash] door Circle place from door_symbol.txt: %.1f %.1f scale %.1f\n", px, py, ps);
            }
            std::fclose(f);
        }
    }
    x = px, y = py, scale = ps;
}
void HudPromptMade(u32 hud);
void HudSymbolPlace(lifted::Context& c) {
    const u32 hud = u32(c.r[4]);
    F_001E75B8(c);
    HudPromptMade(hud);
    const u32 plain = g_door_plain.load(std::memory_order_relaxed);
    if (plain == 0 || hud == 0 || u32(generated::ReadU32(hud + 0x1FE0)) != plain) return;
    const u32 inst = u32(generated::ReadU32(hud + 0x1FDC));
    if (inst == 0) return;
    static u32 inst_was = 0;
    if (inst != inst_was) {
        inst_was = inst;
        auto f = [&](u32 off) { const u32 v = u32(generated::ReadU32(inst + off)); float r; std::memcpy(&r, &v, 4); return r; };
        std::fprintf(stderr, "[mash] door Circle instance %08X as made: x %.2f y %.2f scale %.2f %.2f, %.2f %.2f %.2f\n",
                     unsigned(inst), f(0x3C), f(0x40), f(0x44), f(0x48), f(0x4C), f(0x50), f(0x54));
    }
    float x = 0, y = 0, scale = 100;
    DoorPlace(x, y, scale);
    auto put = [&](u32 off, float v) { u32 w; std::memcpy(&w, &v, 4); generated::Write32(inst + off, w); };
    put(0x3C, x);
    put(0x40, y);
    put(0x44, scale);
    put(0x48, scale);
}

// ONE-PRESS HOLD (GAME ENHANCEMENTS, the maintainer 2026-12-08: "bei truhen muss man r1 gedrückt halten ... ein
// einfacher druck"; OFF = the original): while the HUD shows "R1 hold" (PB_R1BtnHold 0x2EE0E8, put into slot 0 by
// 0x214C00 each frame - chests, ...), one real R1 press holds R1 for the game (SetPadHook, libpad bit 11) until
// slot 0 has been empty a second (the prompt itself goes as the lid starts - his session 22:07 let go there after
// ~2 s, the chest shut), at most 10 s, or the line goes OFF. Slot 0's changes while held are logged.
// The prompt log (his session 22:40, a chest opened by holding R1): this chest's "R1 hold" is in slot 4 (asked by
// 0x1B6954, the scene meter's), slot 0 showing "R1" (PB_R1BtnStatic) between - both slots count, for the prompt and
// for "busy".
std::atomic<bool> g_hold_prompt{false};
std::atomic<u32> g_slot0{0};            // slot 0 or 4's symbol, whichever shows one (0: neither)
std::atomic<u32> g_slot_r1[2] = {};      // slot 0's, slot 4's symbol
std::atomic<bool> g_slot_hold[2] = {};   // slot 0's, slot 4's is "R1 hold"
int HoldMode() { return ps2host::SettingOn("one_press_hold", false) ? 1 : 0; }
// The prompt log (P / the maintainer 2026-12-08: "stop guessing per scene, log first"): every button symbol the HUD
// is given (0x25A9A0, the call all prompts go through: slot, symbol) -> a "[prompt]" line on each slot's change with
// the symbol's name, its kind (tap / hold / mash, from the name), who asked (ra) and what our hooks did; while any
// slot shows a symbol, a line a second with the slots, the pad, the scene meter and our latches; F11 (the window's,
// free in the toolkit) writes MARK with the same. The lines go to a queue a thread of their own writes (no I/O on
// the EE thread).
std::mutex g_plog_mu;
std::condition_variable g_plog_cv;
std::vector<std::string> g_plog_q;
void PLog(const char* fmt, ...) {
    static const auto start = std::chrono::steady_clock::now();
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {
            for (;;) {
                std::vector<std::string> lines;
                {
                    std::unique_lock<std::mutex> lock(g_plog_mu);
                    g_plog_cv.wait(lock, [] { return !g_plog_q.empty(); });
                    lines.swap(g_plog_q);
                }
                for (const std::string& l : lines) std::fputs(l.c_str(), stderr);
                std::fflush(stderr);
            }
        }).detach();
    });
    char text[512];
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    int n = std::snprintf(text, sizeof text, "[prompt] t %.2f f %llu ", t, (unsigned long long)ps2host::GuestFrame());
    va_list ap;
    va_start(ap, fmt);
    if (n > 0 && n < int(sizeof text)) std::vsnprintf(text + n, sizeof text - std::size_t(n), fmt, ap);
    va_end(ap);
    {
        std::lock_guard<std::mutex> lock(g_plog_mu);
        g_plog_q.push_back(std::string(text) + "\n");
    }
    g_plog_cv.notify_one();
}
// Symbol handles (0x181220's, hashes of the name) -> names: every "PB_..." string of the game's data, resolved once.
std::vector<std::pair<u32, std::string>> g_symbol_names;
void LearnSymbolNames(lifted::Context& c) {
    static bool done = false;
    if (done) return;
    done = true;
    constexpr u32 kFrom = 0x00200000u, kSize = 0x00200000u;      // (0x280000.. found 14, not the sticks')
    const u8* p = generated::RamPointer(kFrom, kSize);
    if (!p) return;
    for (u32 i = 1; i + 4 < kSize; ++i) {
        if (p[i - 1] != 0 || p[i] != 'P' || p[i + 1] != 'B' || p[i + 2] != '_') continue;
        std::string name;
        for (u32 k = i; k < kSize && p[k] >= 0x20 && p[k] < 0x7F && name.size() < 40; ++k) name += char(p[k]);
        if (name.size() < 4) continue;
        const u32 handle = SymbolNamed(c, kFrom + i);
        if (handle) g_symbol_names.push_back({handle, name});
    }
    PLog("%zu symbol names learnt", g_symbol_names.size());
}
std::string SymbolName(u32 handle) {
    if (handle == 0) return "-";
    for (const auto& [h, n] : g_symbol_names)
        if (h == handle) return n;
    char hex[16];
    std::snprintf(hex, sizeof hex, "%08X", handle);
    return hex;
}
const char* SymbolKind(const std::string& name) {
    if (name.find("Hold") != std::string::npos) return "hold";
    if (name.find("Smash") != std::string::npos || name.find("Mash") != std::string::npos ||
        name.find("Rapid") != std::string::npos || name.find("Repeat") != std::string::npos)
        return "mash";
    return name.compare(0, 3, "PB_") == 0 ? "tap" : "?";
}
std::atomic<bool> g_hold_latched_view{false};    // HoldPad's latch, for the log
// The slots' symbols as the HUD holds them (0x335A50 + slot * 4), the pad, the scene meter, our latches: one line.
void PromptState(const char* what) {
    std::string slots;
    bool any = false;
    for (u32 s = 0; s < 8; ++s) {
        const u32 h = g_given[s].load(std::memory_order_relaxed);    // as the game gave them (ours may hide them)
        if (h == 0) continue;
        any = true;
        slots += " " + std::to_string(s) + ":" + SymbolName(h);
    }
    if (!any && std::strcmp(what, "second") == 0) { g_asks.clear(); return; }
    std::string asks;
    for (const auto& [k, n] : g_asks) {
        char one[40];
        std::snprintf(one, sizeof one, " %06X@%06X:%u", unsigned(k >> 32), unsigned(k & 0xFFFFFFFFu), n);
        asks += one;
    }
    g_asks.clear();
    const u32 cfg = u32(generated::ReadU32(0x0032FDB8u));
    auto fl = [](u32 at) { const u32 v = u32(generated::ReadU32(at)); float r; std::memcpy(&r, &v, 4); return r; };
    char stick[48] = "";
    if (const u32 player = u32(generated::ReadU32(kQtePlayer)))
        if (const u32 padp = u32(generated::ReadU32(u32(generated::ReadU32(player + 4)))))
            std::snprintf(stick, sizeof stick, ", stick %.2f %.2f", fl(padp + 0x38), fl(padp + 0x3C));
    char meter[96] = "";
    if (cfg != 0)
        std::snprintf(meter, sizeof meter, " scene meter %.3f (since press %.3f, pace %.3f)", fl(0x0032FDC4u),
                      fl(0x0032FDBCu), fl(cfg + 0x8));
    PLog("%s: slots%s, pad %04X%s%s, asks%s, ours: hold %s, mash %s (one_press_hold %s, one_press_mash %d)", what,
         any ? slots.c_str() : " none", unsigned(ps2host::PadButtonsHeld()), stick, meter, asks.empty() ? " none" : asks.c_str(),
         g_hold_latched_view.load() ? "HOLDING R1" : "-", g_mash_latched ? "latched" : "-",
         HoldMode() ? "on" : "off", MashMode());
}

// AUTO QTE (was ONE-PRESS MASH until 12-09) on a "stick left and right" stage (the statue's second stage, his session 12-08 23:35: HUD symbol
// handle 7D1FF263 in slot 4 - its name not among the PB_ strings; the game reads the stick itself, none of the stick
// questions we hook). A full +-1 waggle failed (a side every 15 or 30 frames, his sessions 23:41 / 23:49); his own
// input passed. So (his wish 23:55, "übernimm meine aufnahme 1:1"): with auto_qte off his input is recorded -
// the game's own stick reading (pad +0x38 x, +0x3C y) each frame from the symbol's first frame - and kept in
// stick_record.txt (the play folder) when the stage ends; with any / auto that recording is given back, frame for
// frame, through SetStickHook (toolkit 832e227), the stick centred after its end.
constexpr u32 kSymbolStickLeftRight = 0x7D1FF263u;
constexpr bool kStickReplay = false;
constexpr u32 kSymbolStickTurn = 0xD1F8CAE8u;            // the stick-turning meter's (the statue's first stage)
constexpr u32 kSymbolL1R1 = 0xFE9F6CBAu;                 // the Colossus grab's "L1 + R1" (slot 4, button 5 meter)
std::vector<std::pair<float, float>> g_stick_record;      // the recording given back (read from the file)
bool g_stick_record_read = false;
bool GameStick(float* x, float* y) {
    const u32 player = u32(generated::ReadU32(kQtePlayer));
    const u32 padp = player ? u32(generated::ReadU32(u32(generated::ReadU32(player + 4)))) : 0;
    if (padp == 0) return false;
    const u32 vx = u32(generated::ReadU32(padp + 0x38)), vy = u32(generated::ReadU32(padp + 0x3C));
    std::memcpy(x, &vx, 4);
    std::memcpy(y, &vy, 4);
    return true;
}
u8 StickByte(float v) {
    const float b = 128.0f + v * 127.5f;
    return u8(b < 0.0f ? 0.0f : b > 255.0f ? 255.0f : b);
}
bool WaggleStick(u8* lx, u8* ly) {
    static u64 frames = 0;
    static bool on_was = false;
    static std::vector<std::pair<float, float>> taking;      // the recording being made (auto_qte off)
    // (AUTO QTE's, his decision 12-09 00:10: "das gehört nicht zu one-press mash, sondern zu auto qte" - ANY INPUT
    // gives it back once he moves the stick, AUTO from the start, its symbol hidden.)
    const int mode = QteMode();
    const bool on = g_given[4].load(std::memory_order_relaxed) == kSymbolStickLeftRight;
    if (on != on_was) {
        on_was = on;
        const u64 ran = frames;
        frames = 0;
        if (on) {
            taking.clear();
            if (mode != 0 && !g_stick_record_read) {
                g_stick_record_read = true;
                if (FILE* f = std::fopen("stick_record.txt", "r")) {
                    float a = 0, b = 0;
                    while (std::fscanf(f, "%f %f", &a, &b) == 2) g_stick_record.push_back({a, b});
                    std::fclose(f);
                }
            }
            PLog("stick left / right starts: %s (auto_qte %d, %zu frames recorded)",
                 mode == 0 ? "his input recorded" : g_stick_record.empty() ? "no recording - nothing given" : "the recording given back",
                 mode, g_stick_record.size());
        } else {
            PLog("stick left / right ends after %llu frames", (unsigned long long)ran);
            if (mode == 0 && taking.size() >= 30) {
                auto copy = taking;
                std::thread([copy] {
                    if (FILE* f = std::fopen("stick_record.txt", "w")) {
                        for (const auto& [a, b] : copy) std::fprintf(f, "%.4f %.4f\n", a, b);
                        std::fclose(f);
                    }
                }).detach();
                g_stick_record = taking;
                g_stick_record_read = true;
                PLog("stick left / right: %zu frames of his input kept (stick_record.txt)", taking.size());
            }
        }
    }
    if (!on) return false;
    float x = 0, y = 0;
    const bool read = GameStick(&x, &y);
    if (frames % 5 == 0 && read)
        PLog("stick left / right: frame %llu, the game reads %.2f %.2f%s", (unsigned long long)frames, x, y,
             mode == 0 ? " (his)" : "");
    const u64 i = frames++;
    if (mode == 0) {
        if (read) taking.push_back({x, y});
        return false;
    }
    // (Not given back: the replay failed too, his decision 12-09 00:35 - a known issue, the symbol shown and the
    // stage his; the recording stays for finding the stage's own check.)
    if (kStickReplay == false || g_stick_record.empty()) return false;
    static u64 moved_at = ~0ull;            // ANY INPUT: the frame he first moved the stick (the replay from there)
    if (i == 0) moved_at = ~0ull;
    if (mode == 1 && moved_at == ~0ull) {
        if (!read || (x * x + y * y) < 0.25f) return false;
        moved_at = i;
    }
    const u64 at = mode == 1 ? i - moved_at : i;
    const auto [rx, ry] = at < g_stick_record.size() ? g_stick_record[at] : std::pair<float, float>{0.0f, 0.0f};
    *lx = StickByte(rx);
    *ly = StickByte(ry);
    return true;
}

u16 HoldPad() {
    constexpr u16 kR1 = 0x0800;
    static bool latched = false;
    static std::chrono::steady_clock::time_point busy_seen{}, since{};
    static u32 slot0_was = 0;
    const auto now_t = std::chrono::steady_clock::now();
    const bool prompt = g_hold_prompt.load(std::memory_order_relaxed);
    const u32 slot0 = g_slot0.load(std::memory_order_relaxed);
    if (slot0 != 0) busy_seen = now_t;
    const u16 held = ps2host::PadButtonsHeld();     // the last read's, ours included while latched
    {   // the prompt log: F11 MARK, a state line a second
        static bool f11_was = false;
        const bool f11 = ps2host::WindowFocused() && ps2host::HostKeyDown(0x7A);
        if (f11 && !f11_was) PromptState("MARK (F11)");
        f11_was = f11;
        static std::chrono::steady_clock::time_point state_at{};
        if (now_t - state_at >= std::chrono::seconds(1)) {
            state_at = now_t;
            PromptState("second");
        }
        g_hold_latched_view.store(latched, std::memory_order_relaxed);
    }
    // A tap: the "R1 hold" symbol comes as R1 goes down (slot 0's "R1" before) and may come a moment after a short
    // tap's R1 is up again - an R1 press of the last half second counts.
    static std::chrono::steady_clock::time_point r1_at{};
    if (held & kR1) r1_at = now_t;
    if (!latched) {
        if (HoldMode() == 1 && prompt && now_t - r1_at < std::chrono::milliseconds(500)) {
            latched = true;
            since = now_t;
            busy_seen = now_t;
            slot0_was = slot0;
            std::fprintf(stderr, "[hold] R1 held for the game (one_press_hold)\n");
        }
        return 0;
    }
    if (slot0 != slot0_was) {
        std::fprintf(stderr, "[hold] slot 0 symbol %08X -> %08X after %d ms\n", unsigned(slot0_was), unsigned(slot0),
                     int(std::chrono::duration_cast<std::chrono::milliseconds>(now_t - since).count()));
        slot0_was = slot0;
    }
    // (Other buttons do not let go: his session 21:58 let go on a Cross press while the chest opened.)
    const bool idle = now_t - busy_seen > std::chrono::seconds(1);
    const bool too_long = now_t - since > std::chrono::seconds(10);
    if (HoldMode() == 0 || idle || too_long) {
        latched = false;
        std::fprintf(stderr, "[hold] R1 let go (%s after %d ms, buttons %04X)\n",
                     HoldMode() == 0 ? "off" : idle ? "slot 0 empty" : "10 s",
                     int(std::chrono::duration_cast<std::chrono::milliseconds>(now_t - since).count()), unsigned(held));
        return 0;
    }
    return kR1;
}
void ShowSymbol(lifted::Context& c) {
    const u32 slot = u32(c.r[4]), symbol = u32(c.r[5]);
    const u32 asker = u32(c.r[31]);
    LearnSymbolNames(c);
    // PS2HOST_SYMBOL_LOG=1 (diagnosis, 12-10: where does the game ask for the circle in the first fight?): every
    // slot's symbol changes, with the asker - only on a change, so a few lines a scene.
    static const bool symbol_log = std::getenv("PS2HOST_SYMBOL_LOG") != nullptr;
    if (symbol_log && slot < 8) {
        static u32 was[8] = {};
        if (symbol != was[slot])
            std::fprintf(stderr, "[symbol] slot %u: %08X -> %08X (asker %08X)\n", unsigned(slot), unsigned(was[slot]),
                         unsigned(symbol), unsigned(asker));
        was[slot] = symbol;
    }
    if (slot == 2) g_door_plain.store(0, std::memory_order_relaxed);     // set again below if it is the door's mash
    if (slot == 4) {    // the Colossus' Circle looked two ways (his captures 22:09): the symbol's changes logged
        static u32 slot4_was = 0;
        if (symbol != slot4_was) std::fprintf(stderr, "[mash] slot 4 symbol %08X -> %08X\n",unsigned(slot4_was), unsigned(symbol));
        slot4_was = symbol;
    }
    if (slot == 0 || slot == 4) {
        const int i = slot == 0 ? 0 : 1;
        g_slot_r1[i].store(symbol, std::memory_order_relaxed);
        g_slot_hold[i].store(symbol != 0 && symbol == SymbolNamed(c, 0x002EE0E8u), std::memory_order_relaxed);
        const u32 a0 = g_slot_r1[0].load(std::memory_order_relaxed), a4 = g_slot_r1[1].load(std::memory_order_relaxed);
        g_slot0.store(a0 ? a0 : a4, std::memory_order_relaxed);
        g_hold_prompt.store(HoldMode() == 1 && (g_slot_hold[0].load(std::memory_order_relaxed) ||
                                                g_slot_hold[1].load(std::memory_order_relaxed)),
                            std::memory_order_relaxed);
    }
    if (symbol != 0) {
        bool hide = false, mash_slot = false;
        // PS2HOST_MASH_SHOW=1, measurements only (his wish 12-10: "für unsere testläufe bleibt es auf auto, aber kreis
        // soll für tests wieder eingeblendet werden", for the fight too) - more symbols drawn, more load: AUTO keeps
        // the QTE / grab symbols and the mash symbol on screen; the game still passes them by itself.
        static const bool mash_show = [] { const char* e = std::getenv("PS2HOST_MASH_SHOW"); return e && *e == '1'; }();
        if (slot == 3) hide = QteMode() == 2 && !mash_show;
        else if (slot == 4 && symbol == kSymbolStickTurn)
            hide = QteMode() == 2 && !mash_show;        // the stick turning: AUTO QTE's (his decision 12-09)
        else if (slot == 4 && symbol == kSymbolStickLeftRight) {}   // a known issue: shown, his to do (12-09)
        // (Not the chests' "R1 hold" / "R1" in slot 4 (asked by 0x1B6954): no mash - one_press_mash=auto hid them
        // with one_press_hold off, his session 12-10 21:45: "r ja aber nicht hold r".)
        else if (slot == 4 && symbol != SymbolNamed(c, 0x002EE0E8u) && symbol != SymbolNamed(c, 0x002EB888u))
            mash_slot = true;
        else if (slot == 2 && u32(c.r[31]) == 0x0021C1D0u) {
            // Only the grab kind whose case (0x21C160) reads the object's data: the game's own switch on the byte
            // grabber+0x198 (case kind-1 < 0x40, table 0x2EE170). Other grabs hold other things at +0x1F0 - the
            // Temple of Lachesis gate lever a float (1.0 = 0x3F800000), the read at +0x71 crashed (0.5.1 report
            // 12-13 13:32: "a read at 0x3F800071" in here).
            const u32 grabber = u32(c.r[17]);
            const u32 kind = grabber ? u32(generated::ReadU8(grabber + 0x198)) - 1u : ~0u;
            const bool reads_data = kind < 0x40u && u32(generated::ReadU32(0x002EE170u + kind * 4)) == 0x0021C160u;
            const u32 object = reads_data ? u32(generated::ReadU32(grabber + 0x18C)) : 0;
            const u32 data = object ? u32(generated::ReadU32(object + 0x1F0)) : 0;
            mash_slot = data != 0 && data < 0x02000000u - 0x100u && (generated::ReadU8(data + 0x71) & 2) != 0 &&
                        generated::ReadU8(data + 0x70) == 1;
        }
        // ON (his wishes 12-08 22:00): the mash symbol (PB_CircleBtnSmash, many presses) gives way to the game's
        // plain Circle (PB_CircleBtn) - on the scene meters (slot 4, the Colossus' foot) as the game places it,
        // large in the middle; at the door (slot 2) smaller, in the old symbol's place (HudSymbolPlace).
        const int mash_mode = mash_slot ? MashMode() : 0;
        if (mash_mode == 2 && !mash_show) hide = true;
        else if (mash_mode == 1 && symbol == SymbolNamed(c, 0x002EA538u)) {
            if (const u32 plain = SymbolNamed(c, 0x002EAC20u)) {
                c.r[5] = plain;
                if (slot == 2) g_door_plain.store(plain, std::memory_order_relaxed);
            }
        }
        // ONE-PRESS HOLD (his wish 12-08 22:50): while we hold R1 (the chest opening) its R1 symbols go - shown only
        // until the opening starts.
        if ((slot == 0 || slot == 4) && HoldMode() == 1 && g_hold_latched_view.load(std::memory_order_relaxed) &&
            (symbol == SymbolNamed(c, 0x002EE0E8u) || symbol == SymbolNamed(c, 0x002EB888u)))
            hide = true;
        if (hide) c.r[5] = 0;
    }
    {   // the prompt log: a slot's symbol changed (as the game gave it), and what we made of it
        static u32 given[8] = {}, shown[8] = {};
        const u32 out = u32(c.r[5]);
        if (slot < 8) g_given[slot].store(symbol, std::memory_order_relaxed);
        if (slot < 8 && (given[slot] != symbol || shown[slot] != out)) {
            given[slot] = symbol;
            shown[slot] = out;
            const std::string name = SymbolName(symbol);
            const char* ours = out == symbol ? "as is" : out == 0 ? "HIDDEN" : "SWAPPED";
            PLog("slot %u: %s (%s) asked by %08X; ours: %s%s%s", slot, name.c_str(), symbol ? SymbolKind(name) : "gone",
                 unsigned(asker), ours, out != symbol && out ? " to " : "", out != symbol && out ? SymbolName(out).c_str() : "");
        }
    }
    F_0025A9A0(c);
}
void MashAsk(lifted::Context& c) {
    CountAsk(0x002165B8u, u32(c.r[31]));
    const int mode = g_mash_scene;
    const u32 button = u32(c.r[5]);
    if (u32(c.r[31]) == 0x001F1B3Cu) { MashGrab(c, button); return; }
    F_002165B8(c);
    // (Kinds 4 the stick's turns and 5 L1 / R1 in turn count too since his session 12-08 22:55: a stick-turning
    // meter (button 4, its symbol D1F8CAE8) went by untouched.)
    if (mode == 0 || button > 5) return;               // not in the scene meter
    if (u32(c.r[2]) != 0 && !g_mash_latched) {
        g_mash_latched = true;
        std::fprintf(stderr, "[mash] first press seen (button %u)\n", button);
    }
    if (mode == 2 || g_mash_latched) c.r[2] = 1;
}

// BLOOD STAYS (GAME ENHANCEMENTS, the maintainer 2026-11-26 / 12-01; off = the original; FINDINGS "Blood marks on
// floors"): the floor's blood marks are drawn by VU1 from blocks of drops, 3 qwords a drop {x, y, z, birth} {axis}
// {axis, end}, referred to (DMA REF tags) by the group after the TEX0 of their texture (TBP 0x730, PSMT8H, 64x64);
// each batch gets {.., .., 1/60, now} and the drop's alpha falls with now - birth. On, each drop's birth is kept at
// most kBloodAge behind "now" - the fade never starts; a mark goes only when the game reuses its slot for new blood.
// Only the packet 0x16C498 has just written is looked at (the DMA cursor *0x3630E8 before and after it), and a block
// only when it looks like the marks' (a multiple of 3 qwords, one floor height, times near "now").
constexpr float kBloodAge = 0.5f;
// The marks' blocks hold up to 32 drops; the larger ones (up to 40 in the first fight) are spray in flight.
constexpr u32 kBloodMaxQwords = 0x60;
constexpr u64 kBloodTex0 = 0x730ull | (1ull << 14) | (0x1Bull << 20) | (6ull << 26) | (6ull << 30);   // its low bits

float AsFloat(u32 bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}
u32 AsBits(float f) {
    u32 bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}

// Diagnosis (log_blood=1): which REF blocks after the marks' TEX0 are kept, and why the others are not - the
// question whether the game also draws marks on walls (drops of one block at different heights, upright axes).
struct BloodCount { u32 kept = 0, size = 0, height = 0, time = 0, shown = 0, big = 0, big_max = 0, odd = 0; };
BloodCount g_blood;

void ShowBloodBlock(u32 at, u32 qwords, float now) {
    if (g_blood.shown >= 4) return;
    ++g_blood.shown;
    float lo = 1e30f, hi = -1e30f;
    for (u32 d = 0; d + 3 <= qwords; d += 3) {
        const float y = AsFloat(generated::ReadU32(at + d * 16 + 4));
        lo = std::min(lo, y);
        hi = std::max(hi, y);
    }
    auto f = [&](u32 q, u32 w) { return double(AsFloat(generated::ReadU32(at + q * 16 + w * 4))); };
    std::fprintf(stderr, "[blood] block 0x%08X %u qwords: y %.2f..%.2f, drop 0 {%.2f %.2f %.2f birth %.2f} "
                 "{%.3f %.3f %.3f %.3f} {%.3f %.3f %.3f end %.2f}, now %.2f\n", at, qwords, double(lo), double(hi),
                 f(0, 0), f(0, 1), f(0, 2), f(0, 3), f(1, 0), f(1, 1), f(1, 2), f(1, 3), f(2, 0), f(2, 1), f(2, 2),
                 f(2, 3), double(now));
}

void KeepBloodBlock(u32 at, u32 qwords, float now) {
    static const bool log = ps2host::SettingOn("log_blood");
    if (qwords == 0 || qwords % 3 != 0 || qwords > kBloodMaxQwords || at < 0x00100000u ||
        at + qwords * 16 > 0x02000000u) {
        if (log) {
            ++g_blood.size;
            if (qwords % 3 != 0) ++g_blood.odd;
            else if (qwords > kBloodMaxQwords) { ++g_blood.big; g_blood.big_max = std::max(g_blood.big_max, qwords); }
        }
        return;
    }
    const float floor_y = AsFloat(generated::ReadU32(at + 4));
    for (u32 d = 0; d < qwords; d += 3) {                       // all of the block first: is it the marks'?
        const float y = AsFloat(generated::ReadU32(at + d * 16 + 4));
        const float birth = AsFloat(generated::ReadU32(at + d * 16 + 12));
        if (y != floor_y || !(birth > now - 3600.0f && birth <= now + 1.0f)) {
            if (log) {
                ++(y != floor_y ? g_blood.height : g_blood.time);
                ShowBloodBlock(at, qwords, now);
            }
            return;
        }
    }
    if (log) ++g_blood.kept;
    for (u32 d = 0; d < qwords; d += 3) {
        const u32 birth_at = at + d * 16 + 12, end_at = at + (d + 2) * 16 + 12;
        if (AsFloat(generated::ReadU32(birth_at)) < now - kBloodAge) generated::Write32(birth_at, AsBits(now - kBloodAge));
        // past its end a drop is drawn at alpha 0: its end kept a minute ahead
        if (AsFloat(generated::ReadU32(end_at)) < now + 60.0f) generated::Write32(end_at, AsBits(now + 60.0f));
    }
}

void BloodDraw(lifted::Context& c) {
    const u32 from = u32(generated::ReadU32(0x003630E8u));
    F_0016C498(c);
    if (!ps2host::SettingOn("blood_stays")) return;              // read each time: the menu line acts at once
    const u32 to = u32(generated::ReadU32(0x003630E8u));
    if (to <= from || to - from > 0x100000u || (from & 15u) != 0) return;
    for (u32 q = from; q + 16 <= to; q += 16) {
        const u64 lo = generated::ReadU64(q);
        if ((lo & ((1ull << 34) - 1)) != kBloodTex0 && (generated::ReadU64(q + 8) & ((1ull << 34) - 1)) != kBloodTex0)
            continue;
        float now = -1.0f;
        for (u32 k = q + 16, tags = 0; k + 16 <= to && tags < 64; k += 16) {
            const u32 w0 = u32(generated::ReadU32(k)), w1 = u32(generated::ReadU32(k + 4));
            if (w0 < 0x100u && w1 < 0x100u && generated::ReadU32(k + 8) == generated::ReadU32(0x002D7A68u))
                now = AsFloat(generated::ReadU32(k + 12));      // the batch's {.., .., step, now}
            if ((w0 & 0xFFFF0000u) != 0x30000000u) continue;    // a REF tag: qwords, then the address
            ++tags;
            if (now > 0.0f) KeepBloodBlock(w1, w0 & 0xFFFFu, now);
        }
    }
    static const bool log = ps2host::SettingOn("log_blood");
    static u32 calls = 0;
    if (log && ++calls % 60 == 0) {
        std::fprintf(stderr, "[blood] 60 draws: blocks kept %u, not kept: size %u, heights %u, times %u "
                     "(size: not 3n %u, over 0x60 %u up to %u)\n", g_blood.kept, g_blood.size, g_blood.height,
                     g_blood.time, g_blood.odd, g_blood.big, g_blood.big_max);
        g_blood = BloodCount{};
    }
}

// The 4:3 UI in a wide picture (his wish 2026-12-13: "die 4:3 uis auf das spiel gelegt ... ohne streckung"): the
// game draws its UI in the PS2's 4:3 frame, the wide picture stretched it. A VU1 program's PATH1 packets get their
// x squeezed by k about the frame's middle (GS 12.4 fixed point). Diagnosis switches for now: PS2HOST_UI_PROGS =
// the programs (hex, comma-separated), PS2HOST_UI_K = k (default (4/3) / the shape while the game's wide flag is on),
// PS2HOST_UI_CX = the middle (default 0x8000 = 2048.0).
u32 SqueezeX(u32 x, float k, u32 cx) {
    const float v = float(cx) + (float(x & 0xFFFF) - float(cx)) * k;
    return v <= 0.0f ? 0u : v >= 65535.0f ? 0xFFFFu : u32(v + 0.5f);
}
bool IsXyz(u32 reg) { return reg == 0x4 || reg == 0x5 || reg == 0xC || reg == 0xD; }
// The UI's depth: GoW II draws all of its 2D at Z 0x7FF98E (his menu and fight frames 2026-12-13; the 3D lies at
// 0x802000 and beyond) - only those vertices are moved. PS2HOST_UI_Z overrides it (diagnosis), 0 = every vertex.
// Which vertices are the UI's: GoW II draws its 2D with the depth test ALWAYS (TEST ZTST 1; his session 2026-12-13:
// HUD 0x3360B, the 3D 0x5360B / 0x50000 - GEQUAL). Its depth is no mark: 0x7FF98E in the first fight, 0x812735 later.
// The TEST_1/TEST_2 writes in the PATH1 stream are followed (PrimState); PS2HOST_UI_Z=hex: by that depth instead
// (diagnosis).
struct PrimState {
    u64 test[2] = {0, 0};
    u32 tbp[2] = {0, 0};    // TEX0_1 / TEX0_2: the texture's base (HUD EDGES: the combo counter's splat)
    u32 ctxt = 0;
    u32 fst = 0;            // PRIM's FST (UV, the 2D's way; the 3D draws STQ) - HUD EDGES: the helmet's glow
};
thread_local PrimState g_prim_state;
long long UiZ() {           // PS2HOST_UI_Z (diagnosis), -1 when not set
    static const long long ui = [] {
        const char* e = std::getenv("PS2HOST_UI_Z");
        return e ? (long long)std::strtoul(e, nullptr, 16) : -1LL;
    }();
    return ui;
}
bool UiVertex(u32 z) {
    const long long ui = UiZ();
    if (ui >= 0) return ui == 0 || z == u32(ui);
    // A Start screen (Power Up, Status): its whole composition is 4:3 - the power-up screen's red liquid, bubbles and
    // smoke behind the helmet are drawn depth-tested (Z ~0x9980xx, GEQUAL) and stayed wide (his F12 19381 vs 4:3
    // 22676, 2026-12-12). The paused picture under it comes by PATH2 (not filtered); full-frame layers stay (overlay
    // rule). (Gameplay draws Z 0x99xxxx too - the fight's: so the screen, not the depth.)
    if (gow2::StartScreenOpen()) return true;
    const u64 t = g_prim_state.test[g_prim_state.ctxt];
    return ((t >> 16) & 1) == 0 || ((t >> 17) & 3) == 1;     // no depth test, or ALWAYS
}
// PS2HOST_UI_TAGS (diagnosis): only packets whose GIF tag's register list (its low 16 bits, hex) is listed.
bool TagWanted(u64 regs) {
    static const std::vector<u32> tags = [] {
        std::vector<u32> t;
        if (const char* e = std::getenv("PS2HOST_UI_TAGS"))
            for (const char* s = e; *s;) {
                char* end = nullptr;
                t.push_back(u32(std::strtoul(s, &end, 16)));
                if (end == s) break;
                s = *end == ',' ? end + 1 : end;
            }
        return t;
    }();
    return tags.empty() || std::find(tags.begin(), tags.end(), u32(regs & 0xFFFF)) != tags.end();
}
// A primitive is moved whole or not at all (half moved it would tear). Its vertices may go on across GIF tags (one
// XGKICK holds them all - the engine hands the filter whole kicks): a new one starts at a tag that sets PRIM (PRE) or
// at an A+D write of PRIM. Moved only when every vertex of it lies at the UI's depth - and not a full-screen overlay:
// one that touches the frame's left or right edge and reaches past its top or bottom (the main menu's darkening
// quarters, the dimming over the whole frame); a big UI piece inside the frame (the tutorial plate) is moved.
// Mixed primitives (UI depth and other) are counted - expected none.
struct UiPrim {
    std::vector<u32*> xs;
    u32 ui = 0, other = 0, xmin = 0xFFFF, xmax = 0, ymin = 0xFFFF, ymax = 0;
    // The depth-tested UV vertices (HUD EDGES: the helmet's glow, drawn depth-tested at Z ~0x997xxx).
    std::vector<u32*> oxs;
    u32 uv = 0, oxmin = 0xFFFF, oxmax = 0, oymin = 0xFFFF, oymax = 0;
    void Clear() {
        xs.clear();
        oxs.clear();
        ui = other = uv = 0;
        xmin = ymin = oxmin = oymin = 0xFFFF;
        xmax = ymax = oxmax = oymax = 0;
    }
};
void UiPrimEnd(UiPrim& p, float k, u32 cx) {
    static std::atomic<u64> mixed{0};
    if (p.ui && p.other) {
        const u64 n = ++mixed;
        if ((n & (n - 1)) == 0)
            std::fprintf(stderr, "[ui] %llu primitives mixed UI depth and other (left as drawn)\n", (unsigned long long)n);
    } else if (p.ui) {
        const u32 left = cx - 0x1000, right = cx + 0x1000;                  // the 512-wide frame
        const u32 top = cx - 0x1000, bottom = top + 512 * 16;               // (its y offset as its x: 1792; PAL 512 lines)
        // Full width (the dimming) or one edge and REALLY past the frame (the main menu's quarters, 12 lines over).
        // The power-up screen's helmet (his F12 3900, 2026-12-12): one quad 0..261 x 0..512 - one edge, the frame's
        // own height: moved (with 448 as the bottom it counted as "past" and stayed stretched).
        const bool left_edge = p.xmin <= left + 16, right_edge = p.xmax >= right - 16;
        const bool past = p.ymin + 16 < top || p.ymax > bottom + 16;
        // ...one edge only if it covers at least half the frame (the quarters are 256 wide): the power-up screen's
        // black mask over the helmet (x -11..203, 123 lines above the frame) stayed wide and cut into the moved helmet.
        const bool half = p.xmax - p.xmin >= 240 * 16;
        const bool edge = (left_edge && right_edge) || ((left_edge || right_edge) && past && half);
        // ...and tall (the quarters ~272 lines, the dimming 512): the tutorial's papyrus roll touches the edges and
        // the frame's bottom too, but is flat - it stays in 4:3 (his wish 2026-12-13).
        const bool tall = p.ymax - p.ymin >= 240 * 16;
        // PS2HOST_UI_LOG=first-last (diagnosis): the big primitives (>= 150 px either way) of those frames.
        static const std::pair<u64, u64> log_frames = [] {
            unsigned long long a = 0, b = 0;
            if (const char* e = std::getenv("PS2HOST_UI_LOG")) std::sscanf(e, "%llu-%llu", &a, &b);
            return std::pair<u64, u64>(a, b ? b : a);
        }();
        if (log_frames.first && (p.xmax - p.xmin >= 150 * 16 || p.ymax - p.ymin >= 150 * 16)) {
            const u64 f = ps2host::GuestFrame();
            if (f >= log_frames.first && f <= log_frames.second)
                std::fprintf(stderr, "[ui] f %llu prim x %.1f..%.1f y %.1f..%.1f n %u: edge %d past %d tall %d -> %s\n",
                             (unsigned long long)f, (float(p.xmin) - float(left)) / 16, (float(p.xmax) - float(left)) / 16,
                             (float(p.ymin) - float(top)) / 16, (float(p.ymax) - float(top)) / 16, p.ui, int(edge),
                             int(past), int(tall), edge && tall ? "kept" : "moved");
        }
        // In a Start screen the points past the frame's sides first onto them (the frame's edge cut them at 4:3;
        // pressed into the middle they showed: the power-up screen's liquid as a strip left of the helmet - his OK
        // 2026-12-12 for this over an exact GS scissor).
        const bool clamp = gow2::StartScreenOpen();
        // HUD EDGES (his wish 2026-12-12, "die Kür": the blade top left and the combo counter at the picture's edges,
        // his F12 8966 / 9038): in play, a primitive wholly in the HUD's top-left corner (the blade, health, magic,
        // the orb count: x 14..218, y 18..128 of the 4:3 frame) is pressed toward the LEFT edge instead of the
        // middle, the combo counter (370..519) toward the RIGHT edge - the
        // same distance from the edge on screen as at 4:3, unstretched. The rest (papyrus, prompts) centred.
        // PS2HOST_HUD_EDGES=0: all centred.
        static const bool hud_edges = [] {
            const char* e = std::getenv("PS2HOST_HUD_EDGES");
            return !(e && e[0] == '0');
        }();
        // The combo counter: its blood splat (texture base 0xF32, 32x32 - only in his 4 combo captures of 193, drawn
        // before its numbers) gives the box; what lies wholly in that box (+64 px left, +48 right, +24 up, +64 down:
        // "Unbarmherzig!" is wider than the splat, the bonus line hangs below it), this picture's or the last one's,
        // goes right. The papyrus' letters right of the
        // middle stay (a plain "x >= 330" tore its lines apart - run 2026-12-12 hud20).
        struct Box {
            u64 frame = 0;
            u32 x0 = 0xFFFF, x1 = 0, y0 = 0xFFFF, y1 = 0;
            // (+64 left and down: a small splat - x 411..485, y 255..331 - has its bonus line "+ 20 (orb)" /
            // "Gnadenlos!" down to y ~385, 55 below it: 24 left it centred - gate run 2026-12-12 hudedges_gate329.)
            bool In(const UiPrim& q) const {
                return x1 >= x0 && q.xmin + 64 * 16 >= x0 && q.xmax <= x1 + 48 * 16 && q.ymin + 24 * 16 >= y0 &&
                       q.ymax <= y1 + 64 * 16;
            }
        };
        // Without its splat (it comes with the bonus words) the counter is its number and "Treffer" alone: the font
        // (0x3800) right of 330, y 274..330 (hud20 run, frames 5802 / 6402) - the band 250..345; the papyrus' text
        // begins at y 364. Whatever lies in the papyrus plate (a UI piece >= 200 x 50 below y 300, this picture's or
        // the last one's) stays centred all the same: its text never torn, a counter over it centred with it.
        static thread_local Box combo_now, combo_last, plate_now, plate_last;
        u32 anchor = cx;
        if (hud_edges && !clamp && gow2::GameplayHud()) {
            const u64 f = ps2host::GuestFrame();
            if (combo_now.frame != f) {
                combo_last = combo_now.frame + 1 == f ? combo_now : Box{};
                plate_last = plate_now.frame + 1 == f ? plate_now : Box{};
                combo_now = Box{};
                plate_now = Box{};
                combo_now.frame = plate_now.frame = f;
            }
            const u32 tbp = g_prim_state.tbp[g_prim_state.ctxt];
            auto inside = [&](const Box& b) {
                return b.x1 >= b.x0 && p.xmin >= b.x0 && p.xmax <= b.x1 && p.ymin >= b.y0 && p.ymax <= b.y1;
            };
            if (p.xmax - p.xmin >= 200 * 16 && p.ymax - p.ymin >= 50 * 16 && p.ymin >= top + 300 * 16) {
                plate_now.x0 = std::min(plate_now.x0, p.xmin);
                plate_now.x1 = std::max(plate_now.x1, p.xmax);
                plate_now.y0 = std::min(plate_now.y0, p.ymin);
                plate_now.y1 = std::max(plate_now.y1, p.ymax);
            } else if (inside(plate_now) || inside(plate_last)) {
                // the papyrus' own: centred
            } else if (tbp == 0x3800u && p.xmin >= left + 330 * 16 && p.ymin >= top + 250 * 16 &&
                       p.ymax <= top + 345 * 16) {
                anchor = right;
            } else if (tbp == 0xF32u) {
                combo_now.x0 = std::min(combo_now.x0, p.xmin);
                combo_now.x1 = std::max(combo_now.x1, p.xmax);
                combo_now.y0 = std::min(combo_now.y0, p.ymin);
                combo_now.y1 = std::max(combo_now.y1, p.ymax);
                anchor = right;
            // (ymax 146: the second weapon's ring reaches y 144 - with 140 it stayed centred while the hammer in it
            // went left, his F12 2026-12-13 frame 9125; 152 tore the area name "Auditorium of Lahkesis" - its letters
            // y 127..152, shadow ..156 - its first word went left, his F12 frame 9466.)
            } else if (p.xmax <= left + 232 * 16 && p.ymax <= top + 146 * 16) anchor = left;
            else if (p.xmin >= left + 300 * 16 && (combo_now.In(p) || combo_last.In(p))) anchor = right;
            // The bottom-right corner (the red helmet with its flame ring, x ~410..490, y ~385..475 of the 4:3 frame:
            // his F12 2026-12-13 frame 7942 / 9125 with the issue-5 card - it stayed at the 4:3 frame's edge, mid
            // screen at 32:9): wholly right of 380 and below 370 goes RIGHT too; the papyrus' own stay centred above.
            else if (p.xmin >= left + 380 * 16 && p.ymin >= top + 370 * 16) anchor = right;
        }
        if (!(edge && tall))
            for (u32* x : p.xs) {
                u32 v = *x;
                if (clamp) v = (v & 0xFFFF0000u) | std::clamp(v & 0xFFFFu, left, right);
                *x = (v & 0xFFFF0000u) | SqueezeX(v, k, anchor);
            }
    } else if (p.other && p.uv == p.other && gow2::GameplayHud() && !gow2::StartScreenOpen()) {
        // The helmet's glow (his F12 2026-12-13 frame 9125, the issue-5 card): UV sprites drawn depth-tested (Z
        // ~0x997xxx), so not the UI's - at 32:9 they stayed wide, far right of the helmet. In play a primitive of only
        // UV vertices at Z >= 0x990000 wholly in the bottom-right corner (the glow: x 410..484, y 352..459 - right of
        // 380, below 340) goes RIGHT with the helmet; the 3D draws STQ, the world's UV sprites (torches) lie at Z
        // 0x80xxxx..0x93xxxx - they stay. PS2HOST_HUD_EDGES=0: as drawn.
        static const bool hud_edges = [] {
            const char* e = std::getenv("PS2HOST_HUD_EDGES");
            return !(e && e[0] == '0');
        }();
        const u32 left = cx - 0x1000, right = cx + 0x1000, top = cx - 0x1000;
        if (hud_edges && p.oxmin >= left + 380 * 16 && p.oymin >= top + 340 * 16 && p.oxmax <= right + 16 * 16)
            for (u32* x : p.oxs) *x = (*x & 0xFFFF0000u) | SqueezeX(*x, k, right);
    }
    p.Clear();
}
void SqueezeGif(u32* w, u32 count, float k, u32 cx) {
    thread_local UiPrim p;
    p.Clear();
    auto vertex = [&](u32* x, u32 z, u32 y) {     // y: PACKED has it in its own word, A+D/REGLIST above x
        if (!UiVertex(z)) {
            ++p.other;
            if (g_prim_state.fst && z >= 0x990000u) {
                ++p.uv;
                p.oxs.push_back(x);
                p.oxmin = std::min(p.oxmin, *x & 0xFFFF);
                p.oxmax = std::max(p.oxmax, *x & 0xFFFF);
                p.oymin = std::min(p.oymin, y);
                p.oymax = std::max(p.oymax, y);
            }
            return;
        }
        ++p.ui;
        p.xs.push_back(x);
        p.xmin = std::min(p.xmin, *x & 0xFFFF);
        p.xmax = std::max(p.xmax, *x & 0xFFFF);
        p.ymin = std::min(p.ymin, y);
        p.ymax = std::max(p.ymax, y);
    };
    u32 i = 0;
    while (i + 4 <= count) {
        const u32 nloop = w[i] & 0x7FFF, pre = (w[i + 1] >> 14) & 1, flg = (w[i + 1] >> 26) & 3;
        const u32 nreg = (w[i + 1] >> 28) ? (w[i + 1] >> 28) : 16;
        const u64 regs = u64(w[i + 2]) | u64(w[i + 3]) << 32;
        i += 4;
        if (pre) {
            UiPrimEnd(p, k, cx);
            g_prim_state.ctxt = (w[i - 3] >> (47 - 32 + 9)) & 1;              // the tag's PRIM: CTXT
            g_prim_state.fst = (w[i - 3] >> (47 - 32 + 8)) & 1;               // ...and FST
        }
        if (flg >= 2 || !TagWanted(regs)) {
            i += flg == 0 ? nloop * nreg * 4 : flg == 1 ? ((nloop * nreg * 2 + 3) & ~3u) : nloop * 4;
            continue;
        }
        // The 3D at a glance (V6 profile 2026-12-13: this filter walking every vertex of every kick was ~15 % of the
        // VIF1 worker in a fight): whether a vertex is the UI's hangs on the state alone (UiVertex: TEST, the Start
        // screen), the glow's on FST. A tag whose registers change none of it (no PRIM, TEX0, A+D) drawn under a
        // depth-tested, non-FST state touches nothing here - its vertices skipped whole, as a picture the same.
        if (UiZ() < 0 && !g_prim_state.fst && !UiVertex(0)) {
            bool control = false;
            for (u32 r = 0; r < nreg && !control; ++r) {
                const u32 reg = u32(regs >> (4 * r)) & 0xF;
                control = reg == 0x0 || (flg == 0 && (reg == 0x6 || reg == 0x7 || reg == 0xE));
            }
            if (!control) {
                i += flg == 0 ? nloop * nreg * 4 : (nloop * nreg * 2 + 3) & ~3u;
                continue;
            }
        }
        const u32 step = flg == 0 ? 4 : 2;
        for (u32 l = 0; l < nloop; ++l)
            for (u32 r = 0; r < nreg; ++r, i += step) {
                if (i + step > count) {
                    UiPrimEnd(p, k, cx);
                    return;
                }
                const u32 reg = u32(regs >> (4 * r)) & 0xF;
                const u32 ad = flg == 0 && reg == 0xE ? w[i + 2] & 0xFF : 0xFFu;       // an A+D write's register
                if ((flg != 0 || reg != 0xE) && reg == 0x0) {                             // PRIM
                    UiPrimEnd(p, k, cx);
                    g_prim_state.ctxt = (w[i] >> 9) & 1;
                    g_prim_state.fst = (w[i] >> 8) & 1;
                } else if (ad == 0x00) {
                    UiPrimEnd(p, k, cx);
                    g_prim_state.ctxt = (w[i] >> 9) & 1;
                    g_prim_state.fst = (w[i] >> 8) & 1;
                } else if (ad == 0x06 || ad == 0x07) {                                    // TEX0_1 / TEX0_2
                    UiPrimEnd(p, k, cx);
                    g_prim_state.tbp[ad - 0x06] = w[i] & 0x3FFF;
                } else if (flg == 0 && (reg == 0x6 || reg == 0x7)) {                     // PACKED TEX0
                    UiPrimEnd(p, k, cx);
                    g_prim_state.tbp[reg - 0x6] = w[i] & 0x3FFF;
                } else if (ad == 0x47 || ad == 0x48) {                                    // TEST_1 / TEST_2
                    UiPrimEnd(p, k, cx);
                    g_prim_state.test[ad - 0x47] = u64(w[i]) | u64(w[i + 1]) << 32;
                } else if (flg == 0 && IsXyz(reg)) vertex(&w[i], reg & 1 ? w[i + 2] : (w[i + 2] >> 4) & 0xFFFFFF, w[i + 1] & 0xFFFF);
                else if (IsXyz(ad)) vertex(&w[i], ad & 1 ? w[i + 1] : w[i + 1] & 0xFFFFFF, w[i] >> 16);
                else if (flg == 1 && IsXyz(reg)) vertex(&w[i], reg & 1 ? w[i + 1] : w[i + 1] & 0xFFFFFF, w[i] >> 16);
            }
        if (flg == 1) i = (i + 3) & ~3u;
    }
    UiPrimEnd(p, k, cx);
}
void UiPath1Filter(u32 program, u32* words, u32 count) {
    static const std::vector<u32> progs = [] {
        std::vector<u32> p;
        if (const char* e = std::getenv("PS2HOST_UI_PROGS"))
            for (const char* s = e; *s;) {
                char* end = nullptr;
                p.push_back(u32(std::strtoul(s, &end, 16)));
                if (end == s) break;
                s = *end == ',' ? end + 1 : end;
            }
        return p;
    }();
    static const float fixed_k = [] {
        const char* e = std::getenv("PS2HOST_UI_K");
        return e ? float(std::atof(e)) : 0.0f;
    }();
    static const u32 cx = [] {
        const char* e = std::getenv("PS2HOST_UI_CX");
        return e ? u32(std::strtoul(e, nullptr, 16)) : 0x8000u;
    }();
    if (!progs.empty() && std::find(progs.begin(), progs.end(), program) == progs.end()) return;
    float k = fixed_k;
    if (k <= 0.0f) {
        const float aspect = ps2host::WideAspect();
        // ASPECT RATIO, not the game's wide flag 0x2D8068: the game clears that at times (his session 2026-12-13:
        // the UI stretched again after a load and the upgrade screen) while the port keeps the picture wide.
        if (aspect < 1.34f) return;
        k = (4.0f / 3.0f) / aspect;
    }
    SqueezeGif(words, count, k, cx);
}

// HOR+ (his 32:9 session 2026-12-12: the menu's Kratos and the New Game opening cut at top and bottom). 0x177008(cam)
// makes the camera's extents: +0x380 the horizontal one = the lens' (from +0xF8) x the camera's zoom +0x378, +0x384
// the vertical one = +0x380 x ... / the aspect (0x363210, or the camera's own +0x3B0 when > 0). The horizontal stays,
// the height shrinks with a wider aspect: Vert-. Here the zoom is widened by aspect / (4/3) for the call (and put
// back), so the vertical extent is 4:3's and the sides show more. The camera's own aspect (+0x3B0 > 0) is left as is.
// PS2HOST_HOR_PLUS=0: the game's Vert- (A/B).
void CameraProjection(lifted::Context& c) {
    static const bool on = [] {
        const char* e = std::getenv("PS2HOST_HOR_PLUS");
        return !(e && e[0] == '0');
    }();
    const u32 cam = u32(c.r[4]);
    const float aspect = ps2host::WideAspect();
    const bool widen = on && aspect > 1.34f && cam >= 0x100000u && cam < 0x2000000u && !(cam & 3u) &&
                       !(AsFloat(u32(generated::ReadU32(cam + 0x3B0u))) > 0.0f);
    if (!widen) {
        F_00177008(c);
        return;
    }
    // Only a camera the game leaves at zoom 1 (menu, cutscenes): its gameplay camera widens itself - 0x234468 hands
    // 0x1775B8 the zoom 1 + (aspect / (4/3) - 1) x its weight +0x44 (1 there: his look 12-12, "gameplay als ob man FOV
    // angewandt hätte" when widened twice). Other zooms (effects, partial weights) as the game set them.
    const u32 zoom = u32(generated::ReadU32(cam + 0x378u));
    if (std::fabs(AsFloat(zoom) - 1.0f) > 1e-4f) {
        F_00177008(c);
        return;
    }
    generated::Write32(cam + 0x378u, AsBits(aspect * 0.75f));
    F_00177008(c);
    generated::Write32(cam + 0x378u, zoom);
}

// The HUD at work (HUD EDGES' play test, gow2::HudRanRecently): the picture its update last ran in.
std::atomic<u64> g_hud_frame{0};
void HudUpdate(lifted::Context& c) {
    g_hud_frame.store(ps2host::GuestFrame(), std::memory_order_relaxed);
    F_0025CE20(c);
}

// INSTANT KICK (the maintainer 2026-12-13: a block held with R1 is kicked away with Cross held - "instant", no
// charging). Found from his live session (P1 12-13, RAM snapshots while R1 + Cross were held, then a write watch):
// 0x1F11E0 (a0 = the player's move object) adds the frame's step to obj+0x34C while Cross is held and sets
// obj+0x374 bit 0x400 (charging); the kick's strength is obj+0x34C / [obj+0x3C0]+0x158 (2.0 s), clamped to 0..1
// (0x1F1A04). With instant_kick on: once charging, the timer is set to that full time - full strength at once.
void KickCharge(lifted::Context& c) {
    const u32 obj = u32(c.r[4]);
    F_001F11E0(c);
    if (!ps2host::SettingOn("instant_kick")) return;            // read each time: the menu line acts at once
    if (obj < 0x100000u || obj >= 0x2000000u || (obj & 3u)) return;
    if (!(u32(generated::ReadU32(obj + 0x374u)) & 0x400u)) return;         // not charging
    const u32 move = u32(generated::ReadU32(obj + 0x3C0u));
    if (move < 0x100000u || move >= 0x2000000u || (move & 3u)) return;
    const float full = AsFloat(u32(generated::ReadU32(move + 0x158u)));
    if (!(full > 0.0f && full < 30.0f)) return;
    if (AsFloat(u32(generated::ReadU32(obj + 0x34Cu))) < full) generated::Write32(obj + 0x34Cu, AsBits(full));
}

// The frame's end (M5, 2026-11-26). 0x186C00 = 0x18AB28(); 0x14D800(); 0x25ED38(); the frame clock (Timer0
// against its last value 0x2FCCF8, overflows counted in the u64 at 0x336920, the time stamp into 0x2D7A74); then
//   while (*(u32*)0x2D7A94 == 1) for (n = 20000; n; --n);
// - the wait for the previous picture's end (the timing core 0x189ED8, in its interrupt, stores 2 at 0x18A094) -
// then 0x186B30(50 / fps) and 0x186A40() (the next picture: the flag 1 again). On the PS2 the EE idles in the wait;
// here it spun a whole core: 42 % of the EE thread in the first fight (build/m5_sample_ee.log, real time).
// As an engine idle loop it stalled (it slept after every 256 counts of the inner delay; the flag looked at once
// in 20000 counts: ~1.3 s), so here the function as it is, with the wait asleep until the next interrupt
// (ps2host::SleepUntilNextInterrupt) for as long as the flag is 1. The same words written in the same order.
// The HUD's one prompt instance (*0x2D7F74: hud+0x1FDC the instance, +0x1FE0 its symbol; 0x1E75B8 makes it), for the
// Option P prompt templates (his wish 12-09): GOW2_HUD_PROBE=1 logs its floats every 5 frames while it shows -
// where and how large it is, and whether a mash symbol pulses by the instance's scale or within its own movie.
void HudPromptProbe() {
    static const bool on = std::getenv("GOW2_HUD_PROBE") != nullptr;
    if (!on) return;
    static u32 frame = 0;
    ++frame;
    const u32 hud = u32(generated::ReadU32(0x002D7F74u));
    if (hud == 0) return;
    // GOW2_HUD_FORCE=<from frame>: from then each button symbol in turn into slot 7 (the highest - the HUD shows
    // it), 120 frames each; its last 40 frames the slot empty again. Frame dumps show
    // each symbol's place, size and animation.
    static const char* force = std::getenv("GOW2_HUD_FORCE");
    if (force) {
        static const u32 from = u32(std::strtoul(force, nullptr, 10));
        static const char* kButtons[] = {"PB_XBtn", "PB_CircleBtn", "PB_TriangleBtn", "PB_SquareBtn", "PB_R1BtnStatic",
                                         "PB_R1BtnHold", "PB_CircleBtnSmash", "PB_CSBtnFail"};
        if (frame >= from) {
            const u32 k = (frame - from) / 120, in = (frame - from) % 120;
            u32 handle = 0;
            if (k < std::size(kButtons))
                for (const auto& [h, n] : g_symbol_names)
                    if (n == kButtons[k]) handle = h;
            generated::Write32(0x00335A50u + 7 * 4, handle);
            if (in == 0) std::fprintf(stderr, "[hudprobe] force f %u: %s (%08X)\n", frame, k < std::size(kButtons) ? kButtons[k] : "-", unsigned(handle));
            // The last 40 frames: the slot empty (the prompt goes as in play; the scale is HudPromptIcons').
            if (in >= 80) generated::Write32(0x00335A50u + 7 * 4, 0);
        }
    }
    if (frame % 5) return;
    const u32 inst = u32(generated::ReadU32(hud + 0x1FDC)), sym = u32(generated::ReadU32(hud + 0x1FE0));
    if (inst == 0) return;
    auto f = [&](u32 off) { const u32 v = u32(generated::ReadU32(inst + off)); float r; std::memcpy(&r, &v, 4); return r; };
    std::fprintf(stderr, "[hudprobe] f %u sym %08X inst %08X x %.2f y %.2f s %.2f %.2f | %.2f %.2f %.2f %.2f | w %08X %08X %08X %08X\n",
                 frame, unsigned(sym), unsigned(inst), f(0x3C), f(0x40), f(0x44), f(0x48), f(0x4C), f(0x50), f(0x54),
                 f(0x58), unsigned(generated::ReadU32(inst + 0x10)), unsigned(generated::ReadU32(inst + 0x14)),
                 unsigned(generated::ReadU32(inst + 0x18)), unsigned(generated::ReadU32(inst + 0x1C)));
}
// The HUD prompt's button as the player's template draws it (Option P prompts, his wishes 2026-12-09: the bound key's
// or another pad family's icon, the mash symbols too; the stick turns stay the game's - his exception). The HUD shows
// one prompt (0x25BAD0: the highest slot of 0x335A50 -> 0x1E75B8: hud+0x1FDC the instance, +0x1FE0 its symbol); its
// place is the symbol's own (the instance stays at 0, 0), measured with the draw probe (engine 3406990, build/
// hudprobe_draw4/5, 512 x 512 picture): the face buttons a stone disc (1981) + highlight (19C1) + the button as
// untextured shapes at 218..294 x 119..222; R1 the font's letters at 43..84 x 408..447 (R1 HOLD the same + the
// game's word under it); the Circle mash a smaller disc at 26..101 x 406..450. The instance's scale 0 (+0x44,
// +0x48) hides it (the probe's frames: gone at once); R1 HOLD is only covered (its word in the player's language
// stays), the mash's icon pulses as the game's does.
struct PromptPlace {
    const char* symbol;
    int input;              // DS2 input (BoundButtonsNow's bit): 11 R1, 12 triangle, 13 circle, 14 cross, 15 square
    float x0, y0, x1, y1;   // the icon's box, 512 x 512 picture
    bool hide, pulse;
};
constexpr PromptPlace kPromptPlaces[] = {
    {"PB_XBtn", 14, 222, 126, 290, 214, true, false},
    {"PB_CircleBtn", 13, 222, 126, 290, 214, true, false},
    {"PB_TriangleBtn", 12, 222, 126, 290, 214, true, false},
    {"PB_SquareBtn", 15, 222, 126, 290, 214, true, false},
    {"PB_R1BtnStatic", 11, 40, 404, 88, 450, true, false},
    // (PB_R1BtnHold: the engine's lettered-plate rule swaps its "R1" plate; the word under it stays the game's)
    {"PB_CircleBtnSmash", 13, 34, 404, 92, 450, true, true},
};
// The place of a HUD symbol handle (null: not one of ours), and the scale write that hides / shows an instance.
const PromptPlace* PromptPlaceOf(u32 sym) {
    if (!sym) return nullptr;
    for (const auto& [handle, name] : g_symbol_names)
        if (handle == sym)
            for (const PromptPlace& p : kPromptPlaces)
                if (name == p.symbol) return &p;
    return nullptr;
}
bool IsFailSymbol(u32 sym) {
    for (const auto& [handle, name] : g_symbol_names)
        if (handle == sym) return name == "PB_CSBtnFail";
    return false;
}
void SetInstanceScale(u32 inst, float s) {
    u32 w;
    std::memcpy(&w, &s, 4);
    generated::Write32(inst + 0x44, w);
    generated::Write32(inst + 0x48, w);
}
std::atomic<u32> g_prompt_hidden{0};    // the instance whose scale we set to 0
// The hisfight crash (P1 2026-12-12, P's review of fix10): the HUD's symbol swap frees the old instance through
// F_001584B0 (a0 owner, a1 the instance -> the pool free at 0x158504). If that is the instance we hid, the handle goes
// right here, without a write: the address alone cannot tell (the pool's LIFO may hand the block straight back as
// the HUD's next instance), and the freed block may be anything one step later (a joint array: the crash).
void HudItemFree(lifted::Context& c) {
    const u32 item = u32(c.r[5]);
    u32 expected = item;
    if (item && g_prompt_hidden.compare_exchange_strong(expected, 0u)) {
        static int dropped = 0;
        if (++dropped <= 20)
            std::fprintf(stderr, "[prompt] the hidden instance %08X freed by the HUD's swap: handle dropped (%d so far)\n",
                         unsigned(item), dropped);
    }
    F_001584B0(c);
}
// Right as the HUD makes the instance (0x1E75B8, HudSymbolPlace): hidden before its first picture (his session
// 12-09 20:15: "es erscheinen im hintergrund noch kurz die alten icons" - hidden a frame later before).
void HudPromptMade(u32 hud) {
    if (!hud) return;
    const u32 inst = u32(generated::ReadU32(hud + 0x1FDC)), sym = u32(generated::ReadU32(hud + 0x1FE0));
    const PromptPlace* place = PromptPlaceOf(sym);
    if (inst && place && place->hide && ps2host::prompts::IconFor(place->input)) {
        SetInstanceScale(inst, 0.0f);
        g_prompt_hidden = inst;
    }
}
// The prompt rules (colours, bases, plates): set once, here or by the GS replay (engine prompts::RegisterRules).
void SetSpeechSectors();   // VOICE VOLUME's speech sectors (below, beside kPart2Lsn)

void InitPrompts() {
    // The game's button symbols are untextured shapes in fixed colours (title legend X 7A7ACC = 0.8 x the HUD's
    // 9999FF; HUD faces measured 12-09 by the draw probe): the engine's colour replacement swaps them for the bound
    // icon on every screen (his session 12-09: "direkt wenn man das spiel startet im main menue" still the PS X).
    {
        ps2host::prompts::SetSymbolColours({{0x9999FF, 14}, {0x5C7BF8, 14}, {0xCC4B00, 13}, {0xAE4200, 13},
                                            {0x009955, 12}, {0x008448, 12}, {0xFF6699, 15}, {0xD53980, 15},
                                            // the tutorial scrolls' inline symbols (his session 12-09 captures):
                                            {0xCC6400, 13}, {0xCC3C28, 15}},
                                           1.15f);   // (the dark disc under each: dropped, the icon on it)
        ps2host::prompts::SetSymbolBases({{0x141414, false}, {0x535353, true}, {0x424242, true}});   // (424242: the pause menus' disc)   // (the scrolls' stone disc too)
        // The title / difficulty / load screens' grey disc under each symbol: a TEXTURED disc (TBP 36A0, T8, 64x64;
        // vertex colour 666666 or 808080 - the letters' grey and every plain texture's, so not by colour). With
        // another template it showed behind the icon, 1 px right of the base - his session 12-10 21:42 (F12 7699,
        // 8174, 9438, 11833: "die alten icons ... ragen rechts etwas über die neuen icons heraus"). Engine 656b050.
        ps2host::prompts::SetSymbolBaseTextures({{0x36A0, 0x13, 64, 64}});
        // The rage helmet's fill (bottom right): untextured, its colour sweeping CC2500 -> CC8D00 as it fills and
        // drains - through every Circle colour above; once small (<= 40 px) it was taken as Circle and the chosen
        // icon drawn in the helmet (his session 2026-12-13, F12 0051..0053, "B" with the Xbox set; older than v0.5.0).
        // In play no prompt sits there: a colour match wholly in the helmet's place (the 4:3 frame's x >= 405,
        // y >= 385; HUD EDGES puts it at the right edge at wide aspects, else centred) is not a symbol.
        ps2host::prompts::SetSymbolVeto([](float lx, float ly, float, float) {
            if (!gow2::GameplayHud() || ly < 385.0f) return false;
            static const bool hud_edges = [] {
                const char* e = std::getenv("PS2HOST_HUD_EDGES");
                return !(e && e[0] == '0');
            }();
            const float aspect = ps2host::WideAspect();
            const float k = aspect < 1.34f ? 1.0f : (4.0f / 3.0f) / aspect;
            const float x0 = hud_edges ? 512.0f - (512.0f - 405.0f) * k : 256.0f + (405.0f - 256.0f) * k;
            return lx >= x0;
        });
        // VOICE VOLUME (his decision 12-10, the SOUND OPTIONS bar, ini voice_volume 0-10 = 0-400 %, default 10 since
        // 12-13): the speech
        // files - dialogue lines VAG / VA1-5 and the voice packs' VP1-5 variants (measured 12-08:
        // runs_2026-12-08_voice_cdlog.sh); music VPKs and PSS movies untouched. Engine 2dba0b2 reads the key live.
        // The floating 3D Circle sign over grab points (his TODO 12-10, "genau dieses meinte ich", F12 20690): a grey
        // metal disc (texture 64x64 T4 at TBP 3D0, mapped flat across its face - u, v 0..64 over the disc), the
        // orange Circle ring a model of its own on it (64x64 T8 at TBP 3A40, vertex colours 7D4000...), a star of
        // untextured rays behind (build/circle_sign_probe, runs_2026-12-11_circle_sign_probe.sh). Step 1: the disc's
        // texture as the template's Circle icon (it turns with the sign).
        // Pinned to its TBP (engine 8d8f43b): the override filter keys on TEX0's size and format bits, and 64x64 T4
        // is a common class - unpinned, every such world texture went the read-back way (fight route: 73 -> 11427
        // read-backs, 92 -> 66 pics/s, spell 110 -> 69; runs_2026-12-11_two_spots.ps1). If the sign ever shows
        // unswapped, it was uploaded at another TBP: add that one.
        // (His look 12-13: the icon IN PLACE of the disc made the sign thin, the Nintendo one almost see-through - the
        //  metal and its depth gone. Now the icon painted OVER the game's own metal disc, inset so its rim stays:
        //  only the symbol changes, engine texture_pack Cell::over.)
        ps2host::prompts::MapCell("50ca33f66296e5e4-15fd5cf098a9b596-0000199b", 8, 8, 48, 48, 13, true);
        ps2host::texture_pack::ReadBackOnlyAt("50ca33f66296e5e4-15fd5cf098a9b596-0000199b", {0x3D0});
        // Step 2 (his decision 12-11 ~07:20: "den orangenen rand in die selbe farbe des hintergrundes"): the orange
        // ring is 96 UNTEXTURED flat triangles of C9530B (alpha 80) - the probe's last writer at the ring's pixels;
        // texture 17988f26 (TBP 3A40) is only the sign's dark rim (tinting it changed nothing visible, b38dc67's
        // PS2HOST_TINT_LOG). Engine 2f3db94: such draws (exactly C9530B, at most 64 GS px) in the icon's background.
        ps2host::prompts::TintColour(0xC9530B, 13, ps2host::prompts::TintSource::kBackground);
        // They sit inside PART1/PART2 (GODOFWAR.TOC), no ISO entries: given as sectors (SetSpeechSectors below).
        SetSpeechSectors();
        // Lettered plates (his session 12-09: tutorial [L1]/[L2], the colossus' "L1 + R1", "R1 HALTEN"): a dark
        // untextured plate, a rim (tex 1502 64x8), white letters from the shell font atlas (57cc7d522625b4aa, met at
        // TBP 3700 and 3800). Cells from replays of his F12 captures (build/plateprobe*): L, R (small and the HUD's
        // large), 1, 2.
        std::vector<ps2host::prompts::PlateLetter> letters;
        {   // known by its texels' hash: the game uploads it wherever there is room (TBP 3580 "Festhaken", 3700, 3800)
            const ps2host::prompts::PlateTexture atlas{0, 0x14, 256, 256, 0x57CC7D522625B4AAull};
            letters.push_back({atlas, 1, 196, 19, 18, 'L'});
            letters.push_back({atlas, 100, 176, 21, 18, 'R'});
            letters.push_back({atlas, 60, 57, 26, 23, 'R'});
            letters.push_back({atlas, 192, 196, 11, 18, '1'});
            letters.push_back({atlas, 138, 196, 15, 18, '2'});
        }
        const std::vector<ps2host::prompts::PlateLabel> labels{{"L1", 10}, {"R1", 11}, {"L2", 8}, {"R2", 9}};
        const std::vector<ps2host::prompts::PlateTexture> rims{{0x1502, 0x1B, 64, 8}};
        std::vector<ps2host::prompts::PlateRule> rules;
        {
            ps2host::prompts::PlateRule r;
            r.plate_rgb = 0x161616;         // (+-6: the colossus' 191919 too)
            r.rims = rims;
            r.letter_rgb = 0x808080;
            r.shadow_rgb = 0x080808;        // (the letters' shadows: dropped with the plate)
            r.letters = letters;
            r.labels = labels;
            r.scale = 1.0f;
            rules.push_back(std::move(r));
        }
        ps2host::prompts::SetPlateRules(rules);
    }
}
static const bool g_prompt_rules_registered = (ps2host::prompts::RegisterRules(&InitPrompts), true);
void HudPromptIcons() {
    static const bool colours_set = (InitPrompts(), true);
    (void)colours_set;
    static bool shown = false;
    const auto now = std::chrono::steady_clock::now();
    // The last icon drawn and where: a wrong QTE press turns the prompt into PB_CSBtnFail (the stone disc bursts);
    // the game's own symbol burst with it - ours does (his wish 12-09: "bei falscher qte eingabe zerbrechen die
    // original psx symbole"): four pieces of the icon fly apart and fade with the game's burst, ~0.7 s.
    static const ps2host::prompts::Icon* last_icon = nullptr;
    static float last_cx = 0, last_cy = 0, last_w = 0, last_h = 0;
    static std::chrono::steady_clock::time_point burst_from{};
    static bool bursting = false;
    static std::chrono::steady_clock::time_point last_seen{};
    static bool l1r1_drawn = false;      // the L1 + R1 layer is up (below)
    const u32 hud = u32(generated::ReadU32(0x002D7F74u));
    const u32 inst = hud ? u32(generated::ReadU32(hud + 0x1FDC)) : 0u;
    // THE HISFIGHT CRASH (P1 2026-12-12, zz8: build\zz8_1_ts_hisfight_v1212zz8_tdkf_r1_030043): the hidden instance
    // is restored only while it is still the HUD's own. When the HUD replaces its symbol (0x1E75B8 > 0x1584B0 frees
    // the old instance) the remembered handle points into freed pool memory; writing 100.0f to its +0x44/+0x48 there
    // corrupted whatever the pool handed the block to next - a joint array one step later (an entry's index became
    // 0x42C8 = 17096 -> "a write at 0x02109860, outside guest memory" in the joint walk F_00155A28, ~1 in 5-8 hisfight
    // legs, timing-dependent). A replaced instance needs no restore: it is gone, and the new one starts unhidden.
    auto restore = [&] {
        const u32 h = g_prompt_hidden.exchange(0);
        if (h && h == inst) {
            SetInstanceScale(h, 100.0f);
        } else if (h) {
            static int dropped = 0;
            if (++dropped <= 20)
                std::fprintf(stderr, "[prompt] the hidden instance %08X was replaced (now %08X): no restore into freed "
                             "memory (%d so far)\n", unsigned(h), unsigned(inst), dropped);
        }
    };
    const u32 sym = hud ? u32(generated::ReadU32(hud + 0x1FE0)) : 0u;
    const PromptPlace* place = inst ? PromptPlaceOf(sym) : nullptr;
    const ps2host::prompts::Icon* icon = place ? ps2host::prompts::IconFor(place->input) : nullptr;
    const float aspect = generated::ReadU32(0x002D8068u) != 0 ? ps2host::WideAspect() : 4.0f / 3.0f;
    std::vector<ps2host::GameText> layer;
    auto picture = [&](const ps2host::prompts::Icon* ic, float x, float y, float w, float h, u32 x0, u32 y0, u32 x1,
                       u32 y1, float alpha) {
        ps2host::GameText g;
        g.image_w = x1 - x0;
        g.image_h = y1 - y0;
        g.image.resize(std::size_t(g.image_w) * g.image_h);
        for (u32 yy = y0; yy < y1; ++yy)
            for (u32 xx = x0; xx < x1; ++xx) {
                u32 px = ic->rgba[std::size_t(yy) * ic->width + xx];
                const u32 a = u32(float(px >> 24) * alpha);
                g.image[std::size_t(yy - y0) * g.image_w + (xx - x0)] = (px & 0x00FFFFFFu) | (a << 24);
            }
        g.x = x, g.y = y, g.width = w, g.height = h;
        layer.push_back(std::move(g));
    };
    // The Colossus grab's "L1 + R1" (his idea 12-10 22:55: "durch ersetzen gebe es kein flashen" - as the Circle mash):
    // in another template the whole HUD symbol is hidden (scale 0) and our layer draws L1's icon, a "+" and R1's in
    // the plates' places (512 x 512: L1 40..80 x 419..446, R1 98..137 x 413..446, P's replay of his capture 31227) -
    // nothing of the game's left for the bridge's plate swap to miss (it flickered L1 / R1 through, his 22:45).
    if (inst && sym == kSymbolL1R1) {
        const ps2host::prompts::Icon* l1 = ps2host::prompts::IconFor(10);
        const ps2host::prompts::Icon* r1 = ps2host::prompts::IconFor(11);
        if (l1 && r1) {
            bursting = false;
            last_seen = now;
            if (g_prompt_hidden != inst) {
                restore();
                SetInstanceScale(inst, 0.0f);
                g_prompt_hidden = inst;
            }
            // L and R in turn (his session 22:52: "nichts impliziert ... das diese abwechselnd gedrückt werden sollten"):
            // the icon to press grows and is bright, the other small and dim - swapping 3.125 times a second (2.5 + 25 %, his 23:05: "perfekt"), a smooth
            // swing (the Circle mash's icon pulses the same way). 30 steps a second: the layer redrawn only then.
            static const auto from = now;
            const int step = int(std::chrono::duration<float>(now - from).count() * 30.0f);
            static int drawn_step = -1;
            static const ps2host::prompts::Icon *drawn_l = nullptr, *drawn_r = nullptr;
            static float drawn_aspect = 0;
            if (shown && l1r1_drawn && drawn_l == l1 && drawn_r == r1 && drawn_aspect == aspect && drawn_step == step)
                return;
            drawn_step = step;
            const float swing = std::sin(float(step) / 30.0f * 2.0f * 3.14159265f * 1.5625f);   // +1 L's turn, -1 R's (25 % faster, his 23:05)
            const float base = 30.0f / 512;
            auto turn = [&](const ps2host::prompts::Icon* ic, float cx, float cy, float k) {   // k: 0..1, its turn
                const float h = base * (1.0f + 0.22f * k), w = h / aspect;
                picture(ic, cx - w / 2, cy - h / 2, w, h, 0, 0, ic->width, ic->height, 0.45f + 0.55f * k);
            };
            turn(l1, 60.0f / 512, 432.5f / 512, std::max(0.0f, swing));
            ps2host::GameText plus;
            plus.text = "+";
            plus.x = 89.0f / 512;
            plus.y = 418.0f / 512;
            plus.height = 26.0f / 512;
            plus.centre = true;
            plus.colour = 0xFFFFFF;
            layer.push_back(std::move(plus));
            turn(r1, 117.5f / 512, 429.5f / 512, std::max(0.0f, -swing));
            ps2host::SetGameSubtitleTexts(layer);
            shown = l1r1_drawn = true;
            drawn_l = l1, drawn_r = r1, drawn_aspect = aspect;
            last_icon = nullptr;
            return;
        }
    }
    l1r1_drawn = false;
    if (!icon) {
        restore();
        if (last_icon && sym && IsFailSymbol(sym) && !bursting) bursting = true, burst_from = now;
        const float t = bursting ? std::chrono::duration<float>(now - burst_from).count() : 1e9f;
        if (bursting && t < 0.7f && last_icon) {
            const u32 iw = last_icon->width, ih = last_icon->height;
            const float k = t / 0.7f, alpha = 1.0f - k * k;
            for (int q = 0; q < 4; ++q) {
                const int qx = q & 1, qy = q >> 1;
                const float dx = (qx ? 1.0f : -1.0f) * (0.6f * k) * last_w, dy = ((qy ? 0.4f : -0.5f) * k + 1.2f * k * k) * last_h;
                picture(last_icon, last_cx - last_w / 2 + qx * last_w / 2 + dx, last_cy - last_h / 2 + qy * last_h / 2 + dy,
                        last_w / 2, last_h / 2, qx * iw / 2, qy * ih / 2, (qx + 1) * iw / 2, (qy + 1) * ih / 2, alpha);
            }
            ps2host::SetGameSubtitleTexts(layer);
            shown = true;
            return;
        }
        bursting = false;
        // (kept a moment: the fail may come a few pictures after the slot emptied)
        if (now - last_seen > std::chrono::milliseconds(300)) last_icon = nullptr;
        if (shown) ps2host::SetGameSubtitleTexts({});
        shown = false;
        return;
    }
    bursting = false;
    last_seen = now;
    if (place->hide) {
        if (g_prompt_hidden != inst) {
            restore();
            SetInstanceScale(inst, 0.0f);
            g_prompt_hidden = inst;
        }
    } else {
        restore();
    }
    // A square icon in the picture's shape (the wide one in play), as tall as the box, centred in it.
    float h = (place->y1 - place->y0) / 512.0f;
    if (place->pulse) {
        // PS2HOST_PULSE_STEP=n (diagnosis, P1 12-10): the pulse's size changes only every n-th frame - each change
        // redraws the whole prompt label on the EE thread (his fight 6400-6600: 34 % of the EE). Default 1 = as before.
        static const u32 step = [] {
            const char* e = std::getenv("PS2HOST_PULSE_STEP");
            return e && std::atoi(e) > 1 ? u32(std::atoi(e)) : 1u;
        }();
        static u32 tick = 0;
        ++tick;
        h *= 1.0f + 0.08f * std::sin(float(tick - tick % step) * 0.35f);
    }
    const float w = h / aspect;
    const float cx = (place->x0 + place->x1) / 2 / 512.0f, cy = (place->y0 + place->y1) / 2 / 512.0f;
    static bool last_plate = false;
    if (shown && icon == last_icon && h == last_h && w == last_w && cx == last_cx && cy == last_cy &&
        last_plate == !place->hide)
        return;   // the layer as it is
    last_icon = icon, last_h = h, last_w = w, last_cx = cx, last_cy = cy, last_plate = !place->hide;
    if (!place->hide) {
        // R1 HOLD: the game's own dark plate (the probe's untextured 161616 at 41..84 x 412..445) drawn again, opaque,
        // over its letters "R1" - the word under it (baked into the symbol in the player's language) stays.
        constexpr u32 n = 32;
        static std::vector<u8> plate = [] {
            std::vector<u8> m(n * n);
            const float r = 6.0f, c = (n - 1) / 2.0f, half = n / 2.0f - r;
            for (u32 y = 0; y < n; ++y)
                for (u32 x = 0; x < n; ++x) {
                    const float dx = std::max(0.0f, std::fabs(x - c) - half), dy = std::max(0.0f, std::fabs(y - c) - half);
                    m[y * n + x] = u8(std::clamp((r + 0.5f - std::hypot(dx, dy)) * 255.0f, 0.0f, 255.0f));
                }
            return m;
        }();
        ps2host::GameText p;
        p.mask = plate;
        p.mask_w = p.mask_h = n;
        p.colour = 0x161616;
        p.x = 39.0f / 512, p.y = 410.0f / 512, p.width = 48.0f / 512, p.height = 37.0f / 512;
        layer.push_back(std::move(p));
    }
    picture(icon, cx - w / 2, cy - h / 2, w, h, 0, 0, icon->width, icon->height, 1.0f);
    ps2host::SetGameSubtitleTexts(layer);
    shown = true;
}
void FrameEnd(lifted::Context& c) {
    HudPromptProbe();
    HudPromptIcons();
    // The setting read here, at run time: at the overrides' registration the run's --setting values are not in yet.
    // ON by default since engine 3104ec5 (the rename fix: the HUD clean with it - build/m1_frames_hud3104_v1; real
    // time EE 100 % -> 59-62 %, pictures/s the same 45-48); frame_end_sleep=0: the game's own spin.
    static const bool sleep = ps2host::Setting("frame_end_sleep", "1") != "0";
    if (!sleep) {
        F_00186C00(c);
        return;
    }
    F_0018AB28(c);
    F_0014D800(c);
    F_0025ED38(c);
    const u32 t = u32(generated::ReadU32(0x10000000u));          // Timer0's count
    if (t < u32(generated::ReadU32(0x002FCCF8u)))               // it wrapped since the last frame
        generated::Write64(0x00336920u, generated::ReadU64(0x00336920u) + 0x10000u);
    const u64 clock = generated::ReadU64(0x00336920u) + u64(t);
    generated::Write32(0x002FCCF8u, t);
    generated::Write32(0x002D7A74u, u32(s32(u32(clock)) - s32(u32(generated::ReadU32(0x0036A098u)))));
    {
        ps2host::InterruptWait wait;
        while (u32(generated::ReadU32(0x002D7A94u)) == 1u) ps2host::SleepUntilNextInterrupt();
    }
    const s32 fps = s32(u32(generated::ReadU32(0x002D7A48u)));
    if (fps != 0) {                                              // the original's break 7 on a zero divisor
        // The original's 50 is the immediate at 0x186CC4 - one of the logic-rate sites (kRates[0]: 60 at 60 Hz, 120
        // at 120 Hz). A fixed 50 here gave 50 / 60 = 0 at 60 Hz: the in-engine scenes ran ~47 % fast in real time
        // (the maintainer 2026-12-01: "the whole game too fast"; the intro 14.7 s instead of PAL's 21.6 s).
        // (Diagnosis: frame_end_fixed50=1 brings the old fixed 50 back - the music check, 2026-12-02.)
        static const bool fixed50 = ps2host::SettingOn("frame_end_fixed50");
        c.r[4] = u64(s64((fixed50 ? 50 : s32(lifted::Immediate(0, 50))) / fps));
        F_00186B30(c);
    }
    F_00186A40(c);
}

// The same wait as a function of its own (2026-12-02, the Steam Deck study): 0x18ABC8 =
//   while (*(u32*)0x2D7A94 == 1) for (n = 20000; n; --n);
// called from other places than the frame end (through the dispatcher); it spun 11.9 % of the EE thread in the first
// fight (build/deck_threads_sample_ee.log, 4 cores / 8 threads) - a whole SMT sibling's worth on a 4-core machine.
// Asleep as in FrameEnd (frame_end_sleep=0: the game's spin). On leaving: v0 = 20000, v1 = the flag's last value
// (not 1), a0 = 0x2D0000, as the original leaves them.
void PictureEndWait(lifted::Context& c) {
    static const bool sleep = ps2host::Setting("frame_end_sleep", "1") != "0";
    if (!sleep) {
        F_0018ABC8(c);
        return;
    }
    u32 flag = u32(generated::ReadU32(0x002D7A94u));
    if (flag == 1u) {
        ps2host::InterruptWait wait;
        while ((flag = u32(generated::ReadU32(0x002D7A94u))) == 1u) ps2host::SleepUntilNextInterrupt();
    } else {
        flag = 1u;                                               // not entered: v1 keeps the compared 1
    }
    c.r[2] = 0x4E20u;
    c.r[3] = u64(s64(s32(flag)));
    c.r[4] = 0x002D0000u;
}

// Test runs without the movies (M2, the maintainer 2026-11-24: skip the cutscenes to save time):
// run setting skip_movies=1 (--setting skip_movies=1). 0x00191978 says whether the movie is finished (+0x154 of the
// movie object *(0x00337100), the end-of-stream flag the stream reader 0x00192AC8 sets, or its position).
//
// Corrected 2026-11-24 evening: 0x00191978 is asked twice - by the PRELOAD loop (0x001912E8-0x00191378, "buffer full
// or end of stream") and by the PLAYBACK loop (call at 0x001915C8, returns to 0x001915D0). Setting the end-of-stream
// flag during the preload left the movie's audio (989snd PCM stream, started after the preload by 0x0018FC78) running
// with no stop or close - its ring buffer looped (from decoding the batches). Now the skip answers "finished" only
// in the playback loop: the movie leaves through 0x001915D8, the same exit the game's OWN skip takes (the loop tests
// newly pressed buttons in the pad block 0x0032ED80, 0x001914D4-0x00191548), and its teardown closes the audio.
// GoW II has its own movie skip, so this stays a test-run switch (no player feature, the maintainer's rule).
// play_movie (below, a PART2 test) sets this: the movie it asks for plays in full, skip_movies or not.
std::atomic<bool> g_movie_asked{false};

// Diagnosis for GitHub issue #5 (P1 2026-12-11, run setting log_movie_end=1): the Translator movie in the Auditorium
// of Lahkesis plays ~80 s, then hangs for ever inside the decode (stack 0x190E50 > 0x191858 > 0x192000 > libmpeg),
// its sound looping. Static: the read callback 0x1904C8 feeds 16 KB chunks from a 16-slot ring (stream/file object
// 0x32F1C0: +0x08 file size, +0x0C position, +0x14 base, +0x18 write slot, +0x1C free slots, +0x20 read slot, +0x24
// filled, +0x28 state 0 idle / 1 reading / 2 done / 3 read refused); 0x1878B8 refuses a read at the file's end
// (size - position = 0) -> state 3, never left -> the callback answers 0 bytes for ever and the blocking reader
// 0x192AC8 (EOF only on < 0) spins. The player's own end test 0x191978: +0x154 EOF, else +0x140 (0/1: +0x54 >= +0x50;
// 2: libmpeg 0x2AB988) of the movie object *(0x337100). Logged: each change of the stream state and once a second
// (GuestFrame) during a movie - the name (0x36A4B6), the stream fields and the movie object's end-test fields.
void LogMovieState(const char* why) {
    const u32 s = 0x0032F1C0u, m = u32(generated::ReadU32(0x00337100u));
    char name[0x14] = {};
    for (u32 i = 0; i < 0x13; ++i) name[i] = char(generated::ReadU8(0x0036A4B6u + i));
    std::fprintf(stderr,
                 "[movie_end] %s frame %llu \"%s\" stream: size %u pos %u base %u wslot %d free %d rslot %d filled %d "
                 "state %d | movie %08X: +140 %d +50 %d +54 %d +154 %d\n",
                 why, (unsigned long long)ps2host::GuestFrame(), name, u32(generated::ReadU32(s + 0x08u)),
                 u32(generated::ReadU32(s + 0x0Cu)), u32(generated::ReadU32(s + 0x14u)),
                 s32(generated::ReadU32(s + 0x18u)), s32(generated::ReadU32(s + 0x1Cu)),
                 s32(generated::ReadU32(s + 0x20u)), s32(generated::ReadU32(s + 0x24u)),
                 s32(generated::ReadU32(s + 0x28u)), m, m ? s32(generated::ReadU32(m + 0x140u)) : 0,
                 m ? s32(generated::ReadU32(m + 0x50u)) : 0, m ? s32(generated::ReadU32(m + 0x54u)) : 0,
                 m ? s32(generated::ReadU32(m + 0x154u)) : 0);
}
// (An EOF workaround here - -1 once state 3 and the ring empty - was tried 12-11 and never fired: in both hung walks
// the ring still held 14 slots at state 3 and the callback was never called again; the decoder stops consuming,
// the hang is in libmpeg/IPU at 0x2B2348 - P's PS2_IPU_TRACE_LAST covers it. Removed.)
void MovieReadCallback(lifted::Context& c) {
    static const bool log = ps2host::SettingOn("log_movie_end");
    F_001904C8(c);
    if (!log) return;
    const s32 state = s32(generated::ReadU32(0x0032F1C0u + 0x28u));
    static s32 last_state = -1;
    static u64 last_frame = 0;
    const u64 frame = ps2host::GuestFrame();
    if (state != last_state) { LogMovieState(state == 3 ? "STATE 3 (read refused)" : "state"); last_state = state; }
    else if (frame >= last_frame + 60) LogMovieState(c.r[2] ? "second" : "second, 0 bytes");
    else return;
    last_frame = frame;
}

// Issue #5, round 2 (P's reading 12-12 of the [ipu-last] block: the IPU waits correctly for video that libmpeg never
// demuxes; ~367 KB of stream are still in the ring, the demuxer is called 58M times and takes 0 bytes). The reader
// 0x192AC8 calls sceMpegDemuxPss(a0 movie, a1 data, a2 bytes) and, on 0 taken with movie +0x134 set, loops on
// +0x144 (1/2/3) trimming +0x108. log_movie_end=1 logs per call change / per second: what it was given, the packet
// start code at a1, what it took, and the movie's +0x134 +0x144 +0x108 (audio side, suspected full).
void MovieDemux(lifted::Context& c) {
    static const bool log = ps2host::SettingOn("log_movie_end");
    if (!log) { F_002AFAE8(c); return; }
    const u32 mv = u32(c.r[4]), data = u32(c.r[5]), size = u32(c.r[6]);
    const u32 b0 = data ? u32(generated::ReadU32(data & ~3u)) : 0u;
    const u32 code = data ? ((b0 & 0xFFu) << 24 | (b0 >> 8 & 0xFFu) << 16 | (b0 >> 16 & 0xFFu) << 8 | b0 >> 24) : 0u;
    F_002AFAE8(c);
    const s32 took = s32(c.r[2]);
    static u64 zeros = 0, last_frame = 0;
    static bool was_zero = false;
    const u64 frame = ps2host::GuestFrame();
    const bool zero = took == 0;
    zeros = zero ? zeros + 1 : 0;
    if (zero == was_zero && frame < last_frame + 60) return;
    was_zero = zero;
    last_frame = frame;
    std::fprintf(stderr, "[movie_demux] frame %llu given %u at %08X (code %08X%s) took %d, zeros in a row %llu | movie %08X: "
                 "+4C %d +134 %d +144 %d +108 %d +13C %d +140 %d +154 %d\n",
                 (unsigned long long)frame, size, data, code, (data & 3u) ? " unaligned" : "", took,
                 (unsigned long long)zeros, mv, s32(generated::ReadU32(mv + 0x4Cu)), s32(generated::ReadU32(mv + 0x134u)),
                 s32(generated::ReadU32(mv + 0x144u)), s32(generated::ReadU32(mv + 0x108u)),
                 s32(generated::ReadU32(mv + 0x13Cu)), s32(generated::ReadU32(mv + 0x140u)),
                 s32(generated::ReadU32(mv + 0x154u)));
}

// The audio stream callback 0x192788 (sceMpegAddStrCallback 0x2AFB08 from 0x192538, type 2/3/4 by movie +0x144):
// copies the packet (cbstr a1: +0x8 data, +0xC length) into the movie's audio ring (+0xFC base, +0x100 size, +0x104
// read pos, +0x108 fill); when fill + length > size it sets +0x134 = 1 and returns 0 - the demuxer then takes 0
// bytes. log_movie_end=1: every refusal's first and then once per second, with the ring's numbers.
void MovieAudioCallback(lifted::Context& c) {
    static const bool log = ps2host::SettingOn("log_movie_end");
    if (!log) { F_00192788(c); return; }
    const u32 cb = u32(c.r[5]);
    const s32 len = s32(generated::ReadU32(cb + 0xCu));
    F_00192788(c);
    const s32 ret = s32(c.r[2]);
    const u32 mv = u32(generated::ReadU32(0x00337100u));
    static u64 refusals = 0, last_frame = 0;
    static bool was_refused = false;
    const u64 frame = ps2host::GuestFrame();
    const bool refused = ret == 0;
    refusals = refused ? refusals + 1 : 0;
    if (refused == was_refused && frame < last_frame + 60) return;
    was_refused = refused;
    last_frame = frame;
    std::fprintf(stderr, "[movie_audio] frame %llu packet %d bytes -> %s (refusals in a row %llu) | ring +FC %08X size "
                 "+100 %d read +104 %d fill +108 %d | +134 %d +138 %d +144 %d\n",
                 (unsigned long long)frame, len, refused ? "REFUSED" : "taken", (unsigned long long)refusals,
                 u32(generated::ReadU32(mv + 0xFCu)), s32(generated::ReadU32(mv + 0x100u)),
                 s32(generated::ReadU32(mv + 0x104u)), s32(generated::ReadU32(mv + 0x108u)),
                 s32(generated::ReadU32(mv + 0x134u)), s32(generated::ReadU32(mv + 0x138u)),
                 s32(generated::ReadU32(mv + 0x144u)));
}

// The audio ring's only drain 0x191900 (from the per-frame movie loop: returns to 0x191300/0x1915C4/0x191600): calls
// the sender a0 with the ring, then fill -= sent. log_movie_end=1: once per second the calls, bytes sent and fill.
void MovieAudioDrain(lifted::Context& c) {
    static const bool log = ps2host::SettingOn("log_movie_end");
    if (!log) { F_00191900(c); return; }
    const u32 mv = u32(generated::ReadU32(0x00337100u));
    const u32 sender = u32(c.r[4]), from = u32(c.r[31]);
    const s32 before = mv ? s32(generated::ReadU32(mv + 0x108u)) : 0;
    F_00191900(c);
    const s32 after = mv ? s32(generated::ReadU32(mv + 0x108u)) : 0;
    static u64 calls = 0, sent = 0, zero_calls = 0, last_frame = 0;
    ++calls;
    sent += u64(before - after > 0 ? before - after : 0);
    if (before == after) ++zero_calls;
    const u64 frame = ps2host::GuestFrame();
    if (frame < last_frame + 60) return;
    // The sender 0x18FB98 switches on *(0x336ED4) (1: 0x1900D0, 2: 0x190280, which reads 0x336EC0/EC4/ECC).
    std::fprintf(stderr, "[movie_drain] frame %llu: %llu calls (%llu sent nothing), %llu bytes sent; last from %08X sender "
                 "%08X fill %d -> %d of %d | mode 336ED4 %d, 336EC0 %d EC4 %d EC8 %d ECC %d\n",
                 (unsigned long long)frame, (unsigned long long)calls,
                 (unsigned long long)zero_calls, (unsigned long long)sent, from, sender, before, after,
                 mv ? s32(generated::ReadU32(mv + 0x100u)) : 0, s32(generated::ReadU32(0x00336ED4u)),
                 s32(generated::ReadU32(0x00336EC0u)), s32(generated::ReadU32(0x00336EC4u)),
                 s32(generated::ReadU32(0x00336EC8u)), s32(generated::ReadU32(0x00336ECCu)));
    calls = sent = zero_calls = 0;
    last_frame = frame;
}

// P's read 12-12 of the sender's mode 2 (0x190280): ADPCM ring of 0x1000 per channel in SPU RAM, filled in 0x100 blocks;
// free = (pos - *(0x336ECC)) & 0xFFF once *(0x336EC0) != 0 (started), else 0x1000 - *(0x336EC4) (prefill); pos =
// 0x2A8300 (989snd sync RPC 0x5B: the IOP voice's play position). Under 0x100 free it sends nothing. log_movie_end=1:
// once a second its return next to EC0/EC4/ECC - a frozen pos while started = our IOP/SPU2 answer (P's side).
void MoviePlayPos(lifted::Context& c) {
    static const bool log = ps2host::SettingOn("log_movie_end");
    F_002A8300(c);
    if (!log) return;
    static u64 last_frame = 0, calls = 0;
    static u32 last_pos = 0xFFFFFFFFu;
    ++calls;
    const u32 pos = u32(c.r[2]);
    const u64 frame = ps2host::GuestFrame();
    if (frame < last_frame + 60 && pos != 0xFFFFFFFFu) return;
    std::fprintf(stderr, "[movie_pos] frame %llu: pos %08X (last second's %08X, %llu calls) | EC0 %d EC4 %d ECC %d -> free "
                 "%u\n", (unsigned long long)frame, pos, last_pos, (unsigned long long)calls,
                 s32(generated::ReadU32(0x00336EC0u)), s32(generated::ReadU32(0x00336EC4u)),
                 s32(generated::ReadU32(0x00336ECCu)), (pos - u32(generated::ReadU32(0x00336ECCu))) & 0xFFFu);
    last_pos = pos;
    last_frame = frame;
    calls = 0;
}

void MovieFinished(lifted::Context& c) {
    if (u32(c.r[31]) == 0x001915D0u && ps2host::SettingOn("skip_movies") && !g_movie_asked.load()) {
        c.r[2] = 1;
        return;
    }
    F_00191978(c);
}

// Debugging (the maintainer 2026-11-26: for debugging we should be able to skip them right away):
// run setting movie_skip_anytime=1 lets every movie be skipped with the game's own buttons, also on its first viewing.
// The original allows that only from a movie's second viewing on ("Bonus*" movies always; docs/FINDINGS.md "When the
// game lets a movie be skipped"): 0x00190CF8(a0) stores a0 to the flag 0x2D7B24 the playback loop's button test
// needs. With the setting the flag is always 1.
// SKIP CUTSCENES (issue #8, the maintainer 2026-12-13: an option to skip cutscenes "with any button or X/A"; player
// setting skip_cutscenes, GAME ENHANCEMENTS, OFF = the original): the same flag. The game's own skip then works on
// a first viewing too - a new press of Cross / Circle / Square / Triangle after ~0.25 s. The in-engine scenes need
// nothing: they skip with Cross a moment in even on a first viewing (no seen-list of their own; run 11-26 22:20).
// Taken when a movie starts (0x190CF8 runs then).
void SetMovieSkippable(lifted::Context& c) {
    if (ps2host::SettingOn("skip_cutscenes") || ps2host::SettingOn("movie_skip_anytime")) c.r[4] = 1;
    F_00190CF8(c);
}

// INFINITE MAGIC (the maintainer 2026-12-11: "entwickel einen infinite magic cheat"), run setting infinite_magic=1.
// The game's own switch, not a written meter: its game object (*0x2D7F74) carries FreeCombat_InfiniteHealth /
// _InfiniteMagic / _InfiniteGodMode at +0x2A0 / +0x2A4 / +0x2A8 (bound by 0x1E19E8 at 0x1E3230-0x1E3294, the
// challenge modes' flags), copied to the globals 0x2D8034 / 0x2D8038 / 0x2D803C (0x25E72C; also from the player's
// byte +0x9D bit 3 at 0x20DBC4, cleared at 0x25BF54 / 0x1EFB88). The two readers of 0x2D8038:
//   0x00216270 spend magic: flag set (and bit 14 of the character's [+0]+0x170 clear) -> nothing is taken;
//   0x00216388 "enough magic?": flag set (same bit) -> yes.
// The setting raises 0x2D8038 only while these two run and puts the game's value back after: nothing else sees it,
// nothing goes into a save, and switching it off mid-play is immediate. Found statically (ELF xrefs, P1 12-11).
void WithInfiniteMagic(lifted::Context& c, void (*fn)(lifted::Context&)) {
    if (!ps2host::SettingOn("infinite_magic")) { fn(c); return; }
    const u32 before = u32(generated::ReadU32(0x002D8038u));
    generated::Write32(0x002D8038u, 1u);
    fn(c);
    generated::Write32(0x002D8038u, before);
}
void SpendMagic(lifted::Context& c) { WithInfiniteMagic(c, F_00216270); }
void EnoughMagic(lifted::Context& c) { WithInfiniteMagic(c, F_00216388); }

// No language screen (the maintainer's decision 2026-11-23: the language is a RECOMP OPTIONS line, not goLangSelect).
// 0x0025BBA8 runs once a frame on the state word 0x002D88E8 (jump table 0x002EEEC0): 0 load, 1 wait, 2 open
// goLangSelect, 3 wait for its flag then SetLanguage(the choice), 4 0x001EAAA0, 5 done. In state 2 the port sets the
// language the boot mapping (0x001EF830, from the console's OSD setting) already chose - SetLanguage again, because
// at boot the sound was not up yet and only now does SMPD get its voice language (command 0x1D) - and goes on with
// state 4, as after a choice. lang_select=1 (test runs) shows the screen.
// M4: the RECOMP OPTIONS line LANGUAGE (options_page.cpp, setting game_language: en fr de it es ru) chooses instead,
// Russian included (the game's id 6, which no OSD language maps to - FINDINGS "Language"); unset = the console's.
void BootScreens(lifted::Context& c) {
    const u32 state = u32(generated::ReadU32(0x002D88E8u));
    if (state == 2 && !ps2host::SettingOn("lang_select")) {
        c.r[4] = generated::ReadU32(0x002D73C4u);       // the game's language id (the boot mapping's)
        const int chosen = gow2::GameLanguageId();
        if (chosen > 0) c.r[4] = u32(chosen);
        F_001EF7D0(c);
        generated::Write32(0x002D88E8u, 4);
        return;
    }
    F_0025BBA8(c);
}

// The crash after PAUSE > Quit Game > New Game / Load in German (his sessions 12-09, v0.4.1 too; "a read at
// 0x48FFE439, outside guest memory"; runs_2026-12-09_quit_title_crash.sh): placing the difficulty page, 0x157AB0
// (from 0x157D30) walks an instance left from the pause movie (007A1FAC, its symbol 0x88: ONE 8-byte entry) with the
// shell's count for that symbol (7) and hands 0x174B08 the words past it as nodes (016B037B, then +0x10 48FFE3F9).
// English and French never place that symbol there. A node that is no guest object - outside the 32 MB or not
// word-aligned, or its +0x10 so - is skipped (it is nothing the game made).
bool GuestObject(u32 a) { return a < 0x02000000u && (a & 3) == 0; }
void ResourceListChecked(lifted::Context& c) {
    const u32 node = u32(c.r[4]);
    if (!GuestObject(node) || !GuestObject(u32(generated::ReadU32(node + 0x10u)))) {
        static int said = 0;
        if (said++ < 4) std::fprintf(stderr, "[movie] a resource list node %08X that is no object, skipped\n", unsigned(node));
        return;
    }
    F_00174B08(c);
}

// No "Use Previous Screen Settings?" (the maintainer 2026-12-02: skipped as the language screen; the aspect ratio is a
// RECOMP OPTIONS line). The prompt (text id 5175) opens when the game object's (*0x2D7F74) BootUp_WideScreen (+0x1DC)
// or BootUp_ProgressiveScan (+0x1E0) is set (bound to the movies by 0x1E2B34 / 0x1E2B58; 0x0025BD08 tests them for
// the shell's first screen +0x1D8 = 4). They come from a save's screen bits (+0xA4 of its 0x3E0-byte record at
// 0x335D20, called from 0x26E18C / 0x26E710) through 0x0026E858(bits): 0x2E8A50 = bits (written only), +0x1DC = bit
// 0, +0x1E0 = bit 1. The port passes 0 - as a card saved without those settings. Clearing them at 0x25BD08 instead
// was not enough (the card's settings arrive after it; runs_2026-12-02_screen_prompt.sh). screen_prompt=1 keeps it.
void ScreenBits(lifted::Context& c) {
    if (!ps2host::SettingOn("screen_prompt")) c.r[4] = 0;
    F_0026E858(c);
}

// 60 Hz (M3, the maintainer 2026-11-23: the PAL version at 60 Hz everywhere, movies at their 25 fps). The EU game's
// logic counts in 50ths of a second (dt = blanks / 50); Option P's blanks are always 59.94 Hz, so unchanged it would
// run 20 % fast. The US values instead (docs/FINDINGS.md "M3: the 60-Hz sites"): 26 code immediates the toolkit reads
// at run time (game.json "immediates", in this order - lifted::Immediate(k, original)) and 3 data words.
// logic_hz=50 (test runs) keeps the PAL values, for comparing. logic_hz=120 (M3, the maintainer 2026-11-24: 120 Hz
// test and integration once 60 runs cleanly) scales the same sites to 120 per second; it needs 120-Hz guest blanks
// (MainRoutine sets the engine's guest rate to 119.88, engine d406476) - at 59.94-Hz blanks it would run at half speed.
// kKeep = the instruction's own value at that rate (ResetImmediate).
struct ImmediateValue { u64 sixty; u64 one_twenty; const char* what; };
constexpr u64 kKeep = ~0ull;
constexpr ImmediateValue kRates[] = {
    {0x3C, 0x78, "0x186CC4 addiu 50 -> 60 / 120"}, {0x3C, 0x78, "0x189F6C addiu 50 -> 60 / 120"},
    {0x42700000, 0x42F00000, "0x12B9C4 lui 50.0"}, {0x42700000, 0x42F00000, "0x18A030 lui 50.0 (timing core)"},
    {0x42700000, 0x42F00000, "0x1A0D50 lui 50.0"}, {0x42700000, 0x42F00000, "0x1B8C00 lui 50.11 (ori: entry 26)"},
    {0x42700000, 0x42F00000, "0x1BE850 lui 50.0"}, {0x42700000, 0x42F00000, "0x1BEA20 lui 50.0"},
    {0x42700000, 0x42F00000, "0x1BF87C lui 50.0"}, {0x42700000, 0x42F00000, "0x1F68D0 lui 50.15 (ori: entry 27)"},
    {0x42700000, 0x42F00000, "0x1F7CB8 lui 50.0"}, {0x42700000, 0x42F00000, "0x1F92D0 lui 50.0"},
    {0x42700000, 0x42F00000, "0x1FB214 lui 50.0"},
    // 0x21B084 (F_0021B080, the red souls' flight - called with the frame's step, 1/60 at 60 Hz): NOT a rate. Kept at
    // 50.0: converted, the souls were thin pale streaks instead of the thick deep-red clouds his PCSX2 (US) shots show;
    // kept, they match them (his reports 12-09; bisect tools/m1/runs_2026-12-10_souls_keep_pal.sh, mask 0x2000).
    {kKeep, kKeep, "0x21B084 lui 50.0 (souls: kept)"},
    {0x42700000, 0x42F00000, "0x227E28 lui 50.0"}, {0x42700000, 0x42F00000, "0x228720 lui 50.0"},
    {0x42700000, 0x42F00000, "0x2388C0 lui 50.0"}, {0x42700000, 0x42F00000, "0x23ED80 lui 50.0"},
    {0x42700000, 0x42F00000, "0x242BC0 lui 50.0"}, {0x42700000, 0x42F00000, "0x243120 lui 50.0"},
    {0x42700000, 0x42F00000, "0x24430C lui 50.0"}, {0x42700000, 0x42F00000, "0x24DA20 lui 50.0"},
    // Timer0 ticks per blank / 100: 115.2 (50 Hz) -> 96.1 (59.94) -> 48.05 (119.88).
    {0x42C00000, 0x42400000, "0x189FD8 lui 115.2 (high)"}, {0x3333, 0x3333, "0x189FDC ori 115.2 (low)"},
    // 1/fps^2: 1/2500 -> 1/3600 -> 1/14400.
    {0x39910000, 0x38910000, "0x102860 lui 1/2500 (high)"}, {0xA2B4, 0xA2B4, "0x102864 ori 1/2500 (low)"},
    // The low halves of 50.11 / 50.15: kept at 60 (60.11 / 60.15, as the US game), exact at 120 (120.11 / 120.15).
    {kKeep, 0x3852, "0x1B8C14 ori 0x70A4"},          {kKeep, 0x4CCD, "0x1F68E0 ori 0x999A"},
};
constexpr int kImmediates = sizeof kRates / sizeof kRates[0];
static_assert(kImmediates == 28, "game.json lists 28 immediates");

int LogicHz() {
    const std::string v = ps2host::Setting("logic_hz", "60");
    return v == "50" ? 50 : v == "120" ? 120 : 60;
}

void ApplyLogicRate(int hz) {
    // Diagnosis (2026-12-01, the intro ~47 % fast at 60 Hz in real time): logic_keep_pal=<hex mask> keeps the
    // immediates whose bit is set at their PAL value (bit k = kRates[k]) - to find the site by halves. Unset: none.
    const u64 keep_pal = std::strtoull(ps2host::Setting("logic_keep_pal", "0").c_str(), nullptr, 16);
    for (int k = 0; k < kImmediates; ++k) {
        u64 v = hz == 120 ? kRates[k].one_twenty : hz == 60 ? kRates[k].sixty : kKeep;
        if ((keep_pal >> k) & 1u) v = kKeep;
        if (v == kKeep) lifted::ResetImmediate(k);
        else lifted::SetImmediate(k, v);
    }
}

// FAST BOOT (the maintainer 2026-12-06: the start's black window "1-2.5 s" if it can be, safely). From the main
// routine until the first menu movie runs its scripts (the title or a boot screen - the first picture), the vertical
// blanks come fast_boot_factor times as often (SetFastForward, real time only). The game counts in blanks, so it sees
// the same frames, only sooner; nothing is on screen or heard yet. Safe by design:
// - off at the first menu movie's set-variable call (gow2::MenuMovieSeen; the boot plays no movie), at the latest
//   after kFastBootPictures pictures - never into anything shown;
// - the IOP (disc, sound driver) keeps its own real-time clock: its waits stay as long as they are, so the game can
//   never run ahead of the disc or the sound; the loader's wait (LoaderWaitStep) gives it its slices as before;
// - 8x at most: above it the blank timer's stall reset brings normal pace back (2026-12-06), 16x/32x measured slower.
// fast_boot=0 switches it off (the plain start: ~4.6 s to the first picture, 8x: ~3.0 s).
constexpr unsigned kFastBootPictures = 900;
bool g_fast_boot = false;

void FastBootStart() {
    if (!ps2host::Setting("fast_boot", "1").compare("0")) return;
    unsigned factor = unsigned(std::atoi(ps2host::Setting("fast_boot_factor", "8").c_str()));
    factor = std::clamp(factor, 1u, 8u);
    if (factor <= 1) return;
    ps2host::SetFastForward(factor);
    g_fast_boot = true;
    ps2host::Note("fast boot", std::to_string(factor) + "x until the first menu picture");
}

// Once a picture (the timing core).
void FastBootStep() {
    if (!g_fast_boot) return;
    static unsigned pictures = 0;
    ++pictures;
    if (gow2::MenuMovieSeen() || pictures >= kFastBootPictures) {
        ps2host::SetFastForward(1);
        g_fast_boot = false;
        std::fprintf(stderr, "[boot] fast boot off at picture %u (%s)\n", pictures,
                     gow2::MenuMovieSeen() ? "a menu movie" : "the limit");
    }
}

// Once the executable is in memory and the settings are read (RegisterGameOverrides runs before both): the main
// routine is the first thing the entry calls after the SDK's start-up. The immediates, then the data words:
// 0x2D7A48 frames per second (int), 0x2D7A68 / 0x2D7A6C one frame in seconds (float).
void MainRoutine(lifted::Context& c) {
    const int hz = LogicHz();
    ApplyLogicRate(hz);
    // The timing core measures each picture with Timer0 and clamps it to >= 1 blank: under virtual time (test runs)
    // the timer used to advance in whole 1-ms slices, so 7-/8-ms readings at 120 Hz counted as a whole 8.34-ms blank
    // (+3.7 % game time, FINDINGS "M3 confirmation"). Timer reads at the slice's own time and a slice ends on the
    // blank (engine 98ff0a1 + f3e9e1b): game/guest 1.0025. Real time was always exact.
    ps2host::SetVirtualTimerFine(true);
    // 120 Hz needs 120-Hz guest blanks (the toolkit's guest_hz, engine d406476): twice NTSC's 59.94, so the Timer0 immediate
    // (48.05 ticks/100 a blank = 576 kHz / 119.88) matches. A guest_hz setting or PS2HOST_GUEST_HZ given for the run
    // wins (the engine read those already). 50 / 60: the engine's 59.94 stays.
    if (hz == 120 && ps2host::Setting("guest_hz", "").empty() && std::getenv("PS2HOST_GUEST_HZ") == nullptr)
        ps2host::SetGuestHz(119.88);
    // (Diagnosis: logic_keep_pal_data=1 leaves the three data words at PAL's 50 / 1/50, as logic_keep_pal the code's.)
    if (hz != 50 && !ps2host::SettingOn("logic_keep_pal_data")) {
        const u32 step = hz == 120 ? 0x3C088889u : 0x3C888889u;   // 1/120, 1/60
        generated::Write32(0x002D7A48u, static_cast<u32>(hz));
        generated::Write32(0x002D7A68u, step);
        generated::Write32(0x002D7A6Cu, step);
    }
    ps2host::Note("logic rate", std::to_string(hz) + " Hz");
    // The PERFORMANCE OVERLAY's SPEED: the pictures a second the game is made for at this rate (one a blank).
    if (hz == 120) ps2host::SetGamePictureRate(119.88);
    else if (hz == 50) ps2host::SetGamePictureRate(50.0);
    // ...and its SPEED from the blanks, not the pictures (the maintainer 2026-12-01: "30 FPS / 50 % feels like 60 /
    // 100 %"): GoW steps its logic by the time gone (dt from the blanks) and shows every other picture when behind,
    // so its game time is the blanks' time; FPS stays its pictures a second.
    ps2host::SetGameSpeedFromBlanks(true);
    // Palettes baked into the texels (2026-12-06): the shader's per-texel CLUT lookups were half the GPU time at
    // 4x (PROFILE_BY=sampling); baked, the same pictures (5x and native refs 63/63), GPU -22..-26 % at 4x and -14..-21 %
    // at 1080 in the fight's windows, the renderer's thread -6.7 %, 1080 with aniso16 + FXAA ~100 -> ~116 pictures a
    // second; decodes 286k -> 673 by frame 8400. PS2HOST_GPU_BAKED_CLUT=0: the indices, as before.
    ps2host::SetPaletteBakedDefault(true);
    // (The port setting gpu_cpu_clut - every CLUT load by the GS model against the brown HUD / magenta soldiers -
    // is gone since engine 510889e: CLUT loads look only at the blocks they read and a recording ends beside
    // GPU-held ones; clean both ways, without the 5.6 ms read-back a picture it cost - M5, 2026-11-26.)
    // M4: the game's menu lettering for RECOMP OPTIONS (menu_font.cpp). menu_font_test=1 (test runs): a few lines in it
    // over every picture, to compare with the game's own rows.
    // Russian (game_language=ru, the game's id 6 - no console language maps to it) has its own shell and font.
    gow2::LoadMenuFont(gow2::GameLanguageId() == 6);
    gow2::TakeSettingsAtStart();
    FastBootStart();
    if (ps2host::SettingOn("menu_font_test")) {
        std::vector<ps2host::GameText> texts;
        gow2::MenuText(texts, "Recomp Options", 47.0f, 440.0f - 3 * 36.0f, gow2::kMenuChosen);
        gow2::MenuText(texts, "Aspect Ratio: 16:9", 47.0f, 440.0f - 2 * 36.0f, gow2::kMenuBlue);
        gow2::MenuText(texts, "Windowed", 465.0f, 440.0f - 2 * 36.0f, gow2::kMenuBlue, true);
        gow2::MenuText(texts, "Language", 47.0f, 440.0f - 36.0f, gow2::kMenuGold);
        ps2host::SetGameTexts(texts);
    }
    F_00146388(c);
}

// The loader's wait (2026-12-06, the maintainer: ~7 s of black window before the first picture, at every start):
// 0x18D490 is `while (0x18CD68()) 0x17F370();` - a BUSY spin on the loader's state (INTC_STAT read 2.9 M times in
// the boot's first 7 s). The EE never waits there, so in real time the IOP got only its once-a-frame slice: one RPC
// turn per blank, ~580 of them. As the console's IOP runs beside the spinning EE, the loop's body first gives the IOP
// a slice and takes its replies (RunIopBetweenSteps; real time only - virtual time and the JOINED gate unchanged).
// Only during the boot, until the first menu movie (MenuMovieSeen, as the fast boot): in the game's own loads (a save,
// an area) it kept the music from starting - the bathhouse save silent (the maintainer's A/B 2026-12-06 evening: music
// with loader_iop_slice=0, also with the fast boot on). Run setting loader_iop_slice=0 turns it off entirely.
void LoaderWaitStep(lifted::Context& c) {
    static const bool slice = ps2host::Setting("loader_iop_slice", "1") != "0";
    if (slice && !gow2::MenuMovieSeen()) ps2host::RunIopBetweenSteps();
    F_0017F370(c);
}

// M2 check (test runs, log_disc_reads=1): does the game read PART2.PAK on the disc's second layer? SMPD maps a TOC
// location >= 10,000,000 to (location - 10,000,000) + base2, base2 = layer 1's start + 267 = 2,081,163 for the EU disc
// (docs/FINDINGS.md "SMPD.IRX disc access"); base2 = 267 would mean the dual-layer info did not arrive. The engine
// records every sector range read (Disc::Record); once a picture (the timing core) the new ones are looked at: the
// first 16 reads at or above 2,081,163 noted, and the counts and the highest sector so far.
constexpr u32 kPart2Lsn = 2081163u;

// VOICE VOLUME's speech (his decision 12-10): the game's files are no ISO entries but GODOFWAR.TOC's, inside PART1.PAK
// / the layer-1 part - so the engine is given their sectors (engine 4a47686 SetSpeechSectors): every copy of every
// .VAG / .VA1-5 / .VP1-5 (1,361 on the EU disc, all languages). TOC: u32 n, n x {name[24], size, count, index}, then
// the u32 locations; a copy at location L is PART1.PAK's LSN + L, or (L - 10,000,000) + kPart2Lsn (as SMPD maps it).
void SetSpeechSectors() {
    ps2host::Disc& disc = ps2host::GuestDisc();
    std::vector<u8> toc;
    ps2host::Disc::File part1;
    if (!disc.ReadFile("GODOFWAR.TOC", &toc) || !disc.Find("PART1.PAK", &part1) || toc.size() < 4) {
        std::fprintf(stderr, "[speech] no GODOFWAR.TOC / PART1.PAK - voice volume off\n");
        return;
    }
    u32 n = 0;
    std::memcpy(&n, toc.data(), 4);
    const std::size_t table = 4 + std::size_t(n) * 36;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> runs;
    for (u32 i = 0; i < n && table <= toc.size(); ++i) {
        const u8* e = toc.data() + 4 + std::size_t(i) * 36;
        const std::string name(reinterpret_cast<const char*>(e), strnlen(reinterpret_cast<const char*>(e), 24));
        const std::size_t dot = name.rfind('.');
        if (dot == std::string::npos) continue;
        std::string ext = name.substr(dot + 1);
        for (char& ch : ext) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        const bool speech = ext == "VAG" || (ext.size() == 3 && (ext[0] == 'V') && (ext[1] == 'A' || ext[1] == 'P') &&
                                            ext[2] >= '1' && ext[2] <= '5');
        if (!speech) continue;
        u32 size = 0, count = 0, index = 0;
        std::memcpy(&size, e + 24, 4);
        std::memcpy(&count, e + 28, 4);
        std::memcpy(&index, e + 32, 4);
        for (u32 k = 0; k < count && table + (std::size_t(index) + k + 1) * 4 <= toc.size(); ++k) {
            u32 location = 0;
            std::memcpy(&location, toc.data() + table + (std::size_t(index) + k) * 4, 4);
            const u32 first = location >= 10000000u ? location - 10000000u + kPart2Lsn : part1.lsn + location;
            runs.push_back({first, first + (size + 2047u) / 2048u});
        }
    }
    std::fprintf(stderr, "[speech] %zu speech copies from GODOFWAR.TOC\n", runs.size());
    ps2host::iop::SetSpeechSectors(runs);
}

size_t g_disc_seen = 0;
u32 g_part2_reads = 0, g_low_layer1_reads = 0, g_highest_lsn = 0;

// The timing core's measured mode (0x2D7A70 bit 0 set, bit 1 clear) takes Timer0's ticks since the last picture
// (stored at 0x2D7A7C), divides them by the ticks per hundredth of a blank (the immediate at 0x189FD8), clamps that to
// 100..400 (max.s / min.s at 0x189FF8 / 0x189FFC: 1 to 4 blanks), and divides blanks by the frames per second: one
// step = 1/fps .. 4/fps seconds. At 50 / 60 Hz the cap is 1/12.5 / 1/15 s; at 120 Hz it would be 1/30 s - a picture
// that takes longer would run the game slower than real time (2026-11-25: real-time runs at 120 Hz read exactly
// 0x3D088889 = 4/120). At 120 Hz the cap is 8 blanks instead, the same 1/15 s as at 60 Hz: the step is recomputed
// here when the original hit its cap (below the cap the result is the original's, bit for bit). (AsFloat / AsBits:
// above, at BLOOD STAYS.)

void LiftStepCapAt120(u32 flags_before) {
    if ((flags_before & 3u) != 1u) return;                                   // not the measured branch
    const u32 delta = u32(generated::ReadU32(0x002D7A7Cu));
    const float per_hundredth = AsFloat(0x42403333u);                       // 48.05: 576 kHz / 119.88 / 100
    const float hundredths = float(delta) / per_hundredth;
    if (!(hundredths > 400.0f)) return;                                      // below the cap: the original's step
    const float blanks = std::min(hundredths, 800.0f) / 100.0f;
    const float step = blanks / 120.0f;
    generated::Write32(0x002D7A68u, AsBits(step));
    generated::Write32(0x002D7A6Cu, AsBits(step * AsFloat(u32(generated::ReadU32(0x002D7A4Cu))) *
                                          AsFloat(u32(generated::ReadU32(0x002D7A50u)))));
    ps2host::Note("step cap 120", "timing: a picture over 4 blanks at 120 Hz - step up to 8 blanks (1/15 s)");
}

// Diagnosis (check_rings=1), 2026-11-25: under --gpu the main thread stays in 0x24AC80 from about blank 2706 on
// (same call stack at 2750 and 2820; the timing core is not reached any more, the pictures stand still). 0x24AC80
// takes two objects (a0, a3; an object with 0xF4 & 0x300 stands for its parent at +0x18) and walks each one's ring
// at +0xFC (node +0 = next, +8 = a tagged word) until it is back at the ring's first node (0x24AD68 / 0x24AE08) -
// a ring that does not lead back would never end. Before the original runs, both rings are walked here with a bound;
// one that does not come back is noted with its nodes (once per first node).
void CheckRing(u32 object, const char* which) {
    if (object == 0 || object >= 0x02000000u) return;
    if (u32(generated::ReadU32(object + 0xF4u)) & 0x300u) object = u32(generated::ReadU32(object + 0x18u));
    if (object == 0 || object >= 0x02000000u) return;
    const u32 start = u32(generated::ReadU32(object + 0xFCu));
    if (start == 0) return;
    u32 node = start, steps = 0;
    std::string path;
    do {
        if (steps < 12) { char hex[16]; std::snprintf(hex, sizeof hex, " %08X", node); path += hex; }
        if (node == 0 || node >= 0x02000000u) break;
        node = u32(generated::ReadU32(node));
        ++steps;
    } while (node != start && steps < 100000);
    if (node == start) return;
    char line[160];
    std::snprintf(line, sizeof line, "ring: %s object %08X ring %08X does not lead back (%u steps, at %08X); nodes:",
                  which, object, start, steps, node);
    char key[40];
    std::snprintf(key, sizeof key, "ring %08X", start);
    ps2host::Note(key, line + path);
}

std::atomic<u64> g_pictures{0};   // the timing core's calls (check_rings' watchdog)

// One ring for the hang dump: up to 64 nodes from `head` (node +0 = next) - back at `sentinel` = whole, else the
// node it runs into again (or a bad pointer) marks the break. Each node's +8 word is listed beside it.
void DumpRing(const char* what, u32 owner, u32 sentinel, u32 first) {
    std::string out;
    char item[40];
    u32 node = first, steps = 0;
    std::vector<u32> seen;
    const char* end = "64 nodes, not back";
    while (steps < 64) {
        if (node == sentinel) { end = "back at the start"; break; }
        if (node == 0 || node >= 0x02000000u) { end = "a bad pointer"; break; }
        if (std::find(seen.begin(), seen.end(), node) != seen.end()) { end = "LOOPS without the start"; break; }
        seen.push_back(node);
        std::snprintf(item, sizeof item, " %08X(+8 %08X)", node, u32(generated::ReadU32(node + 8u)));
        out += item;
        node = u32(generated::ReadU32(node));
        ++steps;
    }
    std::fprintf(stderr, "[ring] %s of %08X (start %08X): %u nodes, %s at %08X:%s\n", what, owner, sentinel, steps, end,
                 node, out.c_str());
}

void DumpObjectRings(const char* name, u32 object, int depth) {
    if (object == 0 || object >= 0x02000000u) return;
    const u32 flags = u32(generated::ReadU32(object + 0xF4u));
    std::fprintf(stderr, "[ring] %s object %08X flags F4 %08X parent(+18) %08X\n", name, object, flags,
                 u32(generated::ReadU32(object + 0x18u)));
    if (flags & 0x300u) { DumpObjectRings("  its parent", u32(generated::ReadU32(object + 0x18u)), depth); return; }
    const u32 fc = u32(generated::ReadU32(object + 0xFCu));
    if (fc) DumpRing("+FC ring", object, fc, u32(generated::ReadU32(fc)));
    DumpRing("+A8 ring", object, object + 0xA8u, u32(generated::ReadU32(object + 0xA8u)));
    if (depth > 0 && fc) {   // the objects the +FC ring's nodes name (their +8 words, untagged): their +A8 rings
        u32 node = u32(generated::ReadU32(fc));
        for (int i = 0; i < 16 && node != fc && node && node < 0x02000000u; ++i) {
            const u32 tagged = u32(generated::ReadU32(node + 8u));
            const u32 other = tagged & ~7u;
            if (other && other < 0x02000000u)
                DumpRing("  +A8 ring of a node's object", other, other + 0xA8u, u32(generated::ReadU32(other + 0xA8u)));
            node = u32(generated::ReadU32(node));
        }
    }
}

// The game's handles (0x24ADA8 and the like): untagged (low 3 bits 0), index = handle >> 23 into the table at
// *(0x2D82B4) (lui 0x2E, -0x7D4C), 12 bytes an entry; the word at +8 must equal the handle, the one at +0x10 is
// the object.
u32 ResolveHandle(u32 handle) {
    if (handle & 7u) return 0;
    const u32 entry = u32(generated::ReadU32(0x002D82B4u)) + (handle >> 23) * 12u + 8u;
    if (entry >= 0x02000000u || u32(generated::ReadU32(entry)) != handle) return 0;
    return u32(generated::ReadU32(entry + 8u));
}

// 0x24AC80's self call (0x24B14C, a tail call): with s7 = a0's object and fp = a3's, the first untagged word in
// fp's +FC ring names s4, s4 +0x1BC names X; X[0] == s7 ends it, else it calls itself with a3 = X[0]. A chain that
// comes round without meeting s7 never ends (on the console: the stack would run out).
void DumpChain(u32 s7, u32 fp) {
    for (int step = 0; step < 12; ++step) {
        if (fp == 0 || fp >= 0x02000000u) { std::fprintf(stderr, "[ring] chain %d: fp %08X bad\n", step, fp); return; }
        if (u32(generated::ReadU32(fp + 0xF4u)) & 0x300u) fp = u32(generated::ReadU32(fp + 0x18u));
        const u32 holder = u32(generated::ReadU32(fp + 0xFCu));
        u32 handle = 0;
        if (holder) {
            for (u32 node = u32(generated::ReadU32(holder)), n = 0; node != holder && node && n < 64; ++n) {
                const u32 word = u32(generated::ReadU32(node + 8u));
                if ((word & 7u) == 0) { handle = word; break; }
                node = u32(generated::ReadU32(node));
            }
        }
        const u32 s4 = ResolveHandle(handle);
        const u32 x_handle = s4 && s4 < 0x02000000u ? u32(generated::ReadU32(s4 + 0x1BCu)) : 0;
        const u32 x = ResolveHandle(x_handle);
        const u32 next = x && x < 0x02000000u ? u32(generated::ReadU32(x)) : 0;
        std::fprintf(stderr, "[ring] chain %d: fp %08X (F4 %08X) handle %08X -> s4 %08X, +1BC %08X -> X %08X, "
                             "X[0] %08X%s\n",
                     step, fp, u32(generated::ReadU32(fp + 0xF4u)), handle, s4, x_handle, x, next,
                     next == s7 ? " = s7: ends" : "");
        if (s4 && s4 < 0x02000000u) {   // 0x24B1E4 on: s3 = s4 +0x1C8, its ring at +0xA8 (0x24B288 / 0x24B2B0)
            const u32 s3 = u32(generated::ReadU32(s4 + 0x1C8u));
            std::fprintf(stderr, "[ring] s4 %08X +1C8 = %08X\n", s4, s3);
            if (s3 && s3 < 0x02000000u) DumpRing("+A8 ring (s4's +1C8)", s3, s3 + 0xA8u, u32(generated::ReadU32(s3 + 0xA8u)));
        }
        if (next == s7 || !next) return;
        fp = next;
    }
}

void DumpHungPair(u32 a0, u32 a3, u32 ra, u64 call) {
    std::fprintf(stderr, "[ring] 0x24AC80 call %llu stuck: a0 %08X a3 %08X from %08X\n",
                 (unsigned long long)call, a0, a3, ra);
    DumpObjectRings("a0", a0, 0);
    DumpObjectRings("a3", a3, 0);
    std::fprintf(stderr, "[ring] the self-call chain from a3:\n");
    DumpChain(a0, a3);
    std::fprintf(stderr, "[ring] (and with the two swapped:)\n");
    DumpChain(a3, a0);
    std::fflush(stderr);
}

void PairTest(lifted::Context& c) {
    static const bool check = ps2host::SettingOn("check_rings");   // first call: the settings are read by then
    if (!check) { F_0024AC80(c); return; }
    CheckRing(u32(c.r[4]), "a0");
    CheckRing(u32(c.r[7]), "a3");
    // A watchdog thread: no picture (the timing core) for 3 s of real time = the hang. Then: whether the last call
    // is still inside (a loop in 0x24AC80) or calls go on (a loop further out), the last 16 calls, and the rings of
    // the last call's objects ([ring] lines on stderr), once.
    struct Call { u32 a0, a3, ra, result; };
    static Call recent[16];
    static std::atomic<u64> calls{0}, in_flight{~0ull};
    static std::once_flag started;
    std::call_once(started, [] {
        std::fprintf(stderr, "[ring] watchdog on (0x24AC80's first call)\n");
        std::thread([] {
            u64 pictures_seen = ~0ull, calls_seen = 0;
            for (;;) {
                // (virtual time runs the hang fast: about 80 blanks in 0.23 s of real time)
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                const u64 pictures = g_pictures.load(), now_calls = calls.load();
                if (pictures == pictures_seen && pictures > 1000) {   // (not a loading pause early on)
                    std::fprintf(stderr, "[ring] no picture for 0.5 s (picture %llu): 0x24AC80 calls %llu (+%llu in "
                                         "that time), call %llu %s\n",
                                 (unsigned long long)pictures, (unsigned long long)now_calls,
                                 (unsigned long long)(now_calls - calls_seen), (unsigned long long)in_flight.load(),
                                 in_flight.load() == ~0ull ? "(none inside)" : "INSIDE");
                    for (u64 i = now_calls > 16 ? now_calls - 16 : 0; i < now_calls; ++i) {
                        const Call& r = recent[i % 16];
                        std::fprintf(stderr, "[ring] call %llu: a0 %08X a3 %08X from %08X returned %08X\n",
                                     (unsigned long long)i, r.a0, r.a3, r.ra, r.result);
                    }
                    // (calls counts returned calls: the one inside is slot now_calls, shown above as the oldest)
                    const u64 stuck = in_flight.load() != ~0ull ? now_calls : now_calls - 1;
                    const Call& last = recent[stuck % 16];
                    DumpHungPair(last.a0, last.a3, last.ra, stuck);
                    return;
                }
                pictures_seen = pictures;
                calls_seen = now_calls;
            }
        }).detach();
    });
    const u64 n = calls.load();
    Call& me = recent[n % 16];
    me = Call{u32(c.r[4]), u32(c.r[7]), u32(c.r[31]), 0xFFFFFFFFu};
    in_flight = n;
    F_0024AC80(c);
    me.result = u32(c.r[2]);
    in_flight = ~0ull;
    calls.fetch_add(1);
}

// Test switch (M2 save test, no save point needed): force_save=PICTURE, force_save_id=N (default 3). The level script's
// opcode 15 (0x1DA23C in the script interpreter 0x1D9778) stores a save point's id into 0x2D7E50; the game loop
// 0x1DD488 then calls 0x26B458(id) (id -> 0x2D89E8, "Save Point %d"), which opens the save menu by 0x25A7A0 (mode 1,
// or 8 for ids 1, 2, 0x22; only from the game states 12/16/17 in 0x2D8850) - state 18, then 20 = 0x25E9D8, which
// writes the card through 0x26F488 (data%02d.bin, icon.sys). This stores the id once, from picture PICTURE on, as
// soon as the game state is 12 (in play); everything after that is the game's own path. Logged: the game state per
// 600 pictures while armed, the store, and each state change for 4000 pictures after it.
void ForceSave() {
    static const u64 at = u64(std::atoll(ps2host::Setting("force_save", "0").c_str()));
    if (at == 0) return;
    static const u32 id = u32(std::atoll(ps2host::Setting("force_save_id", "3").c_str()));
    static bool stored = false;
    static u64 stored_at = 0;
    static u32 last_state = 0xFFFFFFFFu;
    const u64 picture = g_pictures.load();
    const u32 state = u32(generated::ReadU32(0x002D8850u));
    if (!stored) {
        if (picture % 600 == 0)
            ps2host::Note("force_save state " + std::to_string(picture),
                          "[save] picture " + std::to_string(picture) + ": game state " + std::to_string(state));
        if (picture < at || state != 12) return;
        generated::Write32(0x002D7E50u, id);
        stored = true;
        stored_at = picture;
        last_state = state;
        ps2host::Note("force_save store", "[save] picture " + std::to_string(picture) + ": save point id " +
                                              std::to_string(id) + " stored to 0x2D7E50 (game state 12)");
        return;
    }
    if (state == last_state || picture > stored_at + 4000) return;
    ps2host::Note("force_save state change " + std::to_string(picture),
                  "[save] picture " + std::to_string(picture) + ": game state " + std::to_string(last_state) + " -> " +
                      std::to_string(state) + ", save mode 0x2D88A8 = " +
                      std::to_string(u32(generated::ReadU32(0x002D88A8u))));
    last_state = state;
}

// Test switch (M2 PART2 check, no late level needed): play_movie=NAME, play_movie_at=PICTURE (default 1250). 669 of
// the TOC's 1744 files have copies only in PART2 (layer 2), among them 21 movies (RHODESRETURN.PSS, ...). The level
// script asks for a movie by 0x1DD1E0(name, a1) (from the interpreter 0x1D8920: name copied to 0x36A4B6, 0x13
// bytes); the level loop then plays it. This calls it once from picture PICTURE on, in play (game state 12), with
// the name on the guest stack below the caller's frame and the whole register state restored after it.
void PlayMovie(lifted::Context& c) {
    static const std::string name = ps2host::Setting("play_movie", "");
    if (name.empty()) return;
    static const u64 at = u64(std::atoll(ps2host::Setting("play_movie_at", "1250").c_str()));
    static bool done = false;
    if (done || g_pictures.load() < at || u32(generated::ReadU32(0x002D8850u)) != 12) return;
    done = true;
    g_movie_asked.store(true);
    const lifted::Context saved = c;
    const u32 sp = (u32(c.r[29]) - 0x200u) & ~0xFu;
    const u32 text = sp + 0x100u;
    for (std::size_t i = 0; i <= name.size() && i < 0x20; ++i)
        generated::Write8(text + u32(i), i < name.size() ? u8(name[i]) : u8(0));
    c.r[29] = sp;
    c.r[4] = text;
    c.r[5] = 0;
    lifted::Call(c, 0x001DD1E0u, 0x00189ED8u);
    ps2host::Note("play_movie", "[movie] picture " + std::to_string(g_pictures.load()) + ": asked for \"" + name +
                                    "\" by 0x1DD1E0, name buffer 0x36A4B6 now \"" +
                                    [] { std::string s; for (u32 i = 0; i < 0x13; ++i) { const char ch = char(generated::ReadU8(0x0036A4B6u + i)); if (!ch) break; s += ch; } return s; }() + "\"");
    c = saved;
}

// Diagnosis (the maintainer 2026-12-01, phase 2 of "game speed": log_game_time=1): each real second the game's own
// time against it - the steps it took (0x2D7A68: real seconds a step, worked out from Timer0 in the timing core,
// FINDINGS "Timing core"), summed: game seconds a real second (100 % = the console's pace, whatever the FPS) - with
// the blanks it was given, its pictures and the blanks it measured a picture (Timer0's 576 kHz ticks 0x2D7A7C against
// a blank's: 9610 at 59.94 Hz).
void LogGameTime() {
    static const bool on = ps2host::SettingOn("log_game_time");
    if (!on) return;
    using clock = std::chrono::steady_clock;
    static clock::time_point from = clock::now();
    static u64 blank_from = ps2host::LastVblankNs() / ps2host::GuestBlankNs();
    static double game_seconds = 0, measured_min = 1e9, measured_max = 0;
    static u32 pictures = 0;
    const u32 step_bits = u32(generated::ReadU32(0x002D7A68u));
    float step;
    std::memcpy(&step, &step_bits, sizeof step);
    game_seconds += step;
    const double measured = double(u32(generated::ReadU32(0x002D7A7Cu))) / (576000.0 / ps2host::GuestHz());
    measured_min = std::min(measured_min, measured);
    measured_max = std::max(measured_max, measured);
    ++pictures;
    const double real = std::chrono::duration<double>(clock::now() - from).count();
    if (real < 1.0) return;
    const u64 blank = ps2host::LastVblankNs() / ps2host::GuestBlankNs();
    std::fprintf(stderr, "[gametime] %.3f s real: game %.3f s (%.1f %%), %llu blanks (%.1f %% of %.2f Hz), %u pictures, "
                 "measured blanks a picture %.2f-%.2f, last step %.5f s\n", real, game_seconds,
                 100.0 * game_seconds / real, (unsigned long long)(blank - blank_from),
                 100.0 * double(blank - blank_from) / real / ps2host::GuestHz(), ps2host::GuestHz(), pictures,
                 measured_min, measured_max, double(step));
    from = clock::now();
    blank_from = blank;
    game_seconds = 0;
    measured_min = 1e9;
    measured_max = 0;
    pictures = 0;
}

void TimingCore(lifted::Context& c) {
    const u32 flags_before = u32(generated::ReadU32(0x002D7A70u));
    F_00189ED8(c);
    LogGameTime();
    g_pictures.fetch_add(1);
    FastBootStep();
    gow2::OptionsPageFrame(c);
    ForceSave();
    PlayMovie(c);
    if (LogicHz() == 120) LiftStepCapAt120(flags_before);
    // Diagnosis (log_timing_from=BLANK): from that blank on, 400 blanks of pictures - the blank (LastVblankNs over
    // 59.94 Hz), Timer0's ticks since the last picture (0x2D7A7C), the step (0x2D7A68) and the mode flags (0x2D7A70).
    static const long long timing_from = std::atoll(ps2host::Setting("log_timing_from", "0").c_str());
    if (timing_from > 0) {
        static u32 picture = 0;
        ++picture;
        const unsigned long long blank = ps2host::LastVblankNs() / ps2host::GuestBlankNs();
        if (blank >= u64(timing_from) && blank < u64(timing_from) + 400) {
            char line[200];
            std::snprintf(line, sizeof line, "timing: picture %u blank %llu ticks %u step %08X flags %08X", picture,
                          blank, u32(generated::ReadU32(0x002D7A7Cu)), u32(generated::ReadU32(0x002D7A68u)),
                          u32(generated::ReadU32(0x002D7A70u)));
            ps2host::Note("timing " + std::to_string(picture), line);
        }
    }
    if (!ps2host::SettingOn("log_disc_reads")) return;
    ps2host::Disc& disc = ps2host::GuestDisc();
    if (g_disc_seen == 0 && disc.Recorded().empty()) disc.Record(true);
    const auto& reads = disc.Recorded();
    for (; g_disc_seen < reads.size(); ++g_disc_seen) {
        const u32 lsn = reads[g_disc_seen].first, count = reads[g_disc_seen].second;
        if (lsn + count - 1 > g_highest_lsn) g_highest_lsn = lsn + count - 1;
        if (lsn >= kPart2Lsn) {
            if (g_part2_reads < 16)
                ps2host::Note("part2 read " + std::to_string(g_part2_reads),
                              "disc: PART2 read at LSN " + std::to_string(lsn) + ", " + std::to_string(count) + " sectors");
            ++g_part2_reads;
        } else if (lsn >= 2080896u) {
            ++g_low_layer1_reads;   // layer 1 below PART2's data: base2 wrong, or its directory
        }
    }
    // ps2host::Note prints a key once: one summary per 600 pictures (each its own key).
    static u32 pictures = 0;
    if (++pictures % 600 != 0) return;
    ps2host::Note("disc reads " + std::to_string(pictures),
                  "disc after " + std::to_string(pictures) + " pictures: " + std::to_string(reads.size()) + " reads, " +
                      std::to_string(g_part2_reads) + " in PART2 (LSN >= 2081163), " +
                      std::to_string(g_low_layer1_reads) + " on layer 1 below it, highest sector " +
                      std::to_string(g_highest_lsn));
}

// Diagnosis (M2 "fans", with P 2026-11-25): check_palette=1. 0x001757B8 builds the VIF1 packet of an object: per
// run of consecutive matrix indices a DMA REF tag (0x30000000 | qwc at the chain pointer *(0x003630E8), ADDR =
// palette + index * 64 at +4, an UNPACK V4-32 to VU1 at +0xC). The VU1 programs expect each 64-byte matrix as
// [c0, c1, c2, T] (T with w = 1.0); vif_watch2_4080.log showed about 25 % arriving permuted ([T,c0,c1,c2],
// [c0,T,c1,c2], ...), and a straight UNPACK means the palette entry itself is permuted. After the original this walks
// the tags it emitted and checks each referenced matrix (one w = 1.0, three w = 0): a count per 600 pictures; from
// picture check_palette_from on (default 3000) the first 16 permuted entries with 64 bytes either side, and the first
// 4 permuted entries' 16 words each handed to the engine's write watch for check_palette_pictures pictures (default
// 10) - each guest store to them is logged with the writing function and its callers ([write] lines). The first run
// (palette_4000.log) saw no store at all in 2 pictures: guest stores only - a DMA into RAM does not show there.
void PaletteCheck(lifted::Context& c) {
    static const bool on = ps2host::SettingOn("check_palette");
    if (!on) { F_001757B8(c); return; }
    static const u64 arm_from = u64(std::atoll(ps2host::Setting("check_palette_from", "3000").c_str()));
    static u64 good = 0, permuted = 0, shown = 0, summary_at = 600;
    // By the entry's address mod 64 (the "permutations" fit a read 16/32/48 bytes before the written entry):
    static u64 good_by_offset[4] = {}, permuted_by_offset[4] = {};
    static const u64 watch_pictures = u64(std::atoll(ps2host::Setting("check_palette_pictures", "10").c_str()));
    static u64 armed_at = 0;                  // the picture the watch was armed at (0: not yet)
    static bool disarmed = false;
    static std::vector<u32> watch;
    const u64 picture = g_pictures.load();
    if (armed_at && !disarmed && picture >= armed_at + watch_pictures) {
        ps2host::GuestMemory().WatchWrites({});
        disarmed = true;
        std::fprintf(stderr, "[palette] write watch off at picture %llu\n", (unsigned long long)picture);
    }
    const u32 start = u32(generated::ReadU32(0x003630E8u));
    F_001757B8(c);
    const u32 end = u32(generated::ReadU32(0x003630E8u));
    if (end <= start || end - start > 0x100000u) return;   // (a wrapped or reset chain: skipped)
    for (u32 tag = start; tag + 16u <= end; tag += 16u) {
        const u32 w0 = u32(generated::ReadU32(tag)), vif = u32(generated::ReadU32(tag + 0xCu));
        if (((w0 >> 28) & 7u) != 3u || (vif >> 24) != 0x6Cu) continue;   // REF tag with UNPACK V4-32
        const u32 qwc = w0 & 0xFFFFu, num = (vif >> 16) & 0xFFu, dest = vif & 0x3FFu;
        if (qwc == 0 || num != qwc || (qwc & 3u)) continue;
        const u32 ref = u32(generated::ReadU32(tag + 4u));
        const u32 base = (ref & 0x80000000u) ? (0x70000000u | (ref & 0x3FF0u)) : (ref & 0x01FFFFF0u);
        for (u32 m = 0; m < qwc / 4u; ++m) {
            const u32 entry = base + m * 64u;
            // A [rotation, T] matrix: exactly one w = 1.0, the other three w = 0.
            int ones = 0, zeros = 0, slot = -1;
            for (int q = 0; q < 4; ++q) {
                const u32 w = u32(generated::ReadU32(entry + u32(q) * 16u + 12u));
                if (w == 0x3F800000u) { ++ones; slot = q; } else if (w == 0u) ++zeros;
            }
            if (ones != 1 || zeros != 3) continue;
            if (slot == 3) { ++good; ++good_by_offset[(entry >> 4) & 3u]; continue; }
            ++permuted;
            ++permuted_by_offset[(entry >> 4) & 3u];
            // Examples from check_palette_from on: the entry and 64 bytes either side (the reading: a read 16/32/48
            // bytes before the entry its writer wrote - then T and the next columns sit next to it).
            if (picture >= arm_from && shown < 16) {
                ++shown;
                std::fprintf(stderr, "[palette] picture %llu tag %08X ref %08X matrix %u of %u at %08X -> VU1 %03X: "
                             "w = 1.0 in slot %d, ra %08X\n", (unsigned long long)picture, tag, ref, m, qwc / 4u, entry,
                             unsigned(dest + m * 4u), slot, u32(c.r[31]));
                for (int q = -4; q < 8; ++q) {
                    const u32 a = entry + u32(q * 16);
                    const u32 x = u32(generated::ReadU32(a)), y = u32(generated::ReadU32(a + 4u)),
                              z = u32(generated::ReadU32(a + 8u)), w = u32(generated::ReadU32(a + 12u));
                    std::fprintf(stderr, "[palette]   %+4d %08X: %08X %08X %08X %08X  (%g %g %g %g)%s\n", q * 16, a, x,
                                 y, z, w, AsFloat(x), AsFloat(y), AsFloat(z), AsFloat(w),
                                 q >= 0 && q < 4 ? "  <- read" : "");
                }
            }
            if (!armed_at && picture >= arm_from && !(entry & 0x70000000u) && watch.size() < 64u) {
                for (int q = 0; q < 16; ++q) watch.push_back(entry + u32(q) * 4u);   // all 16 words
                if (watch.size() >= 64u) {
                    ps2host::GuestMemory().WatchWrites(watch);
                    armed_at = picture;
                    std::string list;
                    for (std::size_t i = 0; i < watch.size(); i += 16) {
                        char item[16];
                        std::snprintf(item, sizeof item, " %08X", watch[i]);
                        list += item;
                    }
                    std::fprintf(stderr, "[palette] write watch on at picture %llu for %llu pictures, entries:%s\n",
                                 (unsigned long long)picture, (unsigned long long)watch_pictures, list.c_str());
                }
            }
        }
    }
    if (picture >= summary_at) {
        summary_at = picture + 600;
        std::fprintf(stderr, "[palette] picture %llu: %llu matrices in order, %llu permuted; by address mod 64 "
                     "(0/16/32/48): in order %llu/%llu/%llu/%llu, permuted %llu/%llu/%llu/%llu\n",
                     (unsigned long long)picture, (unsigned long long)good, (unsigned long long)permuted,
                     (unsigned long long)good_by_offset[0], (unsigned long long)good_by_offset[1],
                     (unsigned long long)good_by_offset[2], (unsigned long long)good_by_offset[3],
                     (unsigned long long)permuted_by_offset[0], (unsigned long long)permuted_by_offset[1],
                     (unsigned long long)permuted_by_offset[2], (unsigned long long)permuted_by_offset[3]);
    }
}

// Movies at their own 25 fps on the 59.94-Hz vertical blanks (M3, the maintainer's Variant A, 2026-11-23). The
// player's vertical-blank handlers 0x002A8930 / 0x002A8A58 show the next decoded picture (the queue's count at
// 0x0033E240) when their counter 0x0033E264 was >= 2, then set it to 1: one picture every 2 blanks - 25 fps at the
// PAL console's 50 Hz, but 30 fps here, 20 % ahead of the movie's real-time audio (which the IOP pulls by its play
// position). The cadence instead: 25/59.94 of a picture per blank, a picture shown when a whole one is due and one is
// waiting - 2 or 3 blanks each, 2.398 on average, the movie's exact speed (the 25-on-60 judder is the price; the
// maintainer chose it over switching the display to 50 Hz). The counter is set so the game's own code shows or
// holds; a blank with nothing queued keeps at most one picture's credit, as the console shows a late picture at once.
// At 120 Hz (guest_hz 119.88) the same: 25/119.88 a blank, 4 or 5 blanks a picture.
double g_movie_credit = 0.0;
std::atomic<unsigned long long> g_movie_blank_ns{0};   // the guest blank a movie's handler last ran at
void MovieBlank(lifted::Context& c, void (*original)(lifted::Context&)) {
    g_movie_blank_ns.store(ps2host::LastVblankNs());
    const s32 queued = s32(u32(generated::ReadU32(0x0033E240u)));
    g_movie_credit += 25.0 / ps2host::GuestHz();
    bool show = false;
    if (queued > 0 && g_movie_credit >= 1.0) {
        show = true;
        g_movie_credit -= 1.0;
    } else if (queued <= 0 && g_movie_credit > 1.0) {
        g_movie_credit = 1.0;
    }
    generated::Write32(0x0033E264u, show ? 2u : 0u);
    // M3 check (log_movie_cadence=1): per 600 blanks (10 s at 59.94 Hz, 5 s at 119.88) the pictures shown - 250.25
    // (125.1 at 120 Hz) is the movie's own speed - and the blanks with nothing queued (the decoder behind). Both handlers count (the player uses one).
    static const bool log_cadence = ps2host::SettingOn("log_movie_cadence");
    if (log_cadence) {
        static unsigned blanks = 0, shown = 0, empty = 0, window = 0;
        ++blanks;
        shown += show ? 1u : 0u;
        empty += queued <= 0 ? 1u : 0u;
        if (blanks == 600) {
            char line[128];
            std::snprintf(line, sizeof line, "movie cadence: %u pictures in 600 blanks, %u blanks with none queued",
                          shown, empty);
            ps2host::Note("movie cadence " + std::to_string(window++), line);
            blanks = shown = empty = 0;
        }
    }
    original(c);
}
void MovieBlankA(lifted::Context& c) { MovieBlank(c, F_002A8930); }
void MovieBlankB(lifted::Context& c) { MovieBlank(c, F_002A8A58); }

// Diagnosis (M2 movie skip, with P 2026-11-24): log_snd_batches=1 logs every command the EE queues for the
// 989snd/SMPD side through 0x002A78D0 ($a0 = command, $a1 = byte count, $a2 = the bytes; it copies them into the
// batch at 0x00339440). Shows whether a movie's teardown sends SMPD a stream stop. Test runs only.
void SndBatch(lifted::Context& c) {
    if (ps2host::SettingOn("log_snd_batches")) {
        static unsigned n = 0;
        const u32 cmd = u32(c.r[4]), size = u32(c.r[5]), data = u32(c.r[6]);
        char head[64];
        std::snprintf(head, sizeof head, "cmd 0x%X size %d data 0x%08X:", cmd, int(s32(size)), data);
        std::string line = head;
        const u32 shown = s32(size) > 0 ? (size < 64 ? size : 64) : 0;
        for (u32 i = 0; i < shown; ++i) {
            char b[4];
            std::snprintf(b, sizeof b, " %02X", unsigned(generated::ReadU8(data + i)));
            line += b;
        }
        ps2host::Note("snd batch " + std::to_string(n++), line);
    }
    F_002A78D0(c);
}

// libkernel's COP0 Status readers (M1 bring-up 2026-11-24). The translator reads every mfc0 as 0
// (engine/ps2decomp/lift.py), so these saw "interrupts off" and libkernel's start-a-thread routine 0x002D00E8
// (used by libmc2's init 0x002B7B20 for its worker 0x002B85F0, and at boot) returned -1 before StartThread: the
// memory card worker never ran and the game polled its first request forever. On the console a thread runs with
// Status.IE = 1, and EIE follows di/ei - which the host keeps as c.interrupts_off. These answer that way.
// 0x002CFC08: v0 = !(Status & IE) - "interrupts are disabled" (0 in a thread).
void InterruptsDisabled(lifted::Context& c) { c.r[2] = 0; }
// 0x002D4718 DisableIntr: v0 = whether EIE was set; interrupts off.
void DisableIntr(lifted::Context& c) { c.r[2] = c.interrupts_off ? 0 : 1; c.interrupts_off = 1; }
// 0x002D4768 EnableIntr: v0 = whether EIE was set; interrupts on.
void EnableIntr(lifted::Context& c) { c.r[2] = c.interrupts_off ? 0 : 1; c.interrupts_off = 0; }

// libmc2's command handlers not in ps2host/mc2.h yet (an audit 2026-11-24; names guessed): left to the game, they
// would talk to MC2_S1 through dbcman 0x8000131C, whose zero answers read as success - a clean stop instead, so the
// first use shows which one GoW II needs.
// Diagnosis (M2 load test 2026-11-25): log_mc2=1 logs each bound libmc2 command - socket, the name at a1, a2..t1 and
// the result - the first 400 calls ([mc2] lines). The save wrote BESCES-54206GOWII/, but Load answered "No God of
// War II data found": which request finds nothing.
template <void (*Handler)(lifted::Context&), u32 Command>
void Mc2Logged(lifted::Context& c) {
    static const bool on = ps2host::SettingOn("log_mc2");
    if (!on) { Handler(c); return; }
    static std::atomic<u32> logged{0};
    std::string name;
    const u32 at = u32(c.r[5]);
    if (Command != 0x02 && at != 0)
        for (u32 i = 0; i < 0x80; ++i) {
            const char ch = char(generated::ReadU8(at + i));
            if (!ch) break;
            name += (ch >= 0x20 && ch < 0x7F) ? ch : '?';
        }
    const u64 a0 = c.r[4], a2 = c.r[6], a3 = c.r[7], t0 = c.r[8], t1 = c.r[9];
    Handler(c);
    if (logged.fetch_add(1) >= 400) return;
    std::fprintf(stderr, "[mc2] picture %llu cmd 0x%02X socket %u name \"%s\" a2=%08X a3=%08X t0=%08X t1=%08X -> %08X\n",
                 (unsigned long long)g_pictures.load(), Command, unsigned(a0), name.c_str(), unsigned(a2),
                 unsigned(a3), unsigned(t0), unsigned(t1), unsigned(c.r[2]));
    if (Command == 0x0A && t1 != 0)
        std::fprintf(stderr, "[mc2]   GetDir count %u\n", unsigned(generated::ReadU32(u32(t1))));
}

template <u32 Address>
void Mc2Unbound(lifted::Context&) {
    char what[96];
    std::snprintf(what, sizeof what, "libmc2 command handler 0x%08X (not bound to ps2host::mc2 yet)", Address);
    throw ps2host::Unimplemented{what};
}

// 0x002D4D08 (M1 bring-up 2026-11-24): libkernel's kernel-mode register store - waits until COP0 Status.EIE is
// clear (di), sets Status.EXL/ERL, `sw $a1, 0($a0)`, EPC = $ra, eret. Its callers 0x002D4D78 / 0x002D4D88 /
// 0x002D4D98 load $a0 = 0xB0001000 / 0xB0001010 / 0xB0001020 (EE Timer 2 COUNT / MODE / COMP, uncached) and jump
// to it with the value in $a1. The translator has no eret (engine/ps2decomp/r5900.py), so the first run stopped
// there. What it does for the program is one word stored and a return to $ra; the interrupt masking around it
// only keeps the store atomic on the console, and the host's device writes are atomic already.
void KernelStore(lifted::Context& c) {
    generated::Write32(u32(c.r[4]) & 0x1FFFFFFFu, u32(c.r[5]));
}

void SetTimer2Count(lifted::Context& c) { generated::Write32(0x10001000u, u32(c.r[4])); }
void SetTimer2Mode(lifted::Context& c) { generated::Write32(0x10001010u, u32(c.r[4])); }
void SetTimer2Comp(lifted::Context& c) { generated::Write32(0x10001020u, u32(c.r[4])); }

// The game's saves on a card (the full-card rotation, Option P 2026-12-09): ONE folder BESCES-54206GOWII with its
// ten save files made in advance (data00..data10.bin) - neither folders nor files count them. Its index file of the
// same name does: ten entries of 16 bytes, a used one {slot, 0xCAFEBAD4, ...}, a free one 0xFFFFFFFF (his card of
// 12-06: 4 used, as the game's load screen showed). The game's limit is these ten.
int CountGameSaves(const std::string& card) {
    const std::string index = card + "/BESCES-54206GOWII/BESCES-54206GOWII";
    std::FILE* f = std::fopen(index.c_str(), "rb");
    if (!f) return 0;
    u8 bytes[160] = {};
    const std::size_t got = std::fread(bytes, 1, sizeof bytes, f);
    std::fclose(f);
    int used = 0;
    for (std::size_t at = 0; at + 8 <= got; at += 16) {
        u32 magic = 0;
        std::memcpy(&magic, bytes + at + 4, 4);
        if (magic == 0xCAFEBAD4u) ++used;
    }
    return used;
}

}  // namespace

namespace gow2 {
// The HUD's update ran in the last 4 pictures (in play; the title and its pages have no HUD - HUD EDGES).
bool HudRanRecently() {
    const u64 at = g_hud_frame.load(std::memory_order_relaxed);
    return at != 0 && ps2host::GuestFrame() - at <= 4;
}
// A movie plays: its vertical-blank handler ran within the last 0.2 s of guest time (the movies are 4:3 PSS).
bool MoviePlaying() {
    const unsigned long long last = g_movie_blank_ns.load();
    return last != 0 && ps2host::LastVblankNs() - last < 200000000ull;
}
}  // namespace gow2

#include "pipeline_hints.inc"

void RegisterGameOverrides() {
    // No FIELD OF VIEW: the game's camera angles are fixed (the maintainer 2026-12-09; toolkit 740781c).
    ps2host::SetFieldOfViewSupported(false);
    // The GPU pipelines GoW II draws with, made from the start in the background (pipeline_hints.inc: a fresh
    // install's cold driver cache made the whole shaders on the GS thread at their first draw).
    // PS2HOST_NO_PIPELINE_HINTS=1: none (the A/B of the cold check, P1 + P 2026-12-12).
    if (std::getenv("PS2HOST_NO_PIPELINE_HINTS") == nullptr)
        ps2host::SetGpuPipelineHints(kPipelineHints, sizeof kPipelineHints / sizeof kPipelineHints[0]);
    // A full card moves on at the start (Option P, the maintainer 2026-12-09): the game's ten slots, counted in its
    // index file (CountGameSaves); free space no test (the game makes its ten files in advance).
    ps2host::mc2::SetCardLimits({10, &CountGameSaves, 0});
    // The game's own IOP modules (989 Studios' sound library and SCEA Santa Monica's streamer, from cdrom0:\) run
    // compiled ahead of time (ioprecomp, game.json iop_modules): their protocols are the game's. M1 bring-up
    // 2026-11-24: with "loads succeed and run nothing" the EE bound servers 0x80000592/0x80000593 and called them
    // ~446,000 times in 40 s (frame 2400) with no answer - 0 IOP instructions run.
    ps2host::iop::RunModule("989NOMID.IRX");
    ps2host::iop::RunModule("SMPD.IRX");

    ps2host::Override(0x00190CF8u, SetMovieSkippable, "movie skippable flag - movie_skip_anytime=1 sets it always (debugging)");
    ps2host::Override(0x002A8300u, MoviePlayPos, "the IOP voice's play position (989snd 0x5B) - log_movie_end=1 logs it next to the ring state (issue #5)");
    ps2host::Override(0x00191900u, MovieAudioDrain, "the movie's audio ring drain - log_movie_end=1 logs bytes sent per second (issue #5)");
    ps2host::Override(0x00192788u, MovieAudioCallback, "the movie's audio stream callback - log_movie_end=1 logs refusals and the audio ring (issue #5)");
    ps2host::Override(0x002AFAE8u, MovieDemux, "sceMpegDemuxPss - log_movie_end=1 logs given/taken/packet code and the movie's audio state (issue #5)");
    ps2host::Override(0x001904C8u, MovieReadCallback, "the movie's read callback - log_movie_end=1 logs its stream state (issue #5)");
    ps2host::Override(0x00216270u, SpendMagic, "spend magic - infinite_magic=1: the game's own InfiniteMagic flag while it runs");
    ps2host::Override(0x00216388u, EnoughMagic, "enough magic? - infinite_magic=1: the game's own InfiniteMagic flag while it runs");
    ps2host::Override(0x00191978u, MovieFinished, "movie finished? - skip_movies=1 ends each movie in its playback loop (test runs)");
    ps2host::Override(0x0017F370u, LoaderWaitStep, "the loader's wait-loop body - the IOP runs beside it (real time)");
    ps2host::Override(0x00189ED8u, TimingCore, "timing core: the original, then the PART2 read check (log_disc_reads)");
    ps2host::Override(0x0016C498u, BloodDraw, "a drawing routine: BLOOD STAYS keeps the floor's blood marks (blood_stays)");
    ps2host::Override(0x001A9F10u, QteCheck, "the QTE prompt's check: AUTO QTE gives it the asked button (auto_qte)");
    // The 4:3 UI centred in a wide picture (UiPath1Filter; menu_font.cpp ShowMenuTexts for ours). PS2HOST_UI_CENTRE=0:
    // stretched with the picture, as before.
    if (const char* e = std::getenv("PS2HOST_UI_CENTRE"); !(e && e[0] == '0')) ps2host::SetPath1Filter(UiPath1Filter);
    ps2host::Override(0x0025CE20u, HudUpdate, "the HUD's update: noted for HUD EDGES (the HUD at its picture's edges in play)");
    ps2host::Override(0x00177008u, CameraProjection, "a camera's projection: HOR+ at a wide aspect (PS2HOST_HOR_PLUS=0: Vert-)");
    ps2host::Override(0x001F11E0u, KickCharge,"the push-block move: INSTANT KICK fills the kick's charge at once (instant_kick)");
    ps2host::Override(0x00239CF8u, Counted<0x00239CF8u, F_00239CF8>, "a stick / camera helper: counted for the prompt log");
    ps2host::Override(0x00239BC0u, Counted<0x00239BC0u, F_00239BC0>, "a stick / camera helper: counted for the prompt log");
    ps2host::Override(0x002164D8u, Counted<0x002164D8u, F_002164D8>, "a stick helper: counted for the prompt log");
    ps2host::Override(0x00216508u, Counted<0x00216508u, F_00216508>, "a stick helper: counted for the prompt log");
    ps2host::Override(0x00216530u, StickDirection, "the stick's direction: AUTO QTE gives a turn the asked one (auto_qte)");
    ps2host::Override(0x0019BB38u, MashMeter<F_0019BB38>, "a Circle mash meter: ONE-PRESS MASH fills it (one_press_mash)");
    ps2host::Override(0x001A55D8u, MashMeter<F_001A55D8>, "the other Circle mash meter: ONE-PRESS MASH fills it (one_press_mash)");
    ps2host::Override(0x001A99E8u, MashScene, "the scene mash meter (doors, levers): ONE-PRESS MASH (one_press_mash)");
    ps2host::SetPadHook(HoldPad);
    ps2host::SetStickHook(WaggleStick);
    ps2host::Override(0x001584B0u, HudItemFree, "the HUD's item free - drops our hidden prompt instance's handle when the game frees it (the hisfight crash)");
    ps2host::Override(0x001E75B8u, HudSymbolPlace, "the HUD symbol made: the door Circle smaller, bottom left (one_press_mash on)");
    ps2host::Override(0x0025A9A0u, ShowSymbol, "a HUD button symbol: hidden for AUTO QTE / ONE-PRESS MASH AUTO (auto_qte, one_press_mash)");
    ps2host::Override(0x002165B8u, MashAsk, "an object's button question: yes in the scene mash meter and the door grab (one_press_mash)");
    // VU1 in fast flag mode (M5, a bench 2026-11-26: 11.3 -> 9.7 ms, -14 %; the results without MAC / STATUS the
    // same - A7ED4D7AAD5164E4 both ways): fast blocks skip the flags only in programs that never read them. As ZOE;
    // the player's "vu_fast" setting can switch it off, --vu-exact for tests.
    ps2host::SetVuFastDefault(true);
    // The frame end with its wait asleep (FrameEnd, ON; frame_end_sleep=0: the game's spin). Before engine 3104ec5 it
    // brought the brown HUD / magenta soldiers back (an image renamed for a partial decode: R10); the 510889e boundary
    // is still needed with it (without it the HUD box goes brown again - a second fault).
    ps2host::Override(0x00186C00u, FrameEnd, "frame end: its wait for the picture's end asleep (frame_end_sleep=0: spin)");
    ps2host::Override(0x0018ABC8u, PictureEndWait, "the wait for the picture's end, called on its own: asleep (frame_end_sleep=0: spin)");
    ps2host::Override(0x0024AC80u, PairTest, "pair test over two rings - check_rings=1 checks both first (diagnosis)");
    ps2host::Override(0x001757B8u, PaletteCheck, "an object's VIF1 packet - check_palette=1 checks its matrices (diagnosis)");
    ps2host::Override(0x00146388u, MainRoutine,"main routine: the 60-Hz immediates and data words first (logic_hz)");
    ps2host::Override(0x0025BBA8u, BootScreens, "boot screens - no goLangSelect, the language comes from the settings");
    ps2host::Override(0x00174B08u, ResourceListChecked, "movie resource list - nodes that are no object skipped (Quit Game crash, German)");
    ps2host::Override(0x0026E858u, ScreenBits, "a save's screen bits - no \"Use Previous Screen Settings?\" (screen_prompt=1 keeps it)");
    ps2host::Override(0x002A8930u, MovieBlankA, "movie vertical blank: 25 fps by a cadence on the guest blanks (2/3 at 59.94)");
    ps2host::Override(0x002A8A58u, MovieBlankB, "movie vertical blank: 25 fps by a cadence on the guest blanks (2/3 at 59.94)");
    ps2host::Override(0x002A78D0u, SndBatch, "989snd command queue - log_snd_batches=1 logs each command (diagnosis)");
    gow2::RegisterOptionsPage();    // M4: RECOMP OPTIONS on the OPTIONS screen's Widescreen row (options_page.cpp)
    // The memory card (M2): libmc2's worker 0x002B85F0 dispatches the request at 0x00344180 (+4 command) through the
    // table at 0x002F9AD0 (command - 2) to these handlers, a0 = the socket (a static audit 2026-11-24). The host's
    // handlers keep the card as a directory (--memcard DIR; the player's build: memcard/ beside the executable).
    ps2host::Override(0x002B9950u, Mc2Logged<ps2host::mc2::GetInfo, 0x02>, "libmc2 command 0x02 GetInfo: the host's card");
    ps2host::Override(0x002B9CE8u, Mc2Logged<ps2host::mc2::Format, 0x03>, "libmc2 command 0x03 Format: the host's card");
    ps2host::Override(0x002BBBF0u, Mc2Logged<ps2host::mc2::ReadFile, 0x05>, "libmc2 command 0x05 ReadFile: the host's card");
    ps2host::Override(0x002BBDE0u, Mc2Logged<ps2host::mc2::WriteFile, 0x06>, "libmc2 command 0x06 WriteFile: the host's card");
    ps2host::Override(0x002BB6A0u, Mc2Logged<ps2host::mc2::Create, 0x07>, "libmc2 commands 0x07/0x0B Create/Mkdir: the host's card");
    ps2host::Override(0x002BC6D0u, Mc2Logged<ps2host::mc2::GetDir, 0x0A>, "libmc2 command 0x0A GetDir: the host's card");
    ps2host::Override(0x002BAA78u, Mc2Logged<ps2host::mc2::Lookup, 0x0E>, "libmc2 command 0x0E SearchFile's lookup: the host's card");
    ps2host::Override(0x002BA618u, Mc2Unbound<0x002BA618u>, "libmc2 command 0x04 (Unformat?) - unbound, stops");
    ps2host::Override(0x002BC3A0u, Mc2Unbound<0x002BC3A0u>, "libmc2 command 0x08 (Delete?) - unbound, stops");
    ps2host::Override(0x002BCCC0u, Mc2Unbound<0x002BCCC0u>, "libmc2 command 0x09 (Rename?) - unbound, stops");
    ps2host::Override(0x002BC5B8u, Mc2Unbound<0x002BC5B8u>, "libmc2 command 0x0C (Chdir?) - unbound, stops");
    ps2host::Override(0x002BCBF0u, Mc2Unbound<0x002BCBF0u>, "libmc2 command 0x0D (ChgAttr?) - unbound, stops");
    ps2host::Override(0x002BCE90u, Mc2Unbound<0x002BCE90u>, "libmc2 command 0x0F (GetEntSpace?) - unbound, stops");
    ps2host::Override(0x002BE370u, Mc2Unbound<0x002BE370u>, "libmc2 command 0x10 (raw read?) - unbound, stops");
    ps2host::Override(0x002BE528u, Mc2Unbound<0x002BE528u>, "libmc2 command 0x11 (raw write?) - unbound, stops");

    ps2host::Override(0x002CFC08u, InterruptsDisabled, "libkernel: Status.IE clear? (mfc0 reads 0 in translation)");
    ps2host::Override(0x002D4718u, DisableIntr, "libkernel DisableIntr: EIE from the host's di/ei state");
    ps2host::Override(0x002D4768u, EnableIntr, "libkernel EnableIntr: EIE from the host's di/ei state");
    ps2host::Override(0x002D4D08u, KernelStore, "libkernel kernel-mode store (sw a1,(a0) + eret): one word stored");
    ps2host::Override(0x002D4D78u, SetTimer2Count, "libkernel Timer 2 COUNT store via 0x2D4D08 (eret)");
    ps2host::Override(0x002D4D88u, SetTimer2Mode, "libkernel Timer 2 MODE store via 0x2D4D08 (eret)");
    ps2host::Override(0x002D4D98u, SetTimer2Comp, "libkernel Timer 2 COMP store via 0x2D4D08 (eret)");
}
