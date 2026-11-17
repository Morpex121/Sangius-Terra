// P5b — voxel prototype verification (automation test, -game commandlet).
//
// Verifies ARuneVoxelBlock end-to-end through PRODUCTION paths only:
//   V1 Structural setup: spawn via the runtime factory (deferred spawn +
//      BeginPlay physics), solid visible, 27 cells hidden, not scattered.
//   V2 Sub-fracture cast is inert: a chain whose attenuated thermal shock
//      stays under the Stone threshold (50) leaves the block intact.
//   V3 Production fracture: URuneMatrix::CastChainAtActorDetailed on the
//      block (Step 3B path, Fehu+Isa+Fehu @ 1.0 => shock ~300) hides the
//      actor and reports damage via the destructible-prop branch.
//   V4 Scatter reaction: after UpdateVoxelReaction the 27 cells are visible,
//      detached, simulating with a launch velocity; solid hidden; actor
//      un-hidden; flags set; one-shot (second call changes nothing).
//   V5 Debris is physical: every cell carries a non-zero linear velocity
//      right after the scatter. ScatterVoxels uses SetPhysicsLinearVelocity
//      (engine chain: FBodyInstance::SetLinearVelocity -> ExecuteWrite ->
//      Chaos GameThreadAPI().SetV()), a direct game-thread state write that
//      GetPhysicsLinearVelocity (GameThreadAPI().V()) reads back in the same
//      frame, with no solver tick required.
//   V6 World hygiene: destroying the block returns the rune physics
//      subsystem to its baseline registered count (C2 lesson).
//
// Log markers used as cross-checks: "FRACTURED:" (production ApplyThermalShock
// destructible-prop branch), "[P5b] SCATTER" (reaction), "RUNECAST:" (3B cast).

