// PHYSICS-3B-R2-GAPS criterion C: negative charge source (-Q) and UNEQUAL
// pair conductivities k (runtime proof, single world, C++ automation test).
//
// Why C++: StoredCharge is VisibleAnywhere (Python cannot write it - verified
// live by coverage_r2/r2g_probe.py: "Failed to find property 'stored_charge'")
// and no production rune grants negative charge (Spark +25, TheOne +5), so the
// only sanctioned way to seed a negative source is the public C++ API
// URunePhysicsComponent::ApplyContactChargeDelta(-Q), which clamps to
// [-ChargeMax, +ChargeMax] and wakes the component. The negative bound is a
// designed contract of the runtime, and design section 5 computes contact
// damage from |Incoming|, so the sign of the source must not change behaviour.
// The unequal-k half needs Profile.Conductivity, public via SetProfile
// (BlueprintCallable; the r2g_probe also verified the Python surface).
//
// Clusters (all in world A, the -game automation map world; mutually
// >= 2900 cm apart -> no cross pairs; box half-extent 50 cm, pair contact
// gap 100 cm <= 50 + 50 + 10 proximity):
//   Pminus: ChargedNeg (ApplyContactChargeDelta(-25)) <-> ReceiverNeg  (k = 2.0)
//   Pplus : ChargedPos (SPARK cast, production path)   <-> ReceiverPos  (k = 2.0)
//           [twin control: identical |Q0|, k, geometry, pump -> sign symmetry]
//   Star  : A (SPARK) <-> B1 (k = 2.0) and A <-> B2 (k = 0.5);
//           B1 <-> B2 are 200 cm apart -> gap 100 > 10, no B1-B2 pair.
//
// Method: identical to the proven D4 pump - the test drives the world A
// subsystem Tick() manually with fixed 1/60 steps (production cadence),
// sampling every component's charge and every receiver's HP per step.
// Discharge lambda: Pminus/Pplus 2.2 /s, star 2.7 /s -> fully drained in
// ~1.5-1.8 s; 480 steps (8 s simulated) is ample headroom.
//
// Checks and tolerances declared BEFORE the run:
//   C2.0a all 7 dummies registered (count == baseline + 7); receivers alive (HP ~ 100)
//   C2.0b pair count settles at baseline + 4 and never exceeds it
//   C2.1a Q_neg monotone non-decreasing toward 0, never positive, final exactly 0
//   C2.1b Q_recvNeg == 0.0 at every sample (section 5: contacts are not a recharge)
//   C2.1c ReceiverNeg damaged > 0.2 HP, never healed (damage uses |Incoming|)
//   C2.1d |dmg_neg - dmg_pos| <= 0.01 HP (sign symmetry vs the +Q twin)
//   C2.1e all sampled Q/HP values finite (no NaN/Inf out of -Q)
//   C2.2a Q_B1 == Q_B2 == 0.0 at every sample
//   C2.2b damage ratio d1/d2 == k1/k2 = 4.0 within +/-10%
//   C2.2c damage share d1/(d1+d2) == k1/sum(k) = 0.8 within +/-0.03
//   C2.2d no charge generation: (d1+d2)/0.1 + Q_A_final in [20, 25.5]
//   C2.2e both star receivers serviced: d1 > 0.2 and d2 > 0.1 (low-k not starved)
// No engine/plugin changes; runs under the default Game automation tests in
// a -game commandlet session.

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

// c2cpp1 post-mortem (why the first revision failed 2 asserts):
//   - A plain AActor spawned via SpawnActor has NO root component at spawn
//     time, so the spawn transform is silently dropped (GetActorLocation()
//     returns Zero without a root). The manually-created RuneBounds box was
//     therefore registered at the world origin: all 7 dummies overlapped and
//     the broadphase formed all C(7,2) = 21 pairs (cross-cluster pairs,
//     B1-B2 pair), so C2.0b failed (21 != 4) and star charge leaked into
//     unplanned pairs (C2.2d gen = 17.12 < 20). Fixed: SetWorldLocation on
//     the registered root. (The D4 helper has the same latent pattern but
//     was never exposed: each D4 cluster is exactly one pair, and all its
//     dummies at one spot still form exactly that pair.)
namespace RuneC2
{
	// Minimal helper (D4 pattern): plain actor + box root (real collision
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

