// GoW II's GPU pipeline keys (P1 2026-12-12, P agreed): the union of the gpu_pipelines.txt lists his play folders kept
// (build\play_* from 2026-12-06 on, after the key's bit 29 kAlphaByPass of engine 545c27d; 39 keys, the whole shader's
// 00000000 / 00002000 / 00004000 / 00008000 / 20000000 among them). Handed to ps2host::SetGpuPipelineHints as the
// overrides register: a FRESH INSTALL (a cold driver cache and no list of its own yet) has the workers make them from
// the start, the whole shader's first, instead of the GS thread making each at its first draw (up to seconds each,
// cold; P 12-11: the uber 15.8 s, the others ~0.9 s). A player's own gpu_pipelines.txt comes first; known keys are made
// once. Keys as kept with dynamic blending (VK_EXT_extended_dynamic_state3, blend bits 0-12 zero); without it they
// still name the plain pipelines of each kind. To refresh: the union of newer play folders' lists, sorted.
constexpr u32 kPipelineHints[] = {
    0x00000000u, 0x00002000u, 0x00004000u, 0x00008000u, 0x03BE2000u, 0x03BE4000u, 0x03FE2000u, 0x03FE4000u,
    0x0E960000u, 0x0EA60000u, 0x0EB20000u, 0x0EB60000u, 0x0EE60000u, 0x0EF20000u, 0x0EF60000u, 0x0F860000u,
    0x0F8E0000u, 0x0F960000u, 0x0FA60000u, 0x0FB20000u, 0x0FB60000u, 0x0FD60000u, 0x0FD68000u, 0x0FE60000u,
    0x0FEE0000u, 0x0FF20000u, 0x0FF40000u, 0x0FF60000u, 0x0FF68000u, 0x0FFE0000u, 0x0FFF0000u, 0x0FFF8000u,
    0x20000000u, 0x2FA60000u, 0x2FB20000u, 0x2FB60000u, 0x2FE60000u, 0x2FF20000u, 0x2FF60000u,
};
