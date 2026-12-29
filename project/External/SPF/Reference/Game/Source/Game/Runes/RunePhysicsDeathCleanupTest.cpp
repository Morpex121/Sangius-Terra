// PHYSICS-3B-R2-GAPS criterion E gap #24: death cleanup + finite validation
// BEYOND the single NaN-in-chain case already covered by the r2e2 Python suite
// (E4 NaN magnitude). This is a C++ automation runtime proof, not code inspection.
//
// New ground covered here (each check declared before the run):
//   E7.a Finite gates, pure solver level (no world needed):
//        ValidateChain rejects NaN magnitude, +Inf magnitude, 10.1, 0.05,
//        empty chain and 6-rune chain; accepts a valid [Fehu 1.0].
//        BuildEffectPackage rejects a NaN ResistanceSnapshot and a NaN
//        Env.Humidity with bValid=false (no side effects possible).
//        ComputeChargeOutflow returns exactly 0 for NaN and +Inf charge.
//   E7.b Finite gates at the component boundary (live component):
//        ApplyContactHeatDelta(NaN) and ApplyContactChargeDelta(+Inf) are
//        ignored (state unchanged); finite deltas apply normally.
//   E7.c Death gates on the cast path (single-rune chains, no pair noise):
//        a dead target receives NO state change from Spark (StoredCharge
//        unchanged, bStateChangeApplied=false), NO heat from Fehu
//        (Temperature stays at ambient), NO resurrection from Uruz heal
//        (HP stays 0); the live twin controls show each channel DOES apply
//        (Spark: +25 charge, Fehu: Temperature rises to 293.15 + 2000).
//   E7.d DoT vs death: a hot live target (2293 K) loses HP over fixed steps;
//        after death the HP invariant is exactly 0.0 (clamped, no negative,
//        no NaN) while its temperature keeps relaxing — the damage channel
//        is gated by IsDead, the passive physics is not.
//   E7.e Contact death semantics under the real coordinator pump:
//        - a LIVE receiver pair twin takes contact damage (>0.5 HP),
//          its DEAD twin's HP stays exactly 0.0 (damage gated);
//        - a charged node killed AFTER charging still fully discharges to
//          exactly 0 through its contact pair (source-side charge flow is
//          NOT gated by death — documented behavior) and its live neighbor
//          still takes damage from the dead source's discharge.
//   E7.f Death != unregister, Destroy = unregister: killing an actor leaves
//        it registered and paired; destroying a paired actor removes its
//        pairs SYNCHRONOUSLY (UnregisterComponent purges pairs), the pair id
//        set never contains the destroyed actor again, and the surviving
//        actor cannot re-pair with it. Registration count returns exactly to
//        the pre-test baseline after all test dummies are destroyed.
// No engine/plugin changes; test lives in the game module.

#include "RunePhysicsComponent.h"
#include "RuneEffectSolver.h"
#include "RunePhysicsWorldSubsystem.h"
#include "HealthComponent.h"
#include "RuneTypes.h"

