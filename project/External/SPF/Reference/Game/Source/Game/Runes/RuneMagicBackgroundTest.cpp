// Mechanic 5 (MagicBackground weight) automation tests.
//
// Contract (user decision, epoch 118): the weight is derived from real
// physics via the project's existing heat-capacity model - no arbitrary
// coefficient - and the formula + assumptions are documented at
// RunePhysicsTuning::MagicBackgroundWeight (RunePhysicsTypes.h):
//
//   C_eff(MB) = C_eff(0) * (1 - ExcitationOccupancy * MB)
//   W_MB      = 1 / (1 - ExcitationOccupancy * MB)
//   ExcitationOccupancy = 0.5, MB in [0, 1] -> W in [1, 2]
//
// W is applied ONLY to the ambient-energy storage channels
// (Package.TemperatureDelta, Package.ChargeDelta) in
// URuneEffectSolver::BuildEffectPackage. Heal, kinetics, gravity and
// thermal shock are force/life channels and are NOT scaled.
//
// Neutrality (P9 acceptance): W(0) = 1.0 EXACTLY (IEEE identity:
// 1.0f / max(1.0f, 0.25f) = 1.0f), and FEnvironmentState defaults to
// MagicBackground = 0, so every existing exact-value solver/physics test
// is unchanged by construction.
//
// Tests:
//   T1 Weight_Formula       - exact W at MB 0 / 0.5 / 1, monotone, bounds.
//   T2 Neutral_By_Default   - W(0) == 1.0f bit-exact; default env has
//                             MagicBackground == 0; default-env package
//                             equals the explicit MB=0 package exactly.
//   T3 Scales_Storage_Only  - MB > 0 scales TemperatureDelta and
//                             ChargeDelta by exactly W; HealAmount,
//                             VelocityDelta, GravityDelta and
//                             ThermalShock are unchanged.
//   T4 NaN_Rejected         - non-finite MagicBackground rejects the
//                             package before any side effects.

#include "RuneEffectSolver.h"
#include "RunePhysicsTypes.h"
#include "RuneTypes.h"
#include "FieldState.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MagicBackgroundTest
{
	static FRune MakeRune(ERuneId Id, float Magnitude)
	{
		FRune R;
		R.Id = Id;
		R.Magnitude = Magnitude;
		R.Direction = FVector::ZeroVector;
		return R;
	}

	static TArray<FRune> Single(ERuneId Id, float Magnitude)
	{
		TArray<FRune> Chain;
		Chain.Add(MakeRune(Id, Magnitude));
		return Chain;
	}
}

// ---------------------------------------------------------------------------
// T1 Weight formula
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicBackgroundWeightFormulaTest,
	"Game.Runes.MagicBackground.Weight_Formula",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMagicBackgroundWeightFormulaTest::RunTest(const FString& Parameters)
{
	using namespace RunePhysicsTuning;

	TestEqual(TEXT("T1: ExcitationOccupancy is 0.5"),
		MagicBackgroundExcitationOccupancy, 0.5f, 1e-6f);

	// W(0) = 1 EXACTLY (neutrality anchor).
	TestTrue(TEXT("T1: W(0) == 1.0f bit-exact"),
		MagicBackgroundWeight(0.0f) == 1.0f);

	// W(0.5) = 1 / (1 - 0.25) = 4/3.
	TestEqual(TEXT("T1: W(0.5) == 4/3"),
		MagicBackgroundWeight(0.5f), 4.0f / 3.0f, 1e-6f);

	// W(1) = 1 / (1 - 0.5) = 2.
	TestEqual(TEXT("T1: W(1) == 2"),
		MagicBackgroundWeight(1.0f), 2.0f, 1e-6f);

	// Monotone non-decreasing over [0, 1].
	bool Monotone = true;
	float Prev = MagicBackgroundWeight(0.0f);
	for (int32 Step = 1; Step <= 20; ++Step)
	{
		const float W = MagicBackgroundWeight(Step / 20.0f);
		if (W < Prev - 1e-9f)
		{
			Monotone = false;
		}
		Prev = W;
	}
	TestTrue(TEXT("T1: W is monotone over [0,1]"), Monotone);

	// Bounds: W in [1, 2] across the domain.
	for (int32 Step = 0; Step <= 20; ++Step)
	{
		const float W = MagicBackgroundWeight(Step / 20.0f);
		TestTrue(FString::Printf(TEXT("T1: W(%d/20) in [1,2]"), Step),
			W >= 1.0f - 1e-9f && W <= 2.0f + 1e-9f);
	}

	// Out-of-domain inputs clamp into [0, 1].
	TestTrue(TEXT("T1: W(-1) clamps to W(0)"),
		FMath::IsNearlyEqual(MagicBackgroundWeight(-1.0f), MagicBackgroundWeight(0.0f), 1e-9f));
	TestTrue(TEXT("T1: W(2) clamps to W(1)"),
		FMath::IsNearlyEqual(MagicBackgroundWeight(2.0f), MagicBackgroundWeight(1.0f), 1e-9f));
	return true;
}

