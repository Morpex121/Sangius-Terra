// P5c — MINIMAL ANIMATIONS DEMO (runtime C++, existing assets only).
//
// Design intent (Plane.txt "Магия в бою": cast = short animation): playing a
// cast-flavored montage on the project mannequin from pure runtime code.
// Project constraints (parent directive 2026-09-24): no new project assets,
// no editor work — so this demo ONLY loads existing, already-cooked project
// content read-only and drives it with engine APIs:
//
//   * Mesh:    /Game/Characters/Mannequins/Meshes/SKM_Manny_Simple (skeletal)
//   * AnimBP:  /Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed (generated
//              class applied at runtime via SetAnimInstanceClass)
//   * Anim:    /Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01
//   * Montage: transient, built at runtime by the ENGINE helper
//              UAnimMontage::CreateSlotAnimationAsDynamicMontage (slot
//              "DefaultSlot" — the slot name baked into ABP_Unarmed). The
//              montage is a NewObject<>() transient: nothing is written to
//              disk and no project asset is touched.
//
// Honesty note (survey VOXELS_ANIM_SURVEY.md): the project has NO sword
// animations — MM_Attack_01 is an unarmed punch. This demo is the closest
// existing-asset stand-in for the "cast impulse/attack" animation slot, not a
// sword-fight animation.
//
// Verification contract (no world tick required, per engine source evidence):
//   * Montage_Play returns the montage length (> 0) synchronously —
//     UAnimInstance::Montage_PlayInternal (UE 5.8 AnimInstance.cpp:2758)
//     creates the FAnimMontageInstance, Initialize() + Play() + SetPosition()
//     and adds it to ActiveMontagesMap in the same call.
//   * FAnimMontageInstance::Advance(dt) (ENGINE_API, AnimMontage.h:589)
//     moves the montage position synchronously, so a test can verify
//     progression without ticking the world.
//   * FAnimSegment::GetAnimationPose extracts the posed animation at the
//     current montage position, proving the montage actually samples the
//     attack animation (not just bookkeeping).
//
// No existing file is modified; no assets are written. Verified by
// Game.Runes.P5c_AnimDemo.MontagePlay.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RuneAnimDemoActor.generated.h"

class UAnimMontage;
class UAnimSequence;
class UAnimInstance;
class USkeletalMeshComponent;
class USkeletalMesh;

/** Runtime animation demo: mannequin + ABP_Unarmed + transient dynamic attack
 * montage, all wired from code against existing read-only project assets. */
UCLASS(Blueprintable)
class GAME_API ARuneAnimDemoActor : public AActor
{
	GENERATED_BODY()

public:
	ARuneAnimDemoActor();

	// ---- Asset path constants (existing project content, read-only) ----
	static constexpr const TCHAR* MeshPath =
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	static constexpr const TCHAR* AnimBlueprintPath =
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed");
	static constexpr const TCHAR* AttackAnimPath =
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01");
	/** Slot baked into ABP_Unarmed (confirmed by binary name-table scan). */
	static constexpr const TCHAR* SlotName = TEXT("DefaultSlot");

	// ---- Accessors for verification ----

	/** The transient dynamic montage built by SetupCastMontage (null before). */
	UFUNCTION(BlueprintPure, Category = "Runes|AnimDemo")
	UAnimMontage* GetCastMontage() const { return CastMontage; }

	/** The skeletal mesh component driving the mannequin. */
	UFUNCTION(BlueprintPure, Category = "Runes|AnimDemo")
	USkeletalMeshComponent* GetMeshComponent() const { return MeshComponent; }

	/** The anim instance (ABP_Unarmed generated class) driving the mesh. */
	UAnimInstance* GetAnimInstance() const;

	/** The cached attack animation (read-only project asset). */
	UFUNCTION(BlueprintPure, Category = "Runes|AnimDemo")
	UAnimSequence* GetAttackAnim() const { return AttackAnim; }

	// ---- Construction / setup (runtime factory contract) ----

	/** Loads SKM_Manny_Simple onto the mesh component and applies the
	 * ABP_Unarmed anim instance class. Call after construction (the deferred
	 * factory does it before FinishSpawning so InitAnim runs once, with the
	 * final mesh). Returns false when an asset failed to load. */
	bool SetupExistingAssets();

	/** Builds the transient cast montage (engine dynamic-montage helper) from
	 * MM_Attack_01 and stores it. Returns false when the animation failed to
	 * load. Idempotent: a second call keeps the first montage. */
	bool SetupCastMontage();

	/** Plays the cast montage (Montage_Play). Returns the value of
	 * Montage_Play: the montage length in seconds when the play started,
	 * 0.0 when it failed (wrong skeleton / zero length / invalid setup). */
	float PlayCastMontage();

	/** Runtime factory: spawns one anim demo actor in World at Location with
	 * existing assets wired (mesh + anim instance + montage, not yet played). */
	static ARuneAnimDemoActor* SpawnAnimDemo(UWorld* World, const FVector& Location);

	/** Console command entry (Rune.AnimDemo.Cast): spawns one demo mannequin
	 * in front of the first player pawn and plays the cast montage on it.
	 * Returns the spawned actor (null when the world/pawn is missing). */
	static ARuneAnimDemoActor* PlayDemoCast(UWorld* World);

private:
	/** The mannequin skeletal mesh. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|AnimDemo")
	TObjectPtr<USkeletalMeshComponent> MeshComponent;

	/** Transient dynamic montage (never saved; engine NewObject). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> CastMontage;

	/** Cached attack animation (read-only project asset). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AttackAnim;
};
