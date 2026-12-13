// vismarks.h - ENEMY VISIBILITY MARKERS AT DEPTH: each marker the game's HudPursuitIndicator places on the flat HUD for an enemy that
// is noticing the player (a HudPursuitMarker: the filling ring, the skull, the viral icon) is shown as a quad IN THE SCENE at the game's
// own point above the enemy, facing the head, at a constant apparent size - bright where nothing is in front, dim where something is
// (a second quad with its own behind-only depth state). Its ring fill, skull colour, spotted state and viral version follow what the
// game just decided for it. A marker the game clamps to the edge of its circle (its arrow on) is LEFT to the game (Jay: "Games flat
// edge marker"). The flat marker is hidden only while our quads show that same marker. Spec docs/superpowers/specs/2026-12-10-enemy-
// visibility-markers-at-depth-design.md; trace docs/traces/20261210_1820_enemy_visibility_markers_at_depth.md; static record
// ENGINE_ARCHITECTURE "THE ENEMY VISIBILITY MARKER". Data: DW/Data/dlvr_vismarks_PC.rpack + DW/Data/optimized_DLC26_dx11.mp
// (tools/vismark_compose.py). BETA only.
#pragma once

namespace dlvr {

// The marker itself has NO switch (D-442's precedent).
// [DEP: ui_vismark_size] declared and documented in vismarks.cpp.
extern float VisMarkSizeDeg;

// Game thread, from LidHandTick right after ObjMarksTick. The first call resolves the exports, loads our pack and installs the one
// detour (gamedll +590A80, prologue compared first). Then per tick: reads the markers the hook published, keeps up to 5 quad pairs per
// level (the prompt's ModelObject recipe), picks one baked image per pair (vismarks_logic.h PickImage), places each pair at its marker's
// world point. COST: one LocalPlayer + GetLevel, one seq read of 10 records, per shown marker two SetWorldXform; ReplaceMaterial only
// when a pair's image changes (ring frame / colour / state); EnableRendering on show / hide; CreateObject at most 10 per level.
void VisMarksTick();

}  // namespace dlvr