#include "RuneVoxelBlock.h"
#include "RuneMatrix.h"
#include "RunePhysicsComponent.h"
#include "RunePhysicsWorldSubsystem.h"
#include "RuneTypes.h"
#include "HealthComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneP5b
{
	/** Finds the -game automation map world (the C2/D4 pattern). */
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

	/** Chain of three runes at the given magnitude. */
	static TArray<FRune> MakeChain(ERuneId A, ERuneId B, ERuneId C, float Magnitude)
	{
		TArray<FRune> Chain;
		FRune R1; R1.Id = A; R1.Magnitude = Magnitude;
		FRune R2; R2.Id = B; R2.Magnitude = Magnitude;
		FRune R3; R3.Id = C; R3.Magnitude = Magnitude;
		Chain.Add(R1);
		Chain.Add(R2);
		Chain.Add(R3);
		return Chain;
	}

	/** Builds a Fehu+Isa+Fehu chain at 1.0 (the guaranteed fracture chain). */
	static TArray<FRune> MakeFractureChain()
	{
		return MakeChain(ERuneId::Fehu, ERuneId::Isa, ERuneId::Fehu, 1.0f);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneVoxelPrototypeTest,
	"Game.Runes.P5b_VoxelPrototype.FractureScatter",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneVoxelPrototypeTest::RunTest(const FString& Parameters)
{
	using namespace RuneP5b;

	// --- Setup: automation game world + subsystem baseline ----------------
	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P5b: automation game world available"), World))
	{
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[P5b] world = %s (type %d)"),
		*World->GetName(), static_cast<int32>(World->WorldType));

	URunePhysicsWorldSubsystem* Sub =
		World->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("P5b: rune physics subsystem exists"), Sub))
	{
		return false;
	}

	// Warm-up + baseline (C2 pattern): one broadphase period of subsystem
	// ticks so the baseline reflects only the map's pre-existing actors.
	const float Step = 1.0f / 60.0f;
	for (int32 I = 0; I < 12; ++I)
	{
		Sub->Tick(Step);
	}
	const int32 BaseRegistered = Sub->GetRegisteredComponentCount();
	UE_LOG(LogTemp, Warning, TEXT("[P5b] baseline registered=%d"), BaseRegistered);

	// --- V1: structural setup via the runtime factory ---------------------
	// Far from the origin clusters of other tests (C2 used x=13000 bands).
	const FVector SpawnLocation(13000.0f, 9000.0f, 300.0f);
	ARuneVoxelBlock* Block = ARuneVoxelBlock::SpawnVoxelBlock(
		World, SpawnLocation, EMaterialType::Stone);
	if (!TestNotNull(TEXT("V1: voxel block spawned"), Block))
	{
		return false;
	}
	// The cast below logs RUNECAST/HIT/FRACTURED at Warning level.
	AddExpectedErrorPlain(TEXT("RUNECAST:"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("FRACTURED:"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5b] SCATTER"), EAutomationExpectedErrorFlags::Contains, 1);

	TestTrue(TEXT("V1: block has Step 3B physics component"),
		Block->FindComponentByClass<URunePhysicsComponent>() != nullptr);
	TestEqual(TEXT("V1: 27 voxel cells built"), Block->GetCellCount(), 27);
	TestFalse(TEXT("V1: not scattered yet"), Block->IsScattered());
	TestFalse(TEXT("V1: not fractured yet"), Block->WasFractured());
	TestFalse(TEXT("V1: solid mesh visible"), Block->IsSolidHidden());
	TestEqual(TEXT("V1: subsystem registered baseline + 1"),
		Sub->GetRegisteredComponentCount(), BaseRegistered + 1);
	for (int32 I = 0; I < Block->GetCellCount(); ++I)
	{
		if (Block->GetCellVelocity(I) != FVector::ZeroVector)
		{
			AddError(FString::Printf(
				TEXT("V1: cell %d already moving before any cast"), I));
			break;
		}
	}

	// --- V2: sub-threshold cast leaves the block intact --------------------
	// Isa+Isa+Isa @ 0.1: cools the block (singles/pairs temperature deltas)
	// but never sets bThermalShockRequested — only the Fehu<->Isa pair family
	// requests chain-wide shock evaluation — so ThermalShock stays 0 and the
	// cast cannot reach the fracture/damage branch.
	{
		FRuneCastContext Context;
		Context.CastDirection = FVector(1, 0, 0);
		const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(
			Block, MakeChain(ERuneId::Isa, ERuneId::Isa, ERuneId::Isa, 0.1f), Context);
		TestTrue(TEXT("V2: sub-threshold cast reports state change (cooling)"),
			Outcome.bStateChangeApplied);
		TestFalse(TEXT("V2: sub-threshold cast does NOT damage/fracture"),
			Outcome.bDamageApplied);
		TestFalse(TEXT("V2: block still visible"), Block->IsHidden());
		TestFalse(TEXT("V2: still not scattered"), Block->IsScattered());
	}

	// --- V3: production fracture cast --------------------------------------
	{
		FRuneCastContext Context;
		Context.CastDirection = FVector(1, 0, 0);
		Context.HitComponent = Block->FindComponentByClass<UStaticMeshComponent>();
		const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(
			Block, MakeFractureChain(), Context);
		TestTrue(TEXT("V3: fracture cast took the Step 3B physics path"),
			!Outcome.bLegacyPath);
		TestTrue(TEXT("V3: fracture cast applied damage (destructible-prop branch)"),
			Outcome.bDamageApplied);
		TestTrue(TEXT("V3: actor hidden by production fracture path"),
			Block->IsHidden());
		TestFalse(TEXT("V3: reaction not yet run"), Block->IsScattered());
	}

	// --- V4: scatter reaction (production tick body, called directly) ------
	Block->UpdateVoxelReaction();
	TestTrue(TEXT("V4: reaction observed fracture"), Block->WasFractured());
	TestTrue(TEXT("V4: reaction scattered"), Block->IsScattered());
	TestTrue(TEXT("V4: solid mesh hidden by scatter"), Block->IsSolidHidden());
	TestFalse(TEXT("V4: actor itself un-hidden (debris visible)"),
		Block->IsHidden());

	int32 MovingCells = 0;
	float MinSpeed = TNumericLimits<float>::Max();
	float MaxSpeed = 0.0f;
	for (int32 I = 0; I < Block->GetCellCount(); ++I)
	{
		const FVector Velocity = Block->GetCellVelocity(I);
		const float Speed = Velocity.Size();
		if (Speed > 0.0f)
		{
			++MovingCells;
			MinSpeed = FMath::Min(MinSpeed, Speed);
			MaxSpeed = FMath::Max(MaxSpeed, Speed);
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[P5b] V5: cell %d reports zero velocity after scatter"), I);
		}
	}
	UE_LOG(LogTemp, Warning,
		TEXT("[P5b] V5: %d/27 cells moving, speeds %d..%d cm/s"),
		MovingCells, static_cast<int32>(MinSpeed), static_cast<int32>(MaxSpeed));

	// One-shot property: a second tick must change nothing.
	Block->UpdateVoxelReaction();
	TestTrue(TEXT("V4: reaction is one-shot"), Block->IsScattered());
	TestTrue(TEXT("V4: cell count unchanged after second tick"),
		Block->GetCellCount() == 27);

	// --- V5: debris is physical --------------------------------------------
	// SetV wrote a launch velocity onto every cell's game-thread body state
	// (300..600 cm/s, direction never degenerate: normalize has an up-vector
	// fallback), and V() reads that state back without a solver tick — so all
	// 27 cells must report motion. Anything less is a real anomaly, not a
	// timing margin.
	TestEqual(TEXT("V5: all 27 cells moving after scatter"), MovingCells, 27);

	// --- V6: world hygiene (C2 lesson) -------------------------------------
	Block->Destroy();
	TestEqual(TEXT("V6: subsystem registered back at baseline"),
		Sub->GetRegisteredComponentCount(), BaseRegistered);

	UE_LOG(LogTemp, Warning, TEXT("[P5b] SUMMARY: voxel prototype test complete"));
	return true;
}

// P5b (2026-09-25 user-retest fix) — legacy-path debris verification: a
// PLAIN actor (map StaticMeshActor style: no RunePhysicsComponent, no
// HealthComponent) fractured through URuneMatrix::CastChainAtActorDetailed
// must not just vanish — the legacy destructible-prop branch now spawns
// voxel debris via ARuneVoxelBlock::SpawnFractureDebris. This is the exact
// user scenario (PIE, casting [Fehu][Isa][Fehu] at the pre-placed map cubes
// Cube_Wood/Stone/Metal in L_TestRoom, log lines "FRACTURED:
// StaticMeshActor_2 ... " with no RUNECAST line).
//   L1 Setup: plain StaticMeshActor spawned far from other test clusters.
//   L2 Legacy fracture: Fehu+Isa+Fehu @ 1.0 => ThermalShock 300 > Stone 50
//       (a mesh-less spawned actor keeps the default Stone environment).
//       Outcome.bLegacyPath true; FRACTURED logged (destructible-prop branch).
//   L3 Debris spawned: a scattered ARuneVoxelBlock exists at the corpse
//       location; actor hidden; root collision off (debris does not collide
//       with the invisible corpse).
//   L4 Debris is physical: 27/27 cells moving (same V5 contract).
//   L5 World hygiene: destroying the debris returns the subsystem baseline.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneVoxelLegacyDebrisTest,
	"Game.Runes.P5b_VoxelPrototype.LegacyPathDebris",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneVoxelLegacyDebrisTest::RunTest(const FString& Parameters)
{
	using namespace RuneP5b;

	// --- Setup: automation game world + subsystem baseline ----------------
	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P5bL: automation game world available"), World))
	{
		return false;
	}

	URunePhysicsWorldSubsystem* Sub =
		World->GetSubsystem<URunePhysicsWorldSubsystem>();
	if (!TestNotNull(TEXT("P5bL: rune physics subsystem exists"), Sub))
	{
		return false;
	}
	const float Step = 1.0f / 60.0f;
	for (int32 I = 0; I < 12; ++I)
	{
		Sub->Tick(Step);
	}
	const int32 BaseRegistered = Sub->GetRegisteredComponentCount();

	// --- L1: plain actor (the map-cube stand-in) ---------------------------
	// A plain AStaticMeshActor spawned through the generic factory has no
	// static mesh assigned, which the legacy path tolerates (it only reads
	// GetMaterial(0), null-safe) — but the fracture branch is reachable with
	// the default (Stone/EMaterialType 0) environment, same as the map cubes.
	// Spawn far from the voxel-block test cluster (x=13000 band, C2 pattern).
	const FVector LegacyLocation(13000.0f, -9000.0f, 300.0f);
	AStaticMeshActor* Plain = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), FTransform(LegacyLocation));
	if (!TestNotNull(TEXT("L1: plain StaticMeshActor spawned"), Plain))
	{
		return false;
	}
	TestNull(TEXT("L1: no RunePhysicsComponent (legacy path precondition)"),
		Plain->FindComponentByClass<URunePhysicsComponent>());
	TestNull(TEXT("L1: no HealthComponent (destructible-prop branch precondition)"),
		Plain->FindComponentByClass<UHealthComponent>());

	// --- L2: legacy fracture cast ------------------------------------------
	// The cast below logs FRACTURED (and now the debris markers) at Warning.
	AddExpectedErrorPlain(TEXT("FRACTURED:"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5b] SCATTER"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("[P5b] DEBRIS"), EAutomationExpectedErrorFlags::Contains, 1);

	{
		FRuneCastContext Context;
		Context.CastDirection = FVector(1, 0, 0);
		const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(
			Plain, MakeFractureChain(), Context);
		TestTrue(TEXT("L2: cast took the legacy path"), Outcome.bLegacyPath);
		TestTrue(TEXT("L2: damage/fracture reported"), Outcome.bDamageApplied);
		TestTrue(TEXT("L2: corpse hidden by production fracture path"),
			Plain->IsHidden());
	}

	// --- L3: debris spawned at the corpse location -------------------------
	ARuneVoxelBlock* Debris = nullptr;
	for (TActorIterator<ARuneVoxelBlock> It(World); It; ++It)
	{
		if (It->IsScattered() &&
			FVector::Dist(It->GetActorLocation(), LegacyLocation) < 200.0f)
		{
			Debris = *It;
			break;
		}
	}
	if (!TestNotNull(TEXT("L3: voxel debris block spawned at corpse location"), Debris))
	{
		return false;
	}
	TestTrue(TEXT("L3: debris already scattered (immediate, no tick wait)"),
		Debris->IsScattered());
	TestTrue(TEXT("L3: debris actor visible"), !Debris->IsHidden());
	UPrimitiveComponent* PlainRoot = Cast<UPrimitiveComponent>(Plain->GetRootComponent());
	TestTrue(TEXT("L3: corpse root collision disabled"),
		PlainRoot && PlainRoot->GetCollisionEnabled() == ECollisionEnabled::NoCollision);

	// --- L4: debris is physical (V5 contract) ------------------------------
	int32 MovingCells = 0;
	for (int32 I = 0; I < Debris->GetCellCount(); ++I)
	{
		if (Debris->GetCellVelocity(I).Size() > 0.0f)
		{
			++MovingCells;
		}
	}
	TestEqual(TEXT("L4: all 27 debris cells moving"), MovingCells, 27);

	// --- L5: world hygiene (C2 lesson) -------------------------------------
	Debris->Destroy();
	Plain->Destroy();
	TestEqual(TEXT("L5: subsystem registered back at baseline"),
		Sub->GetRegisteredComponentCount(), BaseRegistered);

	UE_LOG(LogTemp, Warning, TEXT("[P5b] SUMMARY: legacy-path debris test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
