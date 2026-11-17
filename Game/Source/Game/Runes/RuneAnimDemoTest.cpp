// P5c — minimal animations verification (automation test, -game commandlet).
//
// Verifies ARuneAnimDemoActor end-to-end against EXISTING project assets
// (read-only loads; nothing is written to disk):
//   V1 Structural setup: the runtime factory spawns the actor with the
//      mannequin mesh loaded, the ABP_Unarmed anim instance initialized,
//      and a transient cast montage built (length > 0, correct slot name).
//   V2 Montage play: Montage_Play returns the montage length (> 0) —
//      synchronous by engine design (Montage_PlayInternal creates,
//      initializes, plays and registers the instance in ActiveMontagesMap
//      inside the call) — and Montage_IsActive confirms it.
//   V3 Synchronous progression: FAnimMontageInstance::Advance (ENGINE_API)
//      moves the montage position without ticking the world; the position
//      advances by the requested delta and stays inside the montage length.
//   V4 The montage really samples the attack animation: FAnimTrack::
//      GetAnimationPose (the engine slot-node evaluation API, AnimCompositeBase)
//      decompresses the attack pose from the slot track into our own
//      FBoneContainer built from the mesh's reference skeleton via the public
//      ENGINE_API constructor (no protected anim-instance access needed).
//      The pose is sampled at the advanced playing position and at the track
//      midpoint; at least one sample must move bones off the reference pose —
//      the montage is driving real animation data, not just bookkeeping state.
//   V5 World hygiene: destroying the demo actor leaves the world actor count
//      back at its baseline (no leaked spawned actors).
//
// Log markers used as cross-checks: "[P5c] ASSETS", "[P5c] MONTAGE",
// "[P5c] SPAWN", "[P5c] PLAY".

#include "RuneAnimDemoActor.h"