// ---------------------------------------------------------------------------
// T2 Neutral by default
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicBackgroundNeutralDefaultTest,
	"Game.Runes.MagicBackground.Neutral_By_Default",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMagicBackgroundNeutralDefaultTest::RunTest(const FString& Parameters)
{
	// Field default: a default-constructed environment carries no background.
	FEnvironmentState DefaultEnv;
	TestTrue(TEXT("T2: default MagicBackground is 0"),
		DefaultEnv.MagicBackground == 0.0f);

	// The physics profile round-trip preserves neutrality.
	FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.0f);
	FEnvironmentState FromProfile = Profile.ToEnvironmentState();
	TestTrue(TEXT("T2: profile round-trip keeps MagicBackground at 0"),
		FromProfile.MagicBackground == 0.0f);

	// Default-env package == explicit MB=0 package, exactly.
	const TArray<FRune> Chain = MagicBackgroundTest::Single(ERuneId::Fehu, 1.0f);

	FEnvironmentState EnvZero;
	EnvZero.MagicBackground = 0.0f;

	const FRuneEffectPackage PDefault = URuneEffectSolver::BuildEffectPackage(
		Chain, DefaultEnv, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PZero = URuneEffectSolver::BuildEffectPackage(
		Chain, EnvZero, FVector(1, 0, 0), 0.0f);

	TestTrue(TEXT("T2: default-env package valid"), PDefault.bValid);
	TestTrue(TEXT("T2: MB=0 package valid"), PZero.bValid);
	TestTrue(TEXT("T2: TemperatureDelta identical (W(0)=1 identity)"),
		PDefault.TemperatureDelta == PZero.TemperatureDelta);
	TestTrue(TEXT("T2: ChargeDelta identical (W(0)=1 identity)"),
		PDefault.ChargeDelta == PZero.ChargeDelta);

	// Neutrality in the applied numbers: Fehu 1 on dry Stone
	// (HC = 1.0, no humidity): 100 K field delta * 1.0 / 1.0 = 100 K.
	TestEqual(TEXT("T2: default TemperatureDelta is the pre-M5 value 100"),
		PDefault.TemperatureDelta, 100.0f, 1e-4f);
	return true;
}

