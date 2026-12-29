// PHYSICS-3B-R2-GAPS criterion B: EXACT contact-pair identities vs an
// independent geometric oracle (set-level, not just counts) + fairness
// servicing of the rotating broadphase window under saturation.
//
// B.1 identities vs oracle (set-level):
//   7 dummies in 3 clusters, one of which is a NON-pair control:
//     C1: A1, A2 at 100 cm apart        -> expected pair
//     C2: star S, S1, S2 (100/100/200)  -> pairs (S,S1) and (S,S2) ONLY
//     C3: L1, L2 at 400 cm apart        -> NO pair (negative control)
//   Threshold: a box of half-extent 50 has conservative sphere radius
//   (half-diagonal) 50*sqrt(3) = 86.60 cm, so a pair forms iff
//   dist <= 2*86.60 + ContactProximity(10) = 183.2 cm. The oracle is built
//   ONLY from the declared spawn coordinates and this threshold (C2 already
//   located the live boundary between 100 and 200 on this engine, so the
//   margin is safe in both directions). The runtime must report EXACTLY the
//   oracle set: no missing pairs, and no extra pairs (L1-L2 at 400, S1-S2 at
//   200, cross-cluster at 3000) — count-only checks would miss wrong members.
//
// B.2 fairness servicing under saturation:
//   46 dummies overlapping at one point form C(46,2) = 1035 candidate pairs,
//   above MaxCachedPairs (1000). The cache must:
//     - report candidates > 1000 (saturation pressure visible in diagnostics)
//     - hold exactly MaxCachedPairs = 1000 live pairs (not fewer)
//     - count the dropped excess in DroppedPairCount
//     - ROTATE the window: two consecutive saturated refreshes hold
//       DIFFERENT pair sets (a fresh pair enters, another leaves)
//     - cycle EVERY candidate pair into the serviced window over time:
//       the union of all windows across ~119 refreshes (714 steps of 1/60)
//       covers all 1035 unique pairs — runtime proof that no fixed subset
//       of pairs is starved by the cap.
//
// Uses the same spawn helper pattern as C2 (root box registered first, then
// SetWorldLocation, because a plain AActor drops its spawn transform without
// a root — see the C2 post-mortem). No engine/plugin changes.

#include "RunePhysicsComponent.h"
#include "RuneEffectSolver.h"
#include "RunePhysicsWorldSubsystem.h"
#include "HealthComponent.h"
#include "RuneTypes.h"

