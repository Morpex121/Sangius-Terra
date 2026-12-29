#pragma once

#include "CoreMinimal.h"

namespace MaterialLabAssets
{
	// LAB-PERF: Nanite high-poly tree is VISUAL only; the fracture carrier is the
	// engine Cylinder trunk built by the fixture (SM_Tree_Fracture retired: 27k shards).
	inline constexpr const TCHAR* TreeMeshPath = TEXT("/Game/HighPoly_Tree_Model/Meshes/SM_HP_Tree.SM_HP_Tree");
	inline constexpr const TCHAR* StoneMeshPath = TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01");
	// METAL: no ingot/ore/metal/anvil mesh in the five surveyed packs (2026-11-30); metals stay cube + catalog MI.
}