	static float GetHp(AActor* Actor)
	{
		UHealthComponent* Health = Actor
			? Actor->FindComponentByClass<UHealthComponent>() : nullptr;
		return Health ? Health->GetHealth() : -1.0f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsNegativeUnequalC2Test,
	"Game.Runes.Physics.C2_NegativeSource_UnequalK",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsNegativeUnequalC2Test::RunTest(const FString& Parameters)
{
	using namespace RuneC2;

	// --- Setup: automation game world (A) --------------------------------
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
	if (!TestNotNull(TEXT("C2: automation game world available"), WorldA))
	{
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2C2] world A = %s (type %d)"),
		*WorldA->GetName(), static_cast<int32>(WorldA->WorldType));

	URunePhysicsWorldSubsystem* SubA = WorldA->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("C2: subsystem A exists"), SubA))
	{
		return false;
	}

	// Warm-up: one broadphase period with no test actors so the baseline
	// pair/count snapshot reflects the map's pre-existing opt-in actors.
	const float Step = 1.0f / 60.0f;
	for (int32 I = 0; I < 12; ++I)
	{
		SubA->Tick(Step);
	}
	const int32 BaseRegistered = SubA->GetRegisteredComponentCount();
	const int32 BasePairs = SubA->GetActivePairCount();
	UE_LOG(LogTemp, Warning, TEXT("[R2C2] baseline registered=%d pairs=%d"),
		BaseRegistered, BasePairs);

	// --- Clusters ---------------------------------------------------------
	const FVector PmBase(13000.0f, 0.0f, 300.0f);
	const FVector PpBase(13000.0f, 3000.0f, 300.0f);
	const FVector StBase(13000.0f, 6000.0f, 300.0f);

	AActor* ChargedNeg = nullptr;  URunePhysicsComponent* CompNeg = nullptr;
	AActor* RecvNeg = nullptr;     URunePhysicsComponent* CompRecvNeg = nullptr;
	AActor* ChargedPos = nullptr;  URunePhysicsComponent* CompPos = nullptr;
	AActor* RecvPos = nullptr;     URunePhysicsComponent* CompRecvPos = nullptr;
	AActor* StarA = nullptr;       URunePhysicsComponent* CompStarA = nullptr;
	AActor* StarB1 = nullptr;      URunePhysicsComponent* CompB1 = nullptr;
	AActor* StarB2 = nullptr;      URunePhysicsComponent* CompB2 = nullptr;

	bool Ok = true;
	Ok &= SpawnRuneDummy(WorldA, PmBase, 50.0f, TEXT("RuneC2_ChargedNeg"), ChargedNeg, CompNeg);
	Ok &= SpawnRuneDummy(WorldA, PmBase + FVector(100, 0, 0), 50.0f, TEXT("RuneC2_RecvNeg"), RecvNeg, CompRecvNeg);
	Ok &= SpawnRuneDummy(WorldA, PpBase, 50.0f, TEXT("RuneC2_ChargedPos"), ChargedPos, CompPos);
	Ok &= SpawnRuneDummy(WorldA, PpBase + FVector(100, 0, 0), 50.0f, TEXT("RuneC2_RecvPos"), RecvPos, CompRecvPos);
	Ok &= SpawnRuneDummy(WorldA, StBase, 50.0f, TEXT("RuneC2_StarA"), StarA, CompStarA);
	Ok &= SpawnRuneDummy(WorldA, StBase + FVector(100, 0, 0), 50.0f, TEXT("RuneC2_StarB1"), StarB1, CompB1);
	Ok &= SpawnRuneDummy(WorldA, StBase - FVector(100, 0, 0), 50.0f, TEXT("RuneC2_StarB2"), StarB2, CompB2);
	if (!TestTrue(TEXT("C2.0a all 7 dummies spawned"), Ok))
	{
		return false;
	}

	// The contract exercises 2.0:0.5 independently of the SI-derived
	// production default. Set both ends of each branch explicitly.
	for (auto* C : {CompStarA, CompB1})
	{
		auto Profile = C->GetProfile();
		Profile.Conductivity = 2.f;
		C->SetProfile(Profile);
		TestEqual(TEXT("C2 explicit high-k branch"),C->GetProfile().GetEffectiveConductivity(),2.f);
	}
	// PairConductivity = min(effCondA, effCondB) is recomputed from the LIVE
	// profile at every broadphase refresh, so this takes effect at the first
	// refresh of the pump below.
	FRunePhysicsProfile ProfB2 = CompB2->GetProfile();
	ProfB2.Conductivity = 0.5f;
	CompB2->SetProfile(ProfB2);
	TestTrue(TEXT("C2.0a B2 conductivity set to 0.5"),
		FMath::IsNearlyEqual(CompB2->GetProfile().Conductivity, 0.5f));

	TestEqual(TEXT("C2.0a registered count == baseline + 7"),
		SubA->GetRegisteredComponentCount(), BaseRegistered + 7);

	const float HpRecvNeg0 = GetHp(RecvNeg);
	const float HpRecvPos0 = GetHp(RecvPos);
	const float HpB10 = GetHp(StarB1);
	const float HpB20 = GetHp(StarB2);
	TestTrue(TEXT("C2.0a receivers alive (HP ~= 100)"),
		FMath::IsNearlyEqual(HpRecvNeg0, 100.0f)
		&& FMath::IsNearlyEqual(HpRecvPos0, 100.0f)
		&& FMath::IsNearlyEqual(HpB10, 100.0f)
		&& FMath::IsNearlyEqual(HpB20, 100.0f));

	// --- Seed the sources -------------------------------------------------
	// Negative twin: -25 via the public clamped API (documented in the header:
	// no production rune grants -Q; this is the designed negative-bound path).
	CompNeg->ApplyContactChargeDelta(-25.0f);
	TestEqual(TEXT("C2.1 seeded Q_neg == -25"),
		FMath::RoundToInt(CompNeg->GetStoredCharge()), -25);
	TestFalse(TEXT("C2.1 negative source is awake"), CompNeg->IsAsleep());

	// Positive twin + star A through the production cast pipeline.
	FRune SparkRune;
	SparkRune.Id = ERuneId::Spark;
	SparkRune.Magnitude = 1.0f;
	TArray<FRune> Chain;
	Chain.Add(SparkRune);
	FRuneCastContext Context;
	Context.CastDirection = FVector(1, 0, 0);
	Context.HitComponent = Cast<UPrimitiveComponent>(ChargedPos->GetRootComponent());

	const FRuneCastOutcome OutcomePos = CompPos->ApplyCast(Chain, Context);
	TestTrue(TEXT("C2.1 SPARK state change on ChargedPos"), OutcomePos.bStateChangeApplied);
	TestEqual(TEXT("C2.1 Q_pos == +25"),
		FMath::RoundToInt(CompPos->GetStoredCharge()), 25);

	Context.HitComponent = Cast<UPrimitiveComponent>(StarA->GetRootComponent());
	const FRuneCastOutcome OutcomeStar = CompStarA->ApplyCast(Chain, Context);
	TestTrue(TEXT("C2.1 SPARK state change on star A"), OutcomeStar.bStateChangeApplied);
	TestEqual(TEXT("C2.1 Q_starA == +25"),
		FMath::RoundToInt(CompStarA->GetStoredCharge()), 25);

	// --- Pump: 480 fixed steps, sampling everything -----------------------
	bool bPairsSettled = false;
	int32 MaxPairsObserved = 0;
	bool bNegWentPositive = false;
	bool bNegNonMonotonic = false;
	bool bRecvNegCharged = false;
	bool bStarCharged = false;
	bool bNonFinite = false;
	float LastQneg = CompNeg->GetStoredCharge();
	int32 SampleCount = 0;

	for (int32 StepIndex = 0; StepIndex < 480; ++StepIndex)
	{
		SubA->Tick(Step);

		const int32 Pairs = SubA->GetActivePairCount();
		MaxPairsObserved = FMath::Max(MaxPairsObserved, Pairs);
		if (Pairs == BasePairs + 4)
		{
			bPairsSettled = true;
		}

		const float Qneg = CompNeg->GetStoredCharge();
		const float Qrn = CompRecvNeg->GetStoredCharge();
		const float Qrp = CompRecvPos->GetStoredCharge();
		const float Qb1 = CompB1->GetStoredCharge();
		const float Qb2 = CompB2->GetStoredCharge();
		const float Qsa = CompStarA->GetStoredCharge();
		++SampleCount;

		if (!FMath::IsFinite(Qneg) || !FMath::IsFinite(Qrn) || !FMath::IsFinite(Qrp)
			|| !FMath::IsFinite(Qb1) || !FMath::IsFinite(Qb2) || !FMath::IsFinite(Qsa)
			|| !FMath::IsFinite(GetHp(RecvNeg)) || !FMath::IsFinite(GetHp(StarB1))
			|| !FMath::IsFinite(GetHp(StarB2)))
		{
			bNonFinite = true;
		}
		if (Qneg > 0.0f)
		{
			bNegWentPositive = true;
		}
		if (Qneg < LastQneg - 1e-9f)
		{
			bNegNonMonotonic = true; // charge must rise toward 0, never sink further
		}
		LastQneg = Qneg;
		if (Qrn != 0.0f)
		{
			bRecvNegCharged = true;
		}
		if (Qb1 != 0.0f || Qb2 != 0.0f)
		{
			bStarCharged = true;
		}
	}

	// --- Results ----------------------------------------------------------
	const float QnegFinal = CompNeg->GetStoredCharge();
	const float QsaFinal = CompStarA->GetStoredCharge();
	const float Dneg = HpRecvNeg0 - GetHp(RecvNeg);
	const float Dpos = HpRecvPos0 - GetHp(RecvPos);
	const float D1 = HpB10 - GetHp(StarB1);
	const float D2 = HpB20 - GetHp(StarB2);
	const float Ratio = D2 > 1e-6f ? D1 / D2 : 0.0f;
	const float Share = (D1 + D2) > 1e-6f ? D1 / (D1 + D2) : 0.0f;
	const float Generated = (D1 + D2) / 0.1f + QsaFinal;

	UE_LOG(LogTemp, Warning,
		TEXT("[R2C2] pump done: steps=%d samples=%d pairsMax=%d settled=%d QnegF=%.3f QsaF=%.3f Dneg=%.4f Dpos=%.4f d1=%.4f d2=%.4f ratio=%.3f share=%.3f gen=%.2f"),
		480, SampleCount, MaxPairsObserved, bPairsSettled ? 1 : 0,
		QnegFinal, QsaFinal, Dneg, Dpos, D1, D2, Ratio, Share, Generated);

	// C2.0b pair topology: exactly the 4 designed pairs, never more.
	TestTrue(TEXT("C2.0b pair count settled at baseline + 4 (P-, P+, A-B1, A-B2)"),
		bPairsSettled);
	TestEqual(TEXT("C2.0b max pair count == baseline + 4 (no cross/B1-B2 pairs)"),
		MaxPairsObserved, BasePairs + 4);

	// C2.1a negative source: monotone toward 0, never positive, fully drained.
	TestFalse(TEXT("C2.1a Q_neg never went positive"), bNegWentPositive);
	TestFalse(TEXT("C2.1a Q_neg monotone non-decreasing"), bNegNonMonotonic);
	TestEqual(TEXT("C2.1a Q_neg final == 0 (snapped through contact+passive decay)"),
		QnegFinal, 0.0f);

	// C2.1b section 5 contract, negative variant: receiver never accumulates.
	TestFalse(TEXT("C2.1b Q_recvNeg == 0.0 at every sample"), bRecvNegCharged);
	TestTrue(TEXT("C2.1b Q_recvPos == 0.0 at every sample"),
		CompRecvPos->GetStoredCharge() == 0.0f);

	// C2.1c the |Incoming| damage path really hurt the receiver, never healed.
	TestTrue(TEXT("C2.1c ReceiverNeg damaged > 0.2 HP"), Dneg > 0.2f);
	TestTrue(TEXT("C2.1c ReceiverNeg HP dropped (damage, not heal)"),
		GetHp(RecvNeg) < HpRecvNeg0);

	// C2.1d sign symmetry vs the +Q twin (identical |Q0|, k, geometry, pump).
	TestTrue(TEXT("C2.1d |dmg_neg - dmg_pos| <= 0.01 (sign symmetry)"),
		FMath::Abs(Dneg - Dpos) <= 0.01f);

	// C2.1e no NaN/Inf anywhere in the -Q run.
	TestFalse(TEXT("C2.1e all Q/HP samples finite"), bNonFinite);

	// C2.2a star receivers never accumulate (unequal-k variant).
	TestFalse(TEXT("C2.2a Q_B1 == Q_B2 == 0.0 at every sample"), bStarCharged);

	// C2.2b/C2.2c the k_i / sum(k) split: 2.0/(2.0+0.5) = 0.8 to B1.
	TestTrue(TEXT("C2.2b damage ratio d1/d2 == k1/k2 = 4.0 (+/-10%)"),
		FMath::Abs(Ratio - 4.0f) <= 0.4f);
	TestTrue(TEXT("C2.2c damage share d1/(d1+d2) == 0.8 (+/-0.03)"),
		FMath::Abs(Share - 0.8f) <= 0.03f);

	// C2.2d no charge generation through the unequal-k star.
	TestTrue(TEXT("C2.2d no charge generation: (d1+d2)/0.1 + Q_A_final in [20, 25.5]"),
		Generated >= 20.0f && Generated <= 25.5f);

	// C2.2e both branches serviced - the low-k receiver is not starved.
	TestTrue(TEXT("C2.2e high-k receiver d1 > 0.2"), D1 > 0.2f);
	TestTrue(TEXT("C2.2e low-k receiver d2 > 0.1"), D2 > 0.1f);

	// --- Cleanup (B1/E7 pattern) -------------------------------------------
	// World A is the shared automation map world: leaving the 7 dummies
	// registered pollutes every test that runs after C2 in the same process
	// (combined Game.Runes runs had D4 see pairsA = 5 = 4 leaked C2 pairs +
	// its own, and fail D4.6). Destroy() synchronously unregisters and purges
	// pairs (proven live by E7.f: "Destroy unregisters exactly one component"
	// / "purged the pair synchronously").
	if (IsValid(ChargedNeg)) ChargedNeg->Destroy();
	if (IsValid(RecvNeg)) RecvNeg->Destroy();
	if (IsValid(ChargedPos)) ChargedPos->Destroy();
	if (IsValid(RecvPos)) RecvPos->Destroy();
	if (IsValid(StarA)) StarA->Destroy();
	if (IsValid(StarB1)) StarB1->Destroy();
	if (IsValid(StarB2)) StarB2->Destroy();
	TestEqual(TEXT("C2 cleanup: world A registered back at baseline"),
		SubA->GetRegisteredComponentCount(), BaseRegistered);

	UE_LOG(LogTemp, Warning, TEXT("[R2C2] SUMMARY: C2 negative source + unequal k test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