#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneE7
{
	// Same dummy recipe as the D4 test: plain AActor + box root (real collision
	// bounds for the broadphase) + RunePhysics(Metal) + Health. World A already
	// began play, so registration happens through the components' BeginPlay.
	static bool SpawnRuneDummy(UWorld* World, const FVector& Location, const FString& DebugName,
		AActor*& OutActor, URunePhysicsComponent*& OutComp)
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
		Box->SetBoxExtent(FVector(50.0f, 50.0f, 50.0f));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		// The spawn transform was dropped (no root at spawn time, see the
		// C2/D4 post-mortem): move the registered root to the intended world
		// location so the broadphase sees the real cluster layout.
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

	static void KillActor(AActor* Actor)
	{
		if (UHealthComponent* Health = Actor ? Actor->FindComponentByClass<UHealthComponent>() : nullptr)
		{
			Health->ApplyDamage(1000.0f);
		}
	}

	static FRuneCastOutcome CastSingle(URunePhysicsComponent* Comp, ERuneId Id, float Magnitude)
	{
		FRune Rune;
		Rune.Id = Id;
		Rune.Magnitude = Magnitude;
		TArray<FRune> Chain;
		Chain.Add(Rune);
		FRuneCastContext Context;
		Context.CastDirection = FVector(1.0f, 0.0f, 0.0f);
		return Comp->ApplyCast(Chain, Context);
	}

	static bool AnyPairIdContains(const TArray<FString>& Ids, const FString& Needle)
	{
		for (const FString& Id : Ids)
		{
			if (Id.Contains(Needle))
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsDeathCleanupE7Test,
	"Game.Runes.Physics.E7_DeathCleanup_Finite",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsDeathCleanupE7Test::RunTest(const FString& Parameters)
{
	using namespace RuneE7;

	const float Ambient = RunePhysicsTuning::DefaultAmbientTemperatureK; // 293.15 K
	const float Step = 1.0f / 60.0f;

	// --- E7.a: pure solver finite gates (no world, no side effects) -------
	{
		const float NaN = FMath::Sqrt(-1.0f);
		volatile float MaxFinite = TNumericLimits<float>::Max();
		const float Inf = MaxFinite * 2.0f;

		TArray<FRune> Chain;
		FRune R;
		R.Id = ERuneId::Fehu;
		R.Magnitude = 1.0f;
		Chain.Add(R);

		TArray<FRune> BadChain = Chain;
		BadChain[0].Magnitude = NaN;
		TestFalse(TEXT("E7.a ValidateChain rejects NaN magnitude"),
			URuneEffectSolver::ValidateChain(BadChain));
		BadChain[0].Magnitude = Inf;
		TestFalse(TEXT("E7.a ValidateChain rejects +Inf magnitude"),
			URuneEffectSolver::ValidateChain(BadChain));
		BadChain[0].Magnitude = 10.1f;
		TestFalse(TEXT("E7.a ValidateChain rejects magnitude 10.1"),
			URuneEffectSolver::ValidateChain(BadChain));
		BadChain[0].Magnitude = 0.05f;
		TestFalse(TEXT("E7.a ValidateChain rejects magnitude 0.05"),
			URuneEffectSolver::ValidateChain(BadChain));
		TestFalse(TEXT("E7.a ValidateChain rejects empty chain"),
			URuneEffectSolver::ValidateChain(TArray<FRune>()));
		TArray<FRune> LongChain;
		for (int32 i = 0; i < 6; ++i) LongChain.Add(R);
		TestFalse(TEXT("E7.a ValidateChain rejects 6-rune chain"),
			URuneEffectSolver::ValidateChain(LongChain));
		TestTrue(TEXT("E7.a ValidateChain accepts [Fehu 1.0]"),
			URuneEffectSolver::ValidateChain(Chain));

		FEnvironmentState Env; // Stone defaults, all fields finite
		FRuneEffectPackage P1 = URuneEffectSolver::BuildEffectPackage(
			Chain, Env, FVector(1, 0, 0), NaN);
		TestFalse(TEXT("E7.a NaN ResistanceSnapshot rejects package"), P1.bValid);
		TestTrue(TEXT("E7.a NaN resistance rejection reason"),
			P1.RejectionReason.Contains(TEXT("non-finite")));

		FEnvironmentState EnvBad;
		EnvBad.Humidity = NaN;
		FRuneEffectPackage P2 = URuneEffectSolver::BuildEffectPackage(
			Chain, EnvBad, FVector(1, 0, 0), 0.0f);
		TestFalse(TEXT("E7.a NaN Env.Humidity rejects package"), P2.bValid);
		TestTrue(TEXT("E7.a NaN environment rejection reason"),
			P2.RejectionReason.Contains(TEXT("non-finite")));

		float Share = -1.0f;
		TestTrue(TEXT("E7.a ComputeChargeOutflow(NaN) == 0"),
			URuneEffectSolver::ComputeChargeOutflow(NaN, 2.0f, Step, Share) == 0.0f
			&& Share == 0.0f);
		TestTrue(TEXT("E7.a ComputeChargeOutflow(+Inf) == 0"),
			URuneEffectSolver::ComputeChargeOutflow(Inf, 2.0f, Step, Share) == 0.0f
			&& Share == 0.0f);
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2E] E7.a solver finite gates done"));

	// --- world + coordinator ----------------------------------------------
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
	if (!TestNotNull(TEXT("E7: automation game world available"), WorldA))
	{
		return false;
	}
	URunePhysicsWorldSubsystem* Sub = WorldA->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("E7: world subsystem available"), Sub))
	{
		return false;
	}
	const int32 BaseRegistered = Sub->GetRegisteredComponentCount();

	// --- E7.b/E7.c/E7.d/E7.e/E7.f dummies --------------------------------
	// Cluster layout (all pairs at distance 100 cm -> paired, others >= 200 cm
	// -> not paired; box half-extent 50 => pairing threshold 2*50*sqrt(3)+10).
	AActor* SoloA = nullptr;      URunePhysicsComponent* CompA = nullptr; // finite gates + live Spark control
	AActor* DeadB = nullptr;      URunePhysicsComponent* CompB = nullptr; // dead cast-gate target
	AActor* HotC = nullptr;       URunePhysicsComponent* CompC = nullptr; // live Fehu control + DoT
	AActor* Src2 = nullptr;       URunePhysicsComponent* CompS2 = nullptr; // contact cluster: live source
	AActor* Live2 = nullptr;      URunePhysicsComponent* CompL2 = nullptr; // contact cluster: live receiver
	AActor* Dead2 = nullptr;      URunePhysicsComponent* CompD2 = nullptr; // contact cluster: dead receiver
	AActor* SrcDead2b = nullptr;  URunePhysicsComponent* CompSD2 = nullptr; // dies after charging
	AActor* Live2b = nullptr;     URunePhysicsComponent* CompL2b = nullptr; // neighbor of the dead source
	AActor* Src3 = nullptr;       URunePhysicsComponent* CompS3 = nullptr; // destroy-cluster source
	AActor* Rec3 = nullptr;       URunePhysicsComponent* CompR3 = nullptr; // destroy-cluster receiver

	bool Ok = true;
	Ok &= SpawnRuneDummy(WorldA, FVector(12200, 0, 300),    TEXT("RuneE7_SoloA"), SoloA, CompA);
	Ok &= SpawnRuneDummy(WorldA, FVector(12200, 1000, 300), TEXT("RuneE7_DeadB"), DeadB, CompB);
	Ok &= SpawnRuneDummy(WorldA, FVector(12200, 2000, 300), TEXT("RuneE7_HotC"), HotC, CompC);
	Ok &= SpawnRuneDummy(WorldA, FVector(12350, 5000, 300), TEXT("RuneE7_Src2"), Src2, CompS2);
	Ok &= SpawnRuneDummy(WorldA, FVector(12250, 5000, 300), TEXT("RuneE7_Live2"), Live2, CompL2);
	Ok &= SpawnRuneDummy(WorldA, FVector(12450, 5000, 300), TEXT("RuneE7_Dead2"), Dead2, CompD2);
	Ok &= SpawnRuneDummy(WorldA, FVector(12650, 5000, 300), TEXT("RuneE7_SrcDead2b"), SrcDead2b, CompSD2);
	Ok &= SpawnRuneDummy(WorldA, FVector(12750, 5000, 300), TEXT("RuneE7_Live2b"), Live2b, CompL2b);
	Ok &= SpawnRuneDummy(WorldA, FVector(12500, 7000, 300), TEXT("RuneE7_Src3"), Src3, CompS3);
	Ok &= SpawnRuneDummy(WorldA, FVector(12600, 7000, 300), TEXT("RuneE7_Rec3"), Rec3, CompR3);
	if (!TestTrue(TEXT("E7: all 10 dummies spawned"), Ok))
	{
		return false;
	}
	TestEqual(TEXT("E7: registered count == base + 10"),
		Sub->GetRegisteredComponentCount(), BaseRegistered + 10);

	// The dead receiver twin dies BEFORE any charging (its HP invariant is
	// watched from the start; the live twin under the identical contact is
	// the positive control).
	KillActor(Dead2);
	TestTrue(TEXT("E7: Dead2 twin is dead at HP 0"), GetHp(Dead2) == 0.0f);

	// --- E7.b: finite gates at the component boundary (live SoloA) -------
	{
		const float NaN = FMath::Sqrt(-1.0f);
		volatile float MaxFinite = TNumericLimits<float>::Max();
		const float Inf = MaxFinite * 2.0f;

		const float T0 = CompA->GetTemperature();
		CompA->ApplyContactHeatDelta(NaN);
		TestTrue(TEXT("E7.b ApplyContactHeatDelta(NaN) ignored"),
			FMath::IsNearlyEqual(CompA->GetTemperature(), T0, 1e-4f));
		CompA->ApplyContactHeatDelta(7.5f);
		TestTrue(TEXT("E7.b finite contact heat applies"),
			FMath::IsNearlyEqual(CompA->GetTemperature(), T0 + 7.5f, 1e-4f));

		CompA->ApplyContactChargeDelta(Inf);
		TestTrue(TEXT("E7.b ApplyContactChargeDelta(+Inf) ignored"),
			FMath::IsNearlyEqual(CompA->GetStoredCharge(), 0.0f, 1e-6f));
		CompA->ApplyContactChargeDelta(12.0f);
		TestTrue(TEXT("E7.b finite contact charge applies"),
			FMath::IsNearlyEqual(CompA->GetStoredCharge(), 12.0f, 1e-6f));
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2E] E7.b component finite gates done"));

	// --- E7.c: death gates on the cast path ------------------------------
	KillActor(DeadB);
	TestTrue(TEXT("E7.c DeadB is dead at HP 0"), GetHp(DeadB) == 0.0f);

	const FRuneCastOutcome DeadSpark = CastSingle(CompB, ERuneId::Spark, 1.0f);
	TestFalse(TEXT("E7.c dead target: Spark applies no state change"),
		DeadSpark.bStateChangeApplied);
	TestTrue(TEXT("E7.c dead target: StoredCharge unchanged by Spark"),
		FMath::IsNearlyEqual(CompB->GetStoredCharge(), 0.0f, 1e-6f));

	const FRuneCastOutcome DeadFehu = CastSingle(CompB, ERuneId::Fehu, 1.0f);
	TestFalse(TEXT("E7.c dead target: Fehu applies no state change"),
		DeadFehu.bStateChangeApplied);
	TestTrue(TEXT("E7.c dead target: Temperature stays at ambient"),
		FMath::IsNearlyEqual(CompB->GetTemperature(), Ambient, 1e-4f));

	const FRuneCastOutcome DeadUruz = CastSingle(CompB, ERuneId::Uruz, 1.0f);
	TestTrue(TEXT("E7.c dead target: no resurrection (HP stays 0)"),
		GetHp(DeadB) == 0.0f);
	TestFalse(TEXT("E7.c dead target: Uruz heal not applied"),
		DeadUruz.bHealApplied);

	// Live twin controls: the SAME casts DO apply state.
	const FRuneCastOutcome LiveSpark = CastSingle(CompA, ERuneId::Spark, 1.0f);
	TestTrue(TEXT("E7.c live control: Spark state change applied"),
		LiveSpark.bStateChangeApplied);
	TestTrue(TEXT("E7.c live control: StoredCharge 12 + 25 == 37"),
		FMath::IsNearlyEqual(CompA->GetStoredCharge(), 37.0f, 0.01f));

	const FRuneCastOutcome LiveFehu = CastSingle(CompC, ERuneId::Fehu, 10.0f);
	TestTrue(TEXT("E7.c live control: Fehu state change applied"),
		LiveFehu.bStateChangeApplied);
	// Fehu 10 on Metal: 1000 K field delta / HC 0.5 = +2000 K.
	TestTrue(TEXT("E7.c live control: Temperature = ambient + 2000"),
		FMath::IsNearlyEqual(CompC->GetTemperature(), Ambient + 2000.0f, 0.01f));
	UE_LOG(LogTemp, Warning,
		TEXT("[R2E] E7.c death cast gates done: deadB hp=%.1f q=%.3f t=%.2f | liveA q=%.3f | liveC t=%.2f"),
		GetHp(DeadB), CompB->GetStoredCharge(), CompB->GetTemperature(),
		CompA->GetStoredCharge(), CompC->GetTemperature());

	// --- E7.d: DoT vs death -----------------------------------------------
	{
		const float HpHot0 = GetHp(HotC);
		for (int32 i = 0; i < 60; ++i) // 1 s of fixed steps, T ~ 2293 K > 333.15 K
		{
			CompC->TickFixedStep(Step, Sub);
		}
		TestTrue(TEXT("E7.d live hot target takes heat DoT (HP < 95)"),
			GetHp(HotC) < 95.0f);

		KillActor(HotC);
		const float HpDeadHot = GetHp(HotC);
		TestTrue(TEXT("E7.d hot target killed at HP 0"), HpDeadHot == 0.0f);
		for (int32 i = 0; i < 300; ++i) // 5 s more while still hot
		{
			CompC->TickFixedStep(Step, Sub);
		}
		TestTrue(TEXT("E7.d dead hot target: HP invariant exactly 0 (no negative, no NaN)"),
			GetHp(HotC) == 0.0f);
		TestTrue(TEXT("E7.d dead hot target still relaxes temperature (damage gated, physics not)"),
			CompC->GetTemperature() < Ambient + 2000.0f);
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2E] E7.d DoT death gates done"));

	// --- E7.e: contact semantics under the coordinator pump --------------
	const FRuneCastOutcome Src2Charge = CastSingle(CompS2, ERuneId::Spark, 5.0f);
	TestTrue(TEXT("E7.e live source charges to 125"),
		FMath::IsNearlyEqual(CompS2->GetStoredCharge(), 125.0f, 0.01f));
	const FRuneCastOutcome SrcDeadCharge = CastSingle(CompSD2, ERuneId::Spark, 5.0f);
	TestTrue(TEXT("E7.e second source charges to 125 before dying"),
		FMath::IsNearlyEqual(CompSD2->GetStoredCharge(), 125.0f, 0.01f));
	KillActor(SrcDead2b); // dies WITH charge stored

	const float HpLive2_0 = GetHp(Live2);
	const float HpLive2b_0 = GetHp(Live2b);

	for (int32 i = 0; i < 700; ++i) // ~11.6 s: broadphase + full discharge
	{
		Sub->Tick(Step);
	}

	// Live receiver twin took contact damage; dead twin's HP invariant held.
	TestTrue(TEXT("E7.e live receiver twin took contact damage"),
		GetHp(Live2) < HpLive2_0 - 0.5f);
	TestTrue(TEXT("E7.e dead receiver twin HP invariant exactly 0"),
		GetHp(Dead2) == 0.0f);

	// Both sources fully discharged: the dead one too (source-side charge
	// flow is NOT gated by death — documented behavior), and the dead
	// source's live neighbor still took damage from that discharge.
	TestTrue(TEXT("E7.e live source fully discharged"),
		CompS2->GetStoredCharge() == 0.0f);
	TestTrue(TEXT("E7.e dead source fully discharged (not gated by death)"),
		CompSD2->GetStoredCharge() == 0.0f);
	TestTrue(TEXT("E7.e dead source's live neighbor took damage"),
		GetHp(Live2b) < HpLive2b_0 - 0.5f);
	UE_LOG(LogTemp, Warning,
		TEXT("[R2E] E7.e contact done: hpLive2=%.2f hpDead2=%.2f qS2=%.3f qDeadSrc=%.3f hpLive2b=%.2f"),
		GetHp(Live2), GetHp(Dead2), CompS2->GetStoredCharge(),
		CompSD2->GetStoredCharge(), GetHp(Live2b));

	// --- E7.f: death keeps registration, Destroy purges pairs -------------
	// Death alone never unregistered anything so far.
	TestEqual(TEXT("E7.f death does not unregister (still base + 10)"),
		Sub->GetRegisteredComponentCount(), BaseRegistered + 10);

	// The destroy-cluster pair exists by now (broadphase ran during E7.e).
	const int32 PairsBefore = Sub->GetActivePairCount();
	TestTrue(TEXT("E7.f destroy-cluster pair cached before Destroy"),
		AnyPairIdContains(Sub->GetContactPairIds(), TEXT("RuneE7_Src3")));

	// Killing Rec3 leaves the pair intact (dead actors stay contactable).
	KillActor(Rec3);
	TestTrue(TEXT("E7.f death keeps the pair cached"),
		AnyPairIdContains(Sub->GetContactPairIds(), TEXT("RuneE7_Rec3")));

	Src3->Destroy(); // synchronous EndPlay -> UnregisterComponent -> pair purge
	TestEqual(TEXT("E7.f Destroy unregisters exactly one component"),
		Sub->GetRegisteredComponentCount(), BaseRegistered + 9);
	TestTrue(TEXT("E7.f Destroy purged the pair synchronously"),
		Sub->GetActivePairCount() == PairsBefore - 1);
	TestFalse(TEXT("E7.f no pair id mentions the destroyed actor"),
		AnyPairIdContains(Sub->GetContactPairIds(), TEXT("RuneE7_Src3")));

	for (int32 i = 0; i < 60; ++i) // one more broadphase cycle
	{
		Sub->Tick(Step);
	}
	TestTrue(TEXT("E7.f destroyed actor never re-pairs after refresh"),
		!AnyPairIdContains(Sub->GetContactPairIds(), TEXT("RuneE7_Src3")));
	TestTrue(TEXT("E7.f pair count stable after refresh"),
		Sub->GetActivePairCount() == PairsBefore - 1);
	UE_LOG(LogTemp, Warning,
		TEXT("[R2E] E7.f destroy cleanup done: pairs %d -> %d, registered %d -> %d"),
		PairsBefore, Sub->GetActivePairCount(), BaseRegistered + 10,
		Sub->GetRegisteredComponentCount());

	// --- teardown: everything back to the pre-test baseline ---------------
	if (IsValid(SoloA)) SoloA->Destroy();
	if (IsValid(DeadB)) DeadB->Destroy();
	if (IsValid(HotC)) HotC->Destroy();
	if (IsValid(Src2)) Src2->Destroy();
	if (IsValid(Live2)) Live2->Destroy();
	if (IsValid(Dead2)) Dead2->Destroy();
	if (IsValid(SrcDead2b)) SrcDead2b->Destroy();
	if (IsValid(Live2b)) Live2b->Destroy();
	if (IsValid(Rec3)) Rec3->Destroy();

	TestEqual(TEXT("E7: registration returns to pre-test baseline"),
		Sub->GetRegisteredComponentCount(), BaseRegistered);

	UE_LOG(LogTemp, Warning,
		TEXT("[R2E] SUMMARY: E7 death cleanup + finite test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