// ---------------------------------------------------------------------------
// T3 Scales only the storage channels
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicBackgroundScalesStorageTest,
	"Game.Runes.MagicBackground.Scales_Storage_Only",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMagicBackgroundScalesStorageTest::RunTest(const FString& Parameters)
{
	const float MB = 0.6f;
	const float ExpectedW = 1.0f / (1.0f - 0.5f * MB); // 1/0.7

	FEnvironmentState Env;
	Env.MagicBackground = 0.0f;
	FEnvironmentState EnvMB;
	EnvMB.MagicBackground = MB;

	// Heat channel: Fehu 1 (dry Stone: HC = 1.0).
	const TArray<FRune> FehuChain = MagicBackgroundTest::Single(ERuneId::Fehu, 1.0f);
	const FRuneEffectPackage PFehu = URuneEffectSolver::BuildEffectPackage(
		FehuChain, Env, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PFehuMB = URuneEffectSolver::BuildEffectPackage(
		FehuChain, EnvMB, FVector(1, 0, 0), 0.0f);
	TestTrue(TEXT("T3: Fehu package valid"), PFehu.bValid && PFehuMB.bValid);
	TestEqual(TEXT("T3: TemperatureDelta scales by exactly W(0.6)"),
		PFehuMB.TemperatureDelta, PFehu.TemperatureDelta * ExpectedW, 1e-4f);

	// Charge channel: Spark 1 (+25).
	const TArray<FRune> SparkChain = MagicBackgroundTest::Single(ERuneId::Spark, 1.0f);
	const FRuneEffectPackage PSpark = URuneEffectSolver::BuildEffectPackage(
		SparkChain, Env, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PSparkMB = URuneEffectSolver::BuildEffectPackage(
		SparkChain, EnvMB, FVector(1, 0, 0), 0.0f);
	TestTrue(TEXT("T3: Spark package valid"), PSpark.bValid && PSparkMB.bValid);
	TestEqual(TEXT("T3: ChargeDelta scales by exactly W(0.6)"),
		PSparkMB.ChargeDelta, PSpark.ChargeDelta * ExpectedW, 1e-4f);

	// Heal channel: Uruz 1 (LifeForce +0.1 -> heal 10) is NOT scaled.
	const TArray<FRune> UruzChain = MagicBackgroundTest::Single(ERuneId::Uruz, 1.0f);
	const FRuneEffectPackage PUruz = URuneEffectSolver::BuildEffectPackage(
		UruzChain, Env, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PUruzMB = URuneEffectSolver::BuildEffectPackage(
		UruzChain, EnvMB, FVector(1, 0, 0), 0.0f);
	TestTrue(TEXT("T3: Uruz package valid"), PUruz.bValid && PUruzMB.bValid);
	TestEqual(TEXT("T3: HealAmount is NOT scaled by the background"),
		PUruzMB.HealAmount, PUruz.HealAmount, 1e-6f);

	// Kinetics channel: Raidho 1 (velocity +10 m/s along forward) is NOT scaled.
	const TArray<FRune> RaidhoChain = MagicBackgroundTest::Single(ERuneId::Raidho, 1.0f);
	const FRuneEffectPackage PRaidho = URuneEffectSolver::BuildEffectPackage(
		RaidhoChain, Env, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PRaidhoMB = URuneEffectSolver::BuildEffectPackage(
		RaidhoChain, EnvMB, FVector(1, 0, 0), 0.0f);
	TestTrue(TEXT("T3: Raidho package valid"), PRaidho.bValid && PRaidhoMB.bValid);
	TestTrue(TEXT("T3: VelocityDelta is NOT scaled by the background"),
		PRaidhoMB.VelocityDelta.Equals(PRaidho.VelocityDelta, 1e-6f));

	// Shock channel: Fehu+Isa+Fehu 1 (shock chain) ThermalShock is NOT scaled.
	TArray<FRune> ShockChain;
	ShockChain.Add(MagicBackgroundTest::MakeRune(ERuneId::Fehu, 1.0f));
	ShockChain.Add(MagicBackgroundTest::MakeRune(ERuneId::Isa, 1.0f));
	ShockChain.Add(MagicBackgroundTest::MakeRune(ERuneId::Fehu, 1.0f));
	const FRuneEffectPackage PShock = URuneEffectSolver::BuildEffectPackage(
		ShockChain, Env, FVector(1, 0, 0), 0.0f);
	const FRuneEffectPackage PShockMB = URuneEffectSolver::BuildEffectPackage(
		ShockChain, EnvMB, FVector(1, 0, 0), 0.0f);
	TestTrue(TEXT("T3: shock package valid"), PShock.bValid && PShockMB.bValid);
	TestEqual(TEXT("T3: ThermalShock is NOT scaled by the background"),
		PShockMB.ThermalShock, PShock.ThermalShock, 1e-6f);
	return true;
}

// ---------------------------------------------------------------------------
// T4 NaN rejection
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicBackgroundNaNRejectedTest,
	"Game.Runes.MagicBackground.NaN_Rejected",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMagicBackgroundNaNRejectedTest::RunTest(const FString& Parameters)
{
	const float NaN = FMath::Sqrt(-1.0f);
	FEnvironmentState EnvNaN;
	EnvNaN.MagicBackground = NaN;

	const TArray<FRune> Chain = MagicBackgroundTest::Single(ERuneId::Fehu, 1.0f);
	const FRuneEffectPackage P = URuneEffectSolver::BuildEffectPackage(
		Chain, EnvNaN, FVector(1, 0, 0), 0.0f);

	TestFalse(TEXT("T4: NaN MagicBackground rejects the package"), P.bValid);
	TestTrue(TEXT("T4: rejection reason names non-finite input"),
		P.RejectionReason.Contains(TEXT("non-finite")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
