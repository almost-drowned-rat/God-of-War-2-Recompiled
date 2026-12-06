// RECOMP OPTIONS inside God of War II's own OPTIONS screen (M4; the maintainer's decision 2026-11-26: the Widescreen
// line becomes "Recomp Options", the game's widescreen moves into DISPLAY > ASPECT RATIO).
#pragma once

namespace lifted {
struct Context;
}

namespace gow2 {

// The hooks (the menu movie's set-variable call) - from RegisterGameOverrides.
void RegisterOptionsPage();
// Once a picture (the timing core, its context): our page's input and drawing while it is open.
void OptionsPageFrame(lifted::Context& c);
// The LANGUAGE line's choice as the game's language id (1 French, 2 German, 3 Italian, 6 Russian, 7 Spanish,
// 8 English), 0 when none is set (the console's language then, the game's own boot mapping).
int GameLanguageId();
// The settings as this run starts - LANGUAGE noted (its "at the next start" note while it differs), BETTER SHADOWS
// applied - from the game's main routine: at registration the --setting values are not in yet.
void TakeSettingsAtStart();
// A menu movie has set a variable (its scripts run = it is on screen): the boot's black part is over (FAST BOOT).
bool MenuMovieSeen();

}  // namespace gow2
