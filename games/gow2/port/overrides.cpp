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
#include "ps2host/run.h"
#include "ps2host/settings.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

void F_00191978(lifted::Context& c);   // the movie loop's "finished?" (lifted)
void F_00190CF8(lifted::Context& c);   // the movie's "skippable" flag 0x2D7B24 = a0 (lifted)
void F_002A78D0(lifted::Context& c);   // the 989snd command queue (lifted)
void F_0025BBA8(lifted::Context& c);   // the boot screens' state machine (lifted)
void F_0026E858(lifted::Context& c);   // a save's screen bits -> BootUp_WideScreen / BootUp_ProgressiveScan (lifted)
void F_00146388(lifted::Context& c);   // the game's main routine, called once from the entry (lifted)
void F_002A8930(lifted::Context& c);   // the movie player's vertical-blank handlers (lifted)
void F_002A8A58(lifted::Context& c);
void F_001EF7D0(lifted::Context& c);   // SetLanguage(id) (lifted)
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

namespace {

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

// The frame's end (M5, 2026-11-26). 0x186C00 = 0x18AB28(); 0x14D800(); 0x25ED38(); the frame clock (Timer0
// against its last value 0x2FCCF8, overflows counted in the u64 at 0x336920, the time stamp into 0x2D7A74); then
//   while (*(u32*)0x2D7A94 == 1) for (n = 20000; n; --n);
// - the wait for the previous picture's end (the timing core 0x189ED8, in its interrupt, stores 2 at 0x18A094) -
// then 0x186B30(50 / fps) and 0x186A40() (the next picture: the flag 1 again). On the PS2 the EE idles in the wait;
// here it spun a whole core: 42 % of the EE thread in the first fight (build/m5_sample_ee.log, real time).
// As an engine idle loop it stalled (it slept after every 256 counts of the inner delay; the flag looked at once
// in 20000 counts: ~1.3 s), so here the function as it is, with the wait asleep until the next interrupt
// (ps2host::SleepUntilNextInterrupt) for as long as the flag is 1. The same words written in the same order.
void FrameEnd(lifted::Context& c) {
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
// needs. With the setting the flag is always 1. A test/debug switch, no player feature (the game has its own skip).
void SetMovieSkippable(lifted::Context& c) {
    if (ps2host::SettingOn("movie_skip_anytime")) c.r[4] = 1;
    F_00190CF8(c);
}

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
    {0x42700000, 0x42F00000, "0x1FB214 lui 50.0"}, {0x42700000, 0x42F00000, "0x21B084 lui 50.0"},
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

}  // namespace

namespace gow2 {
// A movie plays: its vertical-blank handler ran within the last 0.2 s of guest time (the movies are 4:3 PSS).
bool MoviePlaying() {
    const unsigned long long last = g_movie_blank_ns.load();
    return last != 0 && ps2host::LastVblankNs() - last < 200000000ull;
}
}  // namespace gow2

void RegisterGameOverrides() {
    // The game's own IOP modules (989 Studios' sound library and SCEA Santa Monica's streamer, from cdrom0:\) run
    // compiled ahead of time (ioprecomp, game.json iop_modules): their protocols are the game's. M1 bring-up
    // 2026-11-24: with "loads succeed and run nothing" the EE bound servers 0x80000592/0x80000593 and called them
    // ~446,000 times in 40 s (frame 2400) with no answer - 0 IOP instructions run.
    ps2host::iop::RunModule("989NOMID.IRX");
    ps2host::iop::RunModule("SMPD.IRX");

    ps2host::Override(0x00190CF8u, SetMovieSkippable, "movie skippable flag - movie_skip_anytime=1 sets it always (debugging)");
    ps2host::Override(0x00191978u, MovieFinished, "movie finished? - skip_movies=1 ends each movie in its playback loop (test runs)");
    ps2host::Override(0x0017F370u, LoaderWaitStep, "the loader's wait-loop body - the IOP runs beside it (real time)");
    ps2host::Override(0x00189ED8u, TimingCore, "timing core: the original, then the PART2 read check (log_disc_reads)");
    ps2host::Override(0x0016C498u, BloodDraw, "a drawing routine: BLOOD STAYS keeps the floor's blood marks (blood_stays)");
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