#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneB
{
	// Minimal helper (C2/D4 pattern): plain actor + box root (real collision
	// bounds for the broadphase) + RunePhysics + Health, at Location in the
	// -game world (BeginPlay auto-dispatched, Health = MaxHealth).
	static bool SpawnRuneDummy(UWorld* World, const FVector& Location, float BoundsRadiusCm,
		const FString& DebugName, AActor*& OutActor, URunePhysicsComponent*& OutComp)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.Name = *DebugName;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),
			FTransform(FRotator::ZeroRotator, Location), Params);
		if (!Actor)
		{
			return false;
		}

		UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("RuneBounds"));
		Box->SetBoxExtent(FVector(BoundsRadiusCm, BoundsRadiusCm, BoundsRadiusCm));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		// The spawn transform was dropped (no root at spawn time): move the
		// registered root to the intended world location so the broadphase
		// sees the real cluster layout.
		Box->SetWorldLocation(Location);

		URunePhysicsComponent* Comp = URunePhysicsComponent::AddToActor(
			Actor, EMaterialType::Metal, 0.0f);
		if (!Comp)
		{
			Actor->Destroy();
			return false;
		}

		UHealthComponent* Health = NewObject<UHealthComponent>(Actor, TEXT("RuneHealth"));
		Actor->AddInstanceComponent(Health);
		Health->RegisterComponent();

		OutActor = Actor;
		OutComp = Comp;
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsPairIdentitiesBTest,
	"Game.Runes.Physics.B1_PairIdentities_Fairness",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsPairIdentitiesBTest::RunTest(const FString& Parameters)
{
	using namespace RuneB;

	// --- Setup: automation game world ------------------------------------
	UWorld* WorldA = nullptr;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && World->IsGameWorld())
			{
				WorldA = World;
				break;
			}
		}
	}
	if (!TestNotNull(TEXT("B: automation game world available"), WorldA))
	{
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2B] world A = %s"), *WorldA->GetName());

	URunePhysicsWorldSubsystem* SubA = WorldA->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("B: subsystem A exists"), SubA))
	{
		return false;
	}

	// Warm-up: one broadphase period so the baseline reflects the map's own
	// opt-in actors before we add any test dummies.
	const float Step = 1.0f / 60.0f;
	for (int32 I = 0; I < 12; ++I)
	{
		SubA->Tick(Step);
	}
	const int32 BaseRegistered = SubA->GetRegisteredComponentCount();
	UE_LOG(LogTemp, Warning, TEXT("[R2B] baseline registered=%d pairs=%d"),
		BaseRegistered, SubA->GetActivePairCount());

	// --- B.1: identities vs independent geometric oracle ------------------
	const FVector C1Base(15000.0f, 0.0f, 300.0f);
	const FVector C2Base(15000.0f, 3000.0f, 300.0f);
	const FVector C3Base(15000.0f, 6000.0f, 300.0f);

	AActor* A1 = nullptr; URunePhysicsComponent* CompA1 = nullptr;
	AActor* A2 = nullptr; URunePhysicsComponent* CompA2 = nullptr;
	AActor* S = nullptr;  URunePhysicsComponent* CompS = nullptr;
	AActor* S1 = nullptr; URunePhysicsComponent* CompS1 = nullptr;
	AActor* S2 = nullptr; URunePhysicsComponent* CompS2 = nullptr;
	AActor* L1 = nullptr; URunePhysicsComponent* CompL1 = nullptr;
	AActor* L2 = nullptr; URunePhysicsComponent* CompL2 = nullptr;

	bool Ok = true;
	Ok &= SpawnRuneDummy(WorldA, C1Base, 50.0f, TEXT("RuneB_A1"), A1, CompA1);
	Ok &= SpawnRuneDummy(WorldA, C1Base + FVector(100, 0, 0), 50.0f, TEXT("RuneB_A2"), A2, CompA2);
	Ok &= SpawnRuneDummy(WorldA, C2Base, 50.0f, TEXT("RuneB_S"), S, CompS);
	Ok &= SpawnRuneDummy(WorldA, C2Base + FVector(100, 0, 0), 50.0f, TEXT("RuneB_S1"), S1, CompS1);
	Ok &= SpawnRuneDummy(WorldA, C2Base - FVector(100, 0, 0), 50.0f, TEXT("RuneB_S2"), S2, CompS2);
	Ok &= SpawnRuneDummy(WorldA, C3Base, 50.0f, TEXT("RuneB_L1"), L1, CompL1);
	Ok &= SpawnRuneDummy(WorldA, C3Base + FVector(400, 0, 0), 50.0f, TEXT("RuneB_L2"), L2, CompL2);
	if (!TestTrue(TEXT("B.1 all 7 dummies spawned"), Ok))
	{
		return false;
	}

	TestEqual(TEXT("B.1 registered count == baseline + 7"),
		SubA->GetRegisteredComponentCount(), BaseRegistered + 7);

	// Pump until the first broadphase refresh AFTER the spawns settles the
	// pair cache (refresh period 0.1 s = 6 steps; 12 steps = two periods).
	for (int32 I = 0; I < 12; ++I)
	{
		SubA->Tick(Step);
	}

	// Independent oracle from declared positions: pair iff
	// dist <= 2 * half-diagonal(50 cm box) + ContactProximity(10 cm).
	const float PairThresholdCm = 2.0f * 50.0f * FMath::Sqrt(3.0f) + 10.0f; // 183.2
	struct FOracleNode { FString Name; FVector Loc; };
	const FOracleNode Nodes[7] = {
		{ TEXT("RuneB_A1"), C1Base },
		{ TEXT("RuneB_A2"), C1Base + FVector(100, 0, 0) },
		{ TEXT("RuneB_S"),  C2Base },
		{ TEXT("RuneB_S1"), C2Base + FVector(100, 0, 0) },
		{ TEXT("RuneB_S2"), C2Base - FVector(100, 0, 0) },
		{ TEXT("RuneB_L1"), C3Base },
		{ TEXT("RuneB_L2"), C3Base + FVector(400, 0, 0) },
	};
	TSet<FString> Oracle;
	for (int32 I = 0; I < 7; ++I)
	{
		for (int32 J = I + 1; J < 7; ++J)
		{
			if (FVector::Dist(Nodes[I].Loc, Nodes[J].Loc) <= PairThresholdCm)
			{
				Oracle.Add(Nodes[I].Name < Nodes[J].Name
					? Nodes[I].Name + TEXT("|") + Nodes[J].Name
					: Nodes[J].Name + TEXT("|") + Nodes[I].Name);
			}
		}
	}
	// Declared expectation: 3 pairs — (A1,A2), (S,S1), (S,S2).
	// L1-L2 @ 400 and S1-S2 @ 200 must NOT form; cross-cluster (3000) must not.
	TestEqual(TEXT("B.1 oracle self-check: 3 expected pairs"), Oracle.Num(), 3);

	// Actual identities from the runtime (only our dummies; map's own pairs
	// are excluded by name prefix).
	TSet<FString> Actual;
	for (const FString& Id : SubA->GetContactPairIds())
	{
		if (Id.StartsWith(TEXT("RuneB_")))
		{
			Actual.Add(Id);
		}
	}
	for (const FString& Id : Actual)
	{
		UE_LOG(LogTemp, Warning, TEXT("[R2B] actual pair: %s"), *Id);
	}

	TestEqual(TEXT("B.1 runtime pair count == oracle count"), Actual.Num(), Oracle.Num());
	for (const FString& Expected : Oracle)
	{
		TestTrue(FString::Printf(TEXT("B.1 expected pair present: %s"), *Expected),
			Actual.Contains(Expected));
	}
	for (const FString& Seen : Actual)
	{
		TestTrue(FString::Printf(TEXT("B.1 actual pair is expected: %s"), *Seen),
			Oracle.Contains(Seen));
	}
	// Explicit negative controls (redundant with set equality, but they make
	// the failure mode readable in the log).
	TestFalse(TEXT("B.1 no L1-L2 pair at 400 cm"),
		Actual.Contains(TEXT("RuneB_L1|RuneB_L2")));
	TestFalse(TEXT("B.1 no S1-S2 pair at 200 cm"),
		Actual.Contains(TEXT("RuneB_S1|RuneB_S2")));

	// --- B.2: fairness servicing under saturation -------------------------
	// 46 overlapping dummies -> C(46,2) = 1035 candidate pairs > 1000 cap.
	const int32 SatCount = 46;
	const FVector SatBase(16200.0f, 0.0f, 300.0f);
	TArray<AActor*> SatActors;
	SatActors.Reserve(SatCount);
	bool SatOk = true;
	for (int32 I = 0; I < SatCount; ++I)
	{
		AActor* SatActor = nullptr;
		URunePhysicsComponent* SatComp = nullptr;
		SatOk &= SpawnRuneDummy(WorldA, SatBase, 50.0f,
			FString::Printf(TEXT("RuneB_Sat%02d"), I + 1), SatActor, SatComp);
		SatActors.Add(SatActor);
	}
	if (!TestTrue(TEXT("B.2 all 46 saturation dummies spawned"), SatOk))
	{
		return false;
	}
	TestEqual(TEXT("B.2 registered count == baseline + 53"),
		SubA->GetRegisteredComponentCount(), BaseRegistered + 7 + SatCount);

	const int32 BaseDropped = SubA->GetDroppedPairCount();
	const int32 UniqueSatPairs = 1035; // C(46,2)

	// Pump 714 steps (119 refresh periods). Each refresh rotates the window
	// by one position; the union of windows therefore grows by ~1 new pair
	// per refresh and covers all 1035 within ~36 refreshes, plus headroom
	// for the map's own candidate pairs sharing the front of the list.
	TSet<FString> UnionSat;
	TSet<FString> Window1;
	TSet<FString> Window2;
	bool bWindow1Taken = false;
	bool bWindow2Taken = false;
	double PrevMicroseconds = SubA->GetBroadphaseMicrosecondsLast();
	int32 Refreshes = 0;
	for (int32 I = 0; I < 714; ++I)
	{
		SubA->Tick(Step);
		const double Us = SubA->GetBroadphaseMicrosecondsLast();
		if (Us == PrevMicroseconds)
		{
			continue; // no refresh this tick
		}
		PrevMicroseconds = Us;
		++Refreshes;

		TSet<FString> Current;
		for (const FString& Id : SubA->GetContactPairIds())
		{
			Current.Add(Id);
			if (Id.StartsWith(TEXT("RuneB_Sat")))
			{
				UnionSat.Add(Id);
			}
		}

		// First two saturated refreshes define the rotation comparison pair.
		if (!bWindow1Taken && SubA->GetDroppedPairCount() > BaseDropped)
		{
			Window1 = Current;
			bWindow1Taken = true;
			UE_LOG(LogTemp, Warning,
				TEXT("[R2B] saturated refresh #1: pairs=%d candidates=%d droppedTotal=%d"),
				SubA->GetActivePairCount(), SubA->GetBroadphaseCandidatesLast(),
				SubA->GetDroppedPairCount());
		}
		else if (bWindow1Taken && !bWindow2Taken)
		{
			Window2 = Current;
			bWindow2Taken = true;
			UE_LOG(LogTemp, Warning,
				TEXT("[R2B] saturated refresh #2: pairs=%d candidates=%d droppedTotal=%d"),
				SubA->GetActivePairCount(), SubA->GetBroadphaseCandidatesLast(),
				SubA->GetDroppedPairCount());
		}
	}

	UE_LOG(LogTemp, Warning,
		TEXT("[R2B] pump done: refreshes=%d unionSat=%d pairs=%d candidates=%d"),
		Refreshes, UnionSat.Num(), SubA->GetActivePairCount(),
		SubA->GetBroadphaseCandidatesLast());

	// Saturation diagnostics: pressure is visible, the cache holds the FULL
	// window (1000), and the dropped excess is counted.
	TestTrue(TEXT("B.2 candidates exceed the cache window (saturation pressure)"),
		SubA->GetBroadphaseCandidatesLast() > 1000);
	TestEqual(TEXT("B.2 saturated cache holds MaxCachedPairs (1000) live pairs"),
		SubA->GetActivePairCount(), 1000);
	TestTrue(TEXT("B.2 dropped pair count increased under saturation"),
		SubA->GetDroppedPairCount() > BaseDropped);
	TestTrue(TEXT("B.2 pump produced refreshes"), Refreshes >= 100);

	// Window rotation: the two consecutive saturated windows differ (a pair
	// entered and a pair left) — a fixed prefix would fail both directions.
	bool bNewPairEntered = false;
	bool bOldPairLeft = false;
	for (const FString& Id : Window2)
	{
		if (!Window1.Contains(Id))
		{
			bNewPairEntered = true;
		}
	}
	for (const FString& Id : Window1)
	{
		if (!Window2.Contains(Id))
		{
			bOldPairLeft = true;
		}
	}
	TestTrue(TEXT("B.2 window rotates: a new pair enters the cache"), bNewPairEntered);
	TestTrue(TEXT("B.2 window rotates: an old pair leaves the cache"), bOldPairLeft);

	// Fairness: EVERY candidate pair of the saturation cluster was serviced
	// at least once across the rotating windows.
	TestEqual(TEXT("B.2 all 1035 candidate pairs serviced over rotation (fairness)"),
		UnionSat.Num(), UniqueSatPairs);

	// --- Cleanup ----------------------------------------------------------
	for (AActor* SatActor : SatActors)
	{
		if (IsValid(SatActor))
		{
			SatActor->Destroy();
		}
	}
	if (IsValid(A1)) A1->Destroy();
	if (IsValid(A2)) A2->Destroy();
	if (IsValid(S)) S->Destroy();
	if (IsValid(S1)) S1->Destroy();
	if (IsValid(S2)) S2->Destroy();
	if (IsValid(L1)) L1->Destroy();
	if (IsValid(L2)) L2->Destroy();

	UE_LOG(LogTemp, Warning, TEXT("[R2B] SUMMARY: B pair identities + fairness test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
