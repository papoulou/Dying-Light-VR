// throwmarks.h - MULTITHROW MARKS AT DEPTH: each mark the game's Multithrow skill puts on an enemy (HudThrowTargetIndicator, a pool of
// 5 coop_marker arrows on the flat HUD) is shown as a quad IN THE SCENE at that enemy, facing the head, hidden by walls; the flat arrow
// of a slot is hidden only while our quad shows that same enemy. Spec docs/superpowers/specs/2026-12-10-multithrow-marks-at-depth-
// design.md; trace docs/traces/20261210_1400_throw_marks_at_depth.md; static record ENGINE_ARCHITECTURE "THE MARKS ON SCREEN".
// Data: DW/Data/dlvr_marks_PC.rpack + DW/Data/optimized_DLC28_dx11.mp (tools/mark_compose.py). BETA only.
#pragma once

namespace dlvr {

// No switch: always on (Jay 2026-12-10, "just bake it"; trace 20261210_1440).
// [DEP: ui_throwmark_size] declared and documented in throwmarks.cpp.
extern float ThrowMarkSizeDeg;

// Game thread, from LidHandTick right after PromptQuadTick. The first call resolves the exports, loads our pack and installs the
// +5AFD10 detour (each once);
// then per tick reads the marks the hook published, keeps up to 5 quads per level (the prompt's ModelObject recipe), swaps white / red
// on the game's blink, places each at its enemy. COST: one seq read per tick; per shown mark one SetWorldXform; ReplaceMaterial on a
// blink edge; EnableRendering on show / hide; CreateObject at most 5 per level.
void ThrowMarksTick();

}  // namespace dlvr
