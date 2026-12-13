// objmarks.h - QUEST OBJECTIVE MARKERS AT DEPTH: each marker the game's Hud3dObjective places on the flat HUD (the quest objective
// icon) is shown as a quad IN THE SCENE at the objective's own world point, facing the head, at a constant apparent size - bright where
// nothing is in front, dim where something is (a second quad with its own behind-only depth state). The flat marker of an element is
// hidden only while our quads show that same element. It shows when the game shows it (Survivor Sense's 11 s), for 11 s when a new
// objective registers, and all the time while ui_objmark_always is on. Spec docs/superpowers/specs/2026-12-10-quest-objective-markers-
// at-depth-design.md; trace docs/traces/20261210_1600_objective_markers_at_depth.md; static record ENGINE_ARCHITECTURE "THE QUEST
// OBJECTIVE MARKER - Hud3dObjective". Data: DW/Data/dlvr_objmarks_PC.rpack + DW/Data/optimized_DLC27_dx11.mp (tools/objmark_compose.py).
// BETA only.
#pragma once

namespace dlvr {

// The marker itself has NO switch (D-442's precedent).
// [DEP: ui_objmark_always] declared and documented in objmarks.cpp.
extern bool ObjMarkAlways;
// [DEP: ui_objmark_size] declared and documented in objmarks.cpp.
extern float ObjMarkSizeDeg;

// Game thread, from LidHandTick right after ThrowMarksTick. The first call resolves the exports, loads our pack and installs the three
// detours (gamedll +500F80 / +556580 / +76EF50, each once, all or none checked first). Then per tick: publishes the player's level for
// the location hook, holds the component's timer (objmarks_logic.h HoldTimer), reads the elements the HUD hook published, keeps up to
// 8 quad pairs per level (the prompt's ModelObject recipe), places each pair at its element's world point. COST: one LocalPlayer +
// GetLevel, one guarded timer read (and a write only when it raises it), one seq read, per shown marker two SetWorldXform;
// ReplaceMaterial on an icon change; EnableRendering on show / hide; CreateObject at most 16 per level.
void ObjMarksTick();

}  // namespace dlvr
