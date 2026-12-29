#pragma once

#include "CoreMinimal.h"
#include "Runes/CompoundGeometry.h"

class AActor;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class UWorld;

// TERRALAB-VISUAL-TREE-1B: Blender-authored leaf-rosette cluster rendered as
// a visual-only child of an intact procedural tree. The physical compound
// (13 parts, 50-vertex hulls, mass, slices) is never modified. If the imported
// asset or material is missing, or ST.Tree1B.CrownOverlay=0, TryAttach returns
// nullptr and the caller keeps the TREE-1 folded-lobe crown visible (fallback).
namespace TreeCanopyOverlay
{
    GAME_API UStaticMeshComponent* TryAttach(UWorld* World, AActor* Tree,
        UProceduralMeshComponent* TreeMesh, const CompoundGeometry::FCompound& WorldParts);

    GAME_API bool IsEnabled();
}