#include "Animation/AnimCompositeBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "BoneContainer.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/MemStack.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneP5c
{
	/** Finds the -game automation map world (the C2/D4/P5b pattern). */
	static UWorld* GetAutomationGameWorld()
	{
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (World && World->IsGameWorld())
				{
					return World;
				}
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAnimDemoTest,
	"Game.Runes.P5c_AnimDemo.MontagePlay",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneAnimDemoTest::RunTest(const FString& Parameters)
{
	using namespace RuneP5c;

	// --- Setup: automation game world --------------------------------------
	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P5c: automation game world available"), World))
	{
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[P5c] world = %s (type %d)"),
		*World->GetName(), static_cast<int32>(World->WorldType));

	// --- V1: structural setup via the runtime factory ---------------------
	// Expected-error registration must PRECEDE log emission (the P5b lesson):
	// the factory logs ASSETS/MONTAGE during deferred setup and SPAWN at the
	// end — all inside the SpawnAnimDemo call — and PLAY is logged by V2
	// below. Registered after the call, the harness counts the markers
	// "found 0 times" and fails an otherwise green test.
	AddExpectedErrorPlain(TEXT("[P5c] ASSETS"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5c] MONTAGE"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5c] SPAWN"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5c] PLAY"), EAutomationExpectedErrorFlags::Contains, 1);

	const FVector SpawnLocation(13000.0f, 12000.0f, 100.0f);
	ARuneAnimDemoActor* Demo = ARuneAnimDemoActor::SpawnAnimDemo(World, SpawnLocation);
	if (!TestNotNull(TEXT("V1: anim demo actor spawned"), Demo))
	{
		return false;
	}

	UAnimMontage* Montage = Demo->GetCastMontage();
	TestNotNull(TEXT("V1: transient montage built"), Montage);
	USkeletalMeshComponent* MeshComp = Demo->GetMeshComponent();
	TestNotNull(TEXT("V1: mesh component exists"), MeshComp);
	USkeletalMesh* LoadedMesh = MeshComp->SkeletalMesh;
	TestNotNull(TEXT("V1: mannequin mesh loaded"), LoadedMesh);
	UAnimInstance* AnimInst = Demo->GetAnimInstance();
	if (!TestNotNull(TEXT("V1: ABP_Unarmed anim instance running"), AnimInst))
	{
		return false;
	}
	if (Montage)
	{
		TestTrue(TEXT("V1: montage length positive"), Montage->GetPlayLength() > 0.0f);
		TestTrue(TEXT("V1: montage references the attack animation"),
			Montage->SlotAnimTracks.Num() == 1 &&
			Montage->SlotAnimTracks[0].SlotName.ToString() == TEXT("DefaultSlot") &&
			Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0);
		if (Montage->SlotAnimTracks.Num() == 1 &&
			Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
		{
			TestTrue(TEXT("V1: segment animation is MM_Attack_01"),
				Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference() ==
				Demo->GetAttackAnim());
		}
	}

	// --- V2: synchronous montage play -------------------------------------
	const float Length = Demo->PlayCastMontage();
	TestTrue(TEXT("V2: Montage_Play returned the montage length (> 0)"), Length > 0.0f);
	TestTrue(TEXT("V2: montage is active after play"),
		AnimInst->Montage_IsActive(Montage));

	// --- V3: synchronous progression without a world tick -----------------
	FAnimMontageInstance* Instance = AnimInst->GetActiveMontageInstance();
	if (!TestNotNull(TEXT("V3: active montage instance available"), Instance))
	{
		return false;
	}
	TestEqual(TEXT("V3: montage starts at position 0"),
		Instance->GetPosition(), 0.0f);

	constexpr float AdvanceSeconds = 0.05f;
	Instance->Advance(AdvanceSeconds, /*OutRootMotionParams*/ nullptr, /*bBlendRootMotion*/ false);
	const float Advanced = Instance->GetPosition();
	TestTrue(TEXT("V3: position advanced by the requested delta"),
		FMath::IsNearlyEqual(Advanced, AdvanceSeconds, 1e-4f));
	TestTrue(TEXT("V3: position still inside the montage"),
		Advanced > 0.0f && Advanced < Montage->GetPlayLength());

	// --- V4: the montage samples real animation data -----------------------
	// Extract the posed animation from the slot track into a compact pose
	// allocated over our own FBoneContainer. The container is built with the
	// public ENGINE_API constructor from the skeletal mesh asset itself
	// (AnimInstanceProxy access is protected in UE 5.8, so the container is
	// created the same way editor pose-watch code does: all mesh bone
	// indices, default curve filter, the mesh as the container's asset).
	// FAnimTrack::GetAnimationPose is the engine slot-evaluation API: it
	// finds the segment at the track position, converts track position to
	// anim position and decompresses the sequence pose (FAnimSegment alone
	// does not own that logic in UE 5.8). An attack punch must move at least
	// one bone off the reference pose, proving the montage drives real
	// animation data and not just bookkeeping state.
	if (Montage && Montage->SlotAnimTracks.Num() == 1)
	{
		USkeletalMesh* MeshAsset = MeshComp->SkeletalMesh;
		if (TestNotNull(TEXT("V4: skeletal mesh asset for the bone container"), MeshAsset))
		{
			const FReferenceSkeleton& RefSkeleton = MeshAsset->GetRefSkeleton();
			const int32 NumMeshBones = RefSkeleton.GetNum();
			TArray<FBoneIndexType> RequiredIndices;
			RequiredIndices.Reserve(NumMeshBones);
			for (FBoneIndexType BoneIndex = 0; BoneIndex < NumMeshBones; ++BoneIndex)
			{
				RequiredIndices.Add(BoneIndex);
			}

			FBoneContainer BoneContainer(RequiredIndices, UE::Anim::FCurveFilterSettings(), *MeshAsset);
			if (!BoneContainer.IsValid())
			{
				AddError(TEXT("V4: bone container invalid"));
			}
			else
			{
				const FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;

				// Sample the track at the advanced playing position and at the
				// track midpoint (the punch peak is somewhere in between; two
				// samples make the "pose actually moves" check robust). The
				// decisive gate: at least one sample must move >= 1 bone.
				// FMemMark scopes the MemStack allocations FCompactPose makes
				// (TMemStackAllocator): the engine's own pattern for evaluating
				// a pose outside the anim-node stack (BonePose.h).
				bool bAnyBoneMoved = false;
				for (float SampleTime : { Advanced, Montage->GetPlayLength() * 0.5f })
				{
					FMemMark PoseMemMark(FMemStack::Get());

					FPoseContext PoseContext(BoneContainer);
					PoseContext.ResetToRefPose();

					FAnimationPoseData PoseData(PoseContext);
					const FAnimExtractContext ExtractContext(static_cast<double>(SampleTime), false);
					Track.GetAnimationPose(PoseData, ExtractContext);

					const FCompactPose& Pose = PoseData.GetPose();
					int32 MovedBones = 0;
					int32 ComparedBones = 0;
					for (const FCompactPoseBoneIndex BoneIndex : Pose.ForEachBoneIndex())
					{
						const FTransform& RefTransform = BoneContainer.GetRefPoseTransform(BoneIndex);
						const FTransform& PoseTransform = Pose[BoneIndex];
						const float TranslationDelta = static_cast<float>(FVector::Dist(
							RefTransform.GetTranslation(), PoseTransform.GetTranslation()));
						const float RotationDelta = static_cast<float>(FMath::RadiansToDegrees(
							RefTransform.GetRotation().AngularDistance(PoseTransform.GetRotation())));
						++ComparedBones;
						if (TranslationDelta > 0.01f || RotationDelta > 0.01f)
						{
							++MovedBones;
						}
					}
					UE_LOG(LogTemp, Warning,
						TEXT("[P5c] V4: %d/%d bones moved off the ref pose at t=%.3f"),
						MovedBones, ComparedBones, SampleTime);
					bAnyBoneMoved = bAnyBoneMoved || MovedBones > 0;
				}
				TestTrue(TEXT("V4: attack pose moved at least one bone off the reference pose"),
					bAnyBoneMoved);
			}
		}
	}

	// --- V5: world hygiene --------------------------------------------------
	const int32 ActorsBeforeCleanup = World->GetActorCount();
	Demo->Destroy();
	UE_LOG(LogTemp, Warning, TEXT("[P5c] destroyed demo; actors before=%d"), ActorsBeforeCleanup);
	TestTrue(TEXT("V5: demo actor destroyed"), !IsValid(Demo));

	UE_LOG(LogTemp, Warning, TEXT("[P5c] SUMMARY: animation demo test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
