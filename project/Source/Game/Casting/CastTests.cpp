#include "Misc/AutomationTest.h"

#include "CastRequest.h"
#include "NPCCastRequest.h"
#include "PlayerCastRequest.h"
#include "CastSnapshot.h"
#include "ReplayProtection.h"
#include "TargetResolution.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastRequestBaseTest, "Game.Casting.CastRequestBase", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastRequestBaseTest::RunTest(const FString&)
{
	AActor* Caster = NewObject<AActor>();
	FPlayerCastRequest Player(Caster, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), ETargetMode::SELF, FVector::ZeroVector, 10.0f);
	FNPCCastRequest NPC(Caster, ETargetMode::DIRECTION, 2u, 20.0f);
	FCastRequest* Base = &Player;
	TestTrue(TEXT("Player request is polymorphic"), Base->IsPlayerCast());
	Base = &NPC;
	TestTrue(TEXT("NPC request is polymorphic"), Base->IsNPCCast());
	TestTrue(TEXT("Each request has a valid UUID"), Player.GetCastId().IsValid() && NPC.GetCastId().IsValid());
	TestTrue(TEXT("Each request has a unique UUID"), Player.GetCastId() != NPC.GetCastId());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastTargetModesTest, "Game.Casting.TargetModes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastTargetModesTest::RunTest(const FString&)
{
	AActor* Caster = NewObject<AActor>();
	AActor* Target = NewObject<AActor>();
	FTargetResolutionResult Result;
	FCastRequest SelfRequest(Caster, ETargetMode::SELF, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
	TestTrue(TEXT("SELF resolves caster"), FTargetResolution::ResolveTarget(SelfRequest, Result));
	TestTrue(TEXT("SELF target is caster"), Result.TargetActor == Caster);
	FCastRequest DirectionRequest(Caster, ETargetMode::DIRECTION, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
	TestFalse(TEXT("DIRECTION without a world has no hit"), FTargetResolution::ResolveTarget(DirectionRequest, Result));
	TestFalse(TEXT("DIRECTION clears an unresolved result"), Result.bSuccess);

	const UWorld::InitializationValues WorldInitialization = UWorld::InitializationValues()
		.AllowAudioPlayback(false)
		.CreatePhysicsScene(true)
		.CreateNavigation(false)
		.CreateAISystem(false)
		.ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &WorldInitialization);
	if (TestNotNull(TEXT("Direction test world"), World))
	{
		AActor* WorldCaster = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
		AActor* DirectionTarget = World->SpawnActor<AActor>(FVector(500.0f, 0.0f, 0.0f), FRotator::ZeroRotator);
		if (TestNotNull(TEXT("Direction caster"), WorldCaster) &&
			TestNotNull(TEXT("Direction target"), DirectionTarget))
		{
			UBoxComponent* TargetCollision = NewObject<UBoxComponent>(DirectionTarget);
			DirectionTarget->SetRootComponent(TargetCollision);
			TargetCollision->SetBoxExtent(FVector(50.0f));
			TargetCollision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			TargetCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
			TargetCollision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			TargetCollision->RegisterComponent();

			FCastRequest WorldDirectionRequest(WorldCaster, ETargetMode::DIRECTION, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f);
			TestTrue(TEXT("DIRECTION hits actor along caster forward vector"),
				FTargetResolution::ResolveTarget(WorldDirectionRequest, Result));
			TestTrue(TEXT("DIRECTION resolves the hit actor"), Result.TargetActor == DirectionTarget);
		}
		World->DestroyWorld(false);
	}
	const FVector Point(10.0f, 20.0f, 30.0f);
	FCastRequest PointRequest(Caster, ETargetMode::POINT, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f, Point);
	TestTrue(TEXT("POINT resolves world coordinate"), FTargetResolution::ResolveTarget(PointRequest, Result));
	TestTrue(TEXT("POINT location matches request"), Result.TargetLocation.Equals(Point));
	FCastRequest ActorRequest(Caster, ETargetMode::ACTOR, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 1.0f, FVector::ZeroVector, Target);
	TestTrue(TEXT("ACTOR resolves supplied actor"), FTargetResolution::ResolveTarget(ActorRequest, Result));
	TestTrue(TEXT("ACTOR target is supplied actor"), Result.TargetActor == Target);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastSnapshotTest, "Game.Casting.SnapshotIdempotency", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastSnapshotTest::RunTest(const FString&)
{
	FCastRequest Request(nullptr, ETargetMode::SELF, MakeSingleRuneChain(ERuneId::Fehu, 1.0f), 25.0f);
	FCastSnapshot Snapshot(Request, nullptr);
	TestFalse(TEXT("Insufficient payment is rejected"), Snapshot.Pay(24.0f));
	TestFalse(TEXT("Rejected payment leaves snapshot unprocessed"), Snapshot.IsPaymentProcessed());
	TestTrue(TEXT("First full payment succeeds"), Snapshot.Pay(25.0f));
	TestTrue(TEXT("Payment is marked processed"), Snapshot.IsPaymentProcessed());
	TestTrue(TEXT("Second payment is idempotent"), Snapshot.Pay(25.0f));
	TestEqual(TEXT("Payment is not deducted twice"), Snapshot.GetRemainingEnergy(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReplayProtectionTest, "Game.Casting.ReplayProtection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReplayProtectionTest::RunTest(const FString&)
{
	FReplayProtection::ClearAllCasts();
	const FGuid CastId = FReplayProtection::GenerateCastId();
	TestTrue(TEXT("Generated UUID is valid"), CastId.IsValid());
	TestTrue(TEXT("First cast is accepted"), FReplayProtection::RegisterCast(CastId));
	TestFalse(TEXT("Duplicate cast is rejected"), FReplayProtection::RegisterCast(CastId));
	TestFalse(TEXT("Duplicate is invalid in replay window"), FReplayProtection::IsValidCast(CastId));
	const FString RejectionReason = FReplayProtection::GetLastRejectionReason();
	TestTrue(TEXT("Duplicate rejection has a reason"), RejectionReason.Contains(TEXT("Duplicate")));
	FReplayProtection::ClearAllCasts();
	return true;
}
