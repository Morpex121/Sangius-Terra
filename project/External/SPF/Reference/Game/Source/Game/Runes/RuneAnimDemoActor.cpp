// P5c — minimal animation demo implementation. See RuneAnimDemoActor.h for
// the design rationale. Only existing project assets are loaded (read-only);
// the montage is a transient engine object; nothing is written to disk; no
// existing project file is modified.

#include "RuneAnimDemoActor.h"

#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/Class.h"

ARuneAnimDemoActor::ARuneAnimDemoActor()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComponent = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DemoMesh"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
}

UAnimInstance* ARuneAnimDemoActor::GetAnimInstance() const
{
	return MeshComponent ? MeshComponent->GetAnimInstance() : nullptr;
}

bool ARuneAnimDemoActor::SetupExistingAssets()
{
	// ---- Mesh: existing project skeletal mesh, read-only load ------------
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, MeshPath);
	if (!Mesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5c] %s: failed to load mesh %s"),
			*GetName(), MeshPath);
		return false;
	}

	// ---- Anim instance: ABP_Unarmed generated class, applied at runtime ---
	// UAnimBlueprint holds the generated class; ApplyToComponent /
	// SetAnimInstanceClass + InitAnim makes the anim node graph live.
	UAnimBlueprint* AnimBlueprint = LoadObject<UAnimBlueprint>(nullptr, AnimBlueprintPath);
	if (!AnimBlueprint || !AnimBlueprint->GeneratedClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5c] %s: failed to load anim blueprint %s"),
			*GetName(), AnimBlueprintPath);
		return false;
	}

	MeshComponent->SetSkeletalMesh(Mesh);
	MeshComponent->SetAnimInstanceClass(AnimBlueprint->GeneratedClass);
	// SetSkeletalMesh already calls InitAnim; force it anyway so the anim
	// instance is guaranteed initialized before any montage call (the engine
	// chain USkeletalMeshComponent::SetAnimInstanceClass -> InitAnim(true)
	// is synchronous per SkeletalMeshComponent.cpp:3704).
	MeshComponent->InitAnim(true);
	UE_LOG(LogTemp, Warning, TEXT("[P5c] ASSETS: %s mesh=%s animInstance=%s"),
		*GetName(), *Mesh->GetName(),
		*GetNameSafe(MeshComponent->GetAnimInstance()));
	return MeshComponent->GetAnimInstance() != nullptr;
}

bool ARuneAnimDemoActor::SetupCastMontage()
{
	if (CastMontage)
	{
		return true; // idempotent
	}

	AttackAnim = LoadObject<UAnimSequence>(nullptr, AttackAnimPath);
	if (!AttackAnim)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5c] %s: failed to load anim %s"),
			*GetName(), AttackAnimPath);
		return false;
	}

	// Engine helper (AnimMontage.cpp: CreateSlotAnimationAsDynamicMontage_
	// WithBlendSettings): builds a transient montage with one slot track
	// (SlotName) referencing the animation, one "Default" composite section
	// at 0, correct SequenceLength, and the given blend settings. This is
	// exactly the runtime-montage path the engine itself uses for
	// PlaySlotAnimationAsDynamicMontage.
	CastMontage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(
		AttackAnim, SlotName,
		/*BlendInTime*/ 0.1f, /*BlendOutTime*/ 0.15f,
		/*PlayRate*/ 1.0f, /*LoopCount*/ 1, /*BlendOutTriggerTime*/ -1.0f);
	if (!CastMontage)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5c] %s: dynamic montage creation failed"), *GetName());
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[P5c] MONTAGE: %s length=%.3f slot=%s anim=%s"),
		*CastMontage->GetName(), CastMontage->GetPlayLength(),
		SlotName, *AttackAnim->GetName());
	return CastMontage->GetPlayLength() > 0.0f;
}

float ARuneAnimDemoActor::PlayCastMontage()
{
	UAnimInstance* AnimInst = GetAnimInstance();
	if (!AnimInst || !CastMontage)
	{
		UE_LOG(LogTemp, Warning, TEXT("[P5c] %s: play refused (no anim instance or montage)"), *GetName());
		return 0.0f;
	}

	// Montage_Play -> Montage_PlayInternal (synchronous: FAnimMontageInstance
	// created, initialized, played and registered in ActiveMontagesMap inside
	// the call; returns MontageLength or 0 on failure — see AnimInstance.cpp
	// :2758). Gates the engine checks: GetPlayLength()>0, HasValidSlotSetup
	// (single track: always valid), and skeleton match (both are the
	// mannequin skeleton here).
	const float Length = AnimInst->Montage_Play(CastMontage, 1.0f);
	UE_LOG(LogTemp, Warning, TEXT("[P5c] PLAY: %s returned length=%.3f active=%d"),
		*GetName(), Length, AnimInst->Montage_IsActive(CastMontage) ? 1 : 0);
	return Length;
}

ARuneAnimDemoActor* ARuneAnimDemoActor::SpawnAnimDemo(UWorld* World, const FVector& Location)
{
	if (!World)
	{
		return nullptr;
	}

	// Deferred spawn so SetupExistingAssets runs before FinishSpawning: the
	// mesh and anim instance class are final when InitAnim runs (no
	// double-init of the anim graph).
	ARuneAnimDemoActor* Demo = World->SpawnActorDeferred<ARuneAnimDemoActor>(
		ARuneAnimDemoActor::StaticClass(),
		FTransform(FRotator::ZeroRotator, Location), nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Demo)
	{
		return nullptr;
	}
	if (!Demo->SetupExistingAssets() || !Demo->SetupCastMontage())
	{
		Demo->Destroy();
		return nullptr;
	}
	Demo->FinishSpawning(FTransform(FRotator::ZeroRotator, Location));
	UE_LOG(LogTemp, Warning, TEXT("[P5c] SPAWN: %s at %s"),
		*Demo->GetName(), *Location.ToCompactString());
	return Demo;
}

ARuneAnimDemoActor* ARuneAnimDemoActor::PlayDemoCast(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->GetPawn())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[P5c] Rune.AnimDemo.Cast: no player pawn in world %s"), *GetNameSafe(World));
		return nullptr;
	}

	// In front of the player, facing them (they see the punch come at them).
	const APawn* Pawn = PC->GetPawn();
	const FVector Forward = Pawn->GetActorForwardVector().GetSafeNormal();
	const FVector Location = Pawn->GetActorLocation() + Forward * 350.0f;

	ARuneAnimDemoActor* Demo = SpawnAnimDemo(World, Location);
	if (!Demo)
	{
		return nullptr;
	}
	Demo->SetActorRotation((-Forward).Rotation());
	Demo->PlayCastMontage();
	return Demo;
}

// Console command: rune cast-animation demo for the PIE/user test.
//   Rune.AnimDemo.Cast
// (Same UE 5.8 pattern as Rune.VoxelDemo.Spawn: FAutoConsoleCommand with an
// FConsoleCommandWithArgsDelegate lambda.)
static FAutoConsoleCommand GRuneAnimDemoCastCmd(
	TEXT("Rune.AnimDemo.Cast"),
	TEXT("Spawns a mannequin in front of the player and plays the cast attack montage."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UWorld* GameWorld = nullptr;
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (World && World->IsGameWorld() && World->GetFirstPlayerController())
				{
					GameWorld = World;
					break;
				}
			}
		}
		if (!GameWorld)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[P5c] Rune.AnimDemo.Cast: no game world with a player"));
			return;
		}
		ARuneAnimDemoActor::PlayDemoCast(GameWorld);
	}));
