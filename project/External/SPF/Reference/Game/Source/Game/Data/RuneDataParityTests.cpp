// DATA-1 baseline parity tests (руны + среда).
//
// Purpose: pin the CURRENT, canonical behavior of URuneEffects::ApplyRuneById
// (Runes/RuneEffects.cpp) and FEnvironmentState::GetHeatCapacity/GetConductivity
// (Runes/FieldState.h) against HARDCODED tables, independent of both the
// RuneTuning constants and the data assets. These tests pass on unchanged code
// and are the regression gate for the DATA-1 refactor that moves the numbers
// into URuneData / UMaterialData: once production reads the assets, these tests
// must stay green (identical behavior), per MASTER-PLAN DATA-1.
//
// Schema gap history (DATA-1 report): URuneData originally carried no
// effect-parameter fields. F1 added URuneData::EffectScalars (seeded from
// docs/data/runes.csv); RuneEffectParity now ALSO pins asset scalars against the
// RuneTuning constants (all 44 runes, all channels). UMaterialData's
// HeatCapacity/ThermalConductivity are physical SI values. F2a (LOG-17) landed the
// SI normalization: gameplay coefficients derive from EnvNorm SI references
// (FieldState.h) against the Stone anchor; these pins were consciously rebalanced
// to the SI deltas (docs/data/SI-delta-table.md), Stone 1.0/0.1 unchanged.
//
// Unity-build discipline (AGENTS §3): helpers live in a uniquely-named namespace
// with RuneDataParity* prefixes; no file-scope `using namespace`.

#include "Runes/RuneEffects.h"
#include "Runes/FieldState.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"

#include "Data/RuneDataRegistry.h"
#include "Data/RuneEffectScalarParity.h"
#include "Data/MaterialData.h"
#include "Runes/RuneShallowWaterSubsystem.h"

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Math/RandomStream.h"

namespace RuneDataParityTests
{
	// Additive per-channel deltas at Magnitude = 1. Values are the canonical
	// numbers hardcoded here ON PURPOSE (parity against a hardcoded table, not
	// against RuneTuning). Velocity is a scalar applied along the field direction.
	struct FRuneParityDelta
	{
		float Temperature = 0.f;
		float LightFlux = 0.f;
		float Entropy = 0.f;
		float LifeForce = 0.f;
		float DeathForce = 0.f;
		float Memory = 0.f;
		float Resistance = 0.f;
		float SpaceDistortion = 0.f;
		float Void = 0.f;
		float TimeRate = 0.f;
		float Charge = 0.f;
		float GravityZ = 0.f;   // subtracted from Gravity.Z
		float Velocity = 0.f;   // added along the direction
	};

	// Distinctive baseline so every channel delta is observable and no value
	// coincides with a default. ApplyRuneById does NOT clamp, so exact arithmetic
	// holds even when a normalized channel leaves [0,1].
	static FFieldState RuneDataParityBaseline()
	{
		FFieldState S;
		S.Temperature = 300.f;
		S.ThermalShock = 0.f;
		S.bThermalShockRequested = false;
		S.ThermalShockMultiplier = 1.f;
		S.Charge = 7.f;
		S.Velocity = FVector(1.f, 0.f, 0.f); // +X so direction is trivially +X
		S.MagneticField = FVector::ZeroVector;
		S.ElectricPotential = 0.f;
		S.Gravity = FVector(0.f, 0.f, -9.81f);
		S.LightFlux = 5.f;
		S.Entropy = 0.4f;
		S.LifeForce = 0.3f;
		S.DeathForce = 0.6f;
		S.Void = 1.f;
		S.TimeRate = 1.f;
		S.Resistance = 0.2f;
		S.Memory = 0.1f;
		S.SpaceDistortion = 0.05f;
		return S;
	}

	static FRuneParityDelta RuneDataParityDeltaFor(ERuneId Id)
	{
		FRuneParityDelta D;
		switch (Id)
		{
		case ERuneId::Fehu:      D.Temperature = 100.f; D.LightFlux = 50.f; break;
		case ERuneId::Isa:       D.Temperature = -100.f; D.Entropy = 0.02f; break;
		case ERuneId::Raidho:    D.Velocity = 10.f; break;
		case ERuneId::Uruz:      D.LifeForce = 0.1f; break;
		case ERuneId::Ansuz:     D.Memory = 0.1f; break;
		case ERuneId::Gebo:      D.GravityZ = 5.f; break;
		case ERuneId::Wunjo:     D.Entropy = -0.02f; D.LightFlux = 30.f; break;
		case ERuneId::Hagalaz:   D.Entropy = 0.05f; D.Velocity = 20.f; break;
		case ERuneId::Nauthiz:   D.Resistance = 0.1f; break;
		case ERuneId::Jera:      D.TimeRate = 0.25f; break;
		case ERuneId::Eihwaz:    D.Resistance = 0.15f; break;
		case ERuneId::Algiz:     D.Resistance = 0.12f; D.LifeForce = 0.08f; break;
		case ERuneId::Sowilo:    D.LightFlux = 40.f; D.Memory = 0.06f; break;
		case ERuneId::Tiwaz:     D.Resistance = 0.1f; D.Velocity = 15.f; break;
		case ERuneId::Berkana:   D.LifeForce = 0.15f; break;
		case ERuneId::Ehwaz:     D.SpaceDistortion = 0.08f; break;
		case ERuneId::Mannaz:    D.Memory = 0.15f; break;
		case ERuneId::Laguz:     D.Velocity = 12.f; break;
		case ERuneId::Inguz:     D.LifeForce = 0.12f; break;
		case ERuneId::Dagaz:     D.TimeRate = 0.2f; break;
		case ERuneId::Othala:    D.Memory = 0.2f; break;
		case ERuneId::Wyrd:      D.Void = 0.3f; break;
		case ERuneId::Anaerobic: D.DeathForce = 0.15f; break;
		case ERuneId::Chronos:   D.TimeRate = 0.5f; break;
		case ERuneId::Kairos:    D.TimeRate = -0.25f; break;
		case ERuneId::Entropia:  D.Entropy = 0.1f; break;
		case ERuneId::Synthesis: D.Entropy = -0.1f; break;
		case ERuneId::Aether:    D.SpaceDistortion = 0.15f; break;
		case ERuneId::Anima:     D.LifeForce = 0.2f; break;
		case ERuneId::Physis:    D.LifeForce = 0.25f; break;
		case ERuneId::Logos:     D.Memory = 0.3f; break;
		case ERuneId::Chaos:     D.Entropy = 0.15f; D.SpaceDistortion = 0.15f; break;
		case ERuneId::Cosmos:    D.Entropy = -0.15f; break;
		case ERuneId::Zoe:       D.LifeForce = 0.35f; break;
		case ERuneId::Thanatos:  D.DeathForce = 0.3f; break;
		case ERuneId::Antagonia: D.Entropy = 0.12f; D.Velocity = 25.f; break;
		case ERuneId::Akasha:    D.Memory = 0.4f; D.TimeRate = 0.3f; break;
		case ERuneId::TheOne:
			D.Temperature = 10.f; D.Charge = 5.f; D.LightFlux = 10.f; D.Entropy = 0.02f;
			D.LifeForce = 0.05f; D.DeathForce = 0.05f; D.Void = 0.05f; D.TimeRate = 0.05f;
			D.Resistance = 0.05f; D.Memory = 0.05f; D.SpaceDistortion = 0.05f;
			D.Velocity = 5.f; D.GravityZ = 1.f; break;
		case ERuneId::Spark:     D.Charge = 25.f; break;
		case ERuneId::Scale:     D.Resistance = 0.25f; break;
		case ERuneId::Claw:      D.Velocity = 30.f; break;
		case ERuneId::Eye:       D.Memory = 0.3f; break;
		// Balance and Perthro are handled separately (relaxation / randomness).
		default: break;
		}
		return D;
	}

	// Expected state for the additive/velocity runes (all except Balance/Perthro).
	// Baseline velocity is +X, so the direction is +X and the velocity delta is
	// (Velocity*M, 0, 0).
	static FFieldState RuneDataParityExpected(ERuneId Id, const FFieldState& Base, float M)
	{
		FFieldState E = Base;
		const FRuneParityDelta D = RuneDataParityDeltaFor(Id);
		E.Temperature += D.Temperature * M;
		E.LightFlux += D.LightFlux * M;
		E.Entropy += D.Entropy * M;
		E.LifeForce += D.LifeForce * M;
		E.DeathForce += D.DeathForce * M;
		E.Memory += D.Memory * M;
		E.Resistance += D.Resistance * M;
		E.SpaceDistortion += D.SpaceDistortion * M;
		E.Void += D.Void * M;
		E.TimeRate += D.TimeRate * M;
		E.Charge += D.Charge * M;
		E.Gravity.Z -= D.GravityZ * M;
		E.Velocity += FVector(D.Velocity * M, 0.f, 0.f);
		return E;
	}

	// Balance relaxes LifeForce/DeathForce/Entropy toward 0.5 at rate 0.5*M.
	static FFieldState RuneDataParityExpectedBalance(const FFieldState& Base, float M)
	{
		FFieldState E = Base;
		E.LifeForce += (0.5f - Base.LifeForce) * 0.5f * M;
		E.DeathForce += (0.5f - Base.DeathForce) * 0.5f * M;
		E.Entropy += (0.5f - Base.Entropy) * 0.5f * M;
		return E;
	}

	// Field-by-field diff; returns a human-readable list of mismatches (empty = equal).
	static FString RuneDataParityDiff(const FFieldState& A, const FFieldState& B, float Tol)
	{
		FString Out;
		auto Feq = [Tol](float X, float Y) { return FMath::Abs(X - Y) <= Tol; };
		auto Check = [&Out, &Feq](float X, float Y, const TCHAR* Name)
		{
			if (!Feq(X, Y)) { Out += FString::Printf(TEXT(" %s(%g!=%g)"), Name, X, Y); }
		};
		auto CheckVec = [&Out, Tol](const FVector& X, const FVector& Y, const TCHAR* Name)
		{
			if (!X.Equals(Y, Tol)) { Out += FString::Printf(TEXT(" %s(%s!=%s)"), Name, *X.ToString(), *Y.ToString()); }
		};
		Check(A.Temperature, B.Temperature, TEXT("Temperature"));
		Check(A.ThermalShock, B.ThermalShock, TEXT("ThermalShock"));
		if (A.bThermalShockRequested != B.bThermalShockRequested) { Out += TEXT(" bThermalShockRequested"); }
		Check(A.ThermalShockMultiplier, B.ThermalShockMultiplier, TEXT("ThermalShockMultiplier"));
		Check(A.Charge, B.Charge, TEXT("Charge"));
		CheckVec(A.Velocity, B.Velocity, TEXT("Velocity"));
		CheckVec(A.MagneticField, B.MagneticField, TEXT("MagneticField"));
		Check(A.ElectricPotential, B.ElectricPotential, TEXT("ElectricPotential"));
		CheckVec(A.Gravity, B.Gravity, TEXT("Gravity"));
		Check(A.LightFlux, B.LightFlux, TEXT("LightFlux"));
		Check(A.Entropy, B.Entropy, TEXT("Entropy"));
		Check(A.LifeForce, B.LifeForce, TEXT("LifeForce"));
		Check(A.DeathForce, B.DeathForce, TEXT("DeathForce"));
		Check(A.Void, B.Void, TEXT("Void"));
		Check(A.TimeRate, B.TimeRate, TEXT("TimeRate"));
		Check(A.Resistance, B.Resistance, TEXT("Resistance"));
		Check(A.Memory, B.Memory, TEXT("Memory"));
		Check(A.SpaceDistortion, B.SpaceDistortion, TEXT("SpaceDistortion"));
		return Out;
	}

	static FString RuneDataParityRuneName(ERuneId Id)
	{
		if (const UEnum* Enum = StaticEnum<ERuneId>())
		{
			return Enum->GetNameStringByValue(static_cast<int64>(Id));
		}
		return FString::FromInt(static_cast<int32>(Id));
	}
}

// ---------------------------------------------------------------------------
// Game.Data.RuneEffectParity — all 44 runes, exact field deltas vs hardcoded table.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneEffectParityTest,
	"Game.Data.RuneEffectParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneEffectParityTest::RunTest(const FString& Parameters)
{
	using namespace RuneDataParityTests; // scoped to this function only (not file scope)

	const float Tol = 1e-4f;
	const int32 RuneCount = static_cast<int32>(ERuneId::Eye) + 1;
	TestEqual(TEXT("44 canonical runes"), RuneCount, 44);

	const float Magnitudes[] = { 1.0f, 2.5f };

	for (int32 Index = 0; Index < RuneCount; ++Index)
	{
		const ERuneId Id = static_cast<ERuneId>(Index);
		const FString Name = RuneDataParityRuneName(Id);

		if (Id == ERuneId::Perthro)
		{
			// Random per-cast factor in [0.75, 1.25); nominal Memory delta 0.08.
			// Pin the exact seeded sequence where the CI seam is available,
			// otherwise pin the bounds + nominal window.
#if WITH_DEV_AUTOMATION_TESTS
			URuneEffects::SetPerthroTestSeed(1234);
			FRandomStream Stream;
			Stream.Initialize(1234);
			for (int32 Draw = 0; Draw < 8; ++Draw)
			{
				const float M = (Draw % 2 == 0) ? 1.0f : 2.5f;
				const float Fraction = Stream.FRand();
				const float Factor = 1.0f + (2.0f * Fraction - 1.0f) * 0.25f;
				FFieldState S = RuneDataParityBaseline();
				URuneEffects::ApplyRuneById(Id, S, M);
				FFieldState E = RuneDataParityBaseline();
				E.Memory += 0.08f * M * Factor;
				const FString Diff = RuneDataParityDiff(S, E, Tol);
				TestTrue(*FString::Printf(TEXT("Perthro seeded draw %d M=%g%s"), Draw, M, *Diff),
					Diff.IsEmpty());
			}
			URuneEffects::ClearPerthroTestSeed();
#else
			for (int32 Draw = 0; Draw < 32; ++Draw)
			{
				FFieldState S = RuneDataParityBaseline();
				URuneEffects::ApplyRuneById(Id, S, 1.0f);
				const float Delta = S.Memory - 0.1f;
				TestTrue(TEXT("Perthro delta within [0.06,0.10]"),
					Delta >= 0.06f - 1e-5f && Delta <= 0.10f + 1e-5f);
			}
#endif
			continue;
		}

		for (float M : Magnitudes)
		{
			FFieldState S = RuneDataParityBaseline();
			URuneEffects::ApplyRuneById(Id, S, M);

			const FFieldState E = (Id == ERuneId::Balance)
				? RuneDataParityExpectedBalance(RuneDataParityBaseline(), M)
				: RuneDataParityExpected(Id, RuneDataParityBaseline(), M);

			const FString Diff = RuneDataParityDiff(S, E, Tol);
			TestTrue(*FString::Printf(TEXT("%s M=%g mismatch:%s"), *Name, M, *Diff),
				Diff.IsEmpty());
		}
	}

	// Unknown id is a no-op (default branch).
	{
		FFieldState S = RuneDataParityBaseline();
		URuneEffects::ApplyRuneById(static_cast<ERuneId>(255), S, 1.0f);
		const FString Diff = RuneDataParityDiff(S, RuneDataParityBaseline(), Tol);
		TestTrue(*FString::Printf(TEXT("unknown id no-op:%s"), *Diff), Diff.IsEmpty());
	}

	// Velocity direction fallback: zero velocity -> +X.
	{
		FFieldState S = RuneDataParityBaseline();
		S.Velocity = FVector::ZeroVector;
		URuneEffects::ApplyRuneById(ERuneId::Raidho, S, 1.0f);
		TestTrue(TEXT("zero-velocity fallback pushes +X"),
			S.Velocity.Equals(FVector(10.f, 0.f, 0.f), Tol));
	}

	// Velocity direction follows the existing velocity (3,4,0) -> (0.6,0.8,0).
	{
		FFieldState S = RuneDataParityBaseline();
		S.Velocity = FVector(3.f, 4.f, 0.f);
		URuneEffects::ApplyRuneById(ERuneId::Raidho, S, 1.0f);
		TestTrue(TEXT("diagonal velocity adds along normalized direction"),
			S.Velocity.Equals(FVector(3.f + 6.f, 4.f + 8.f, 0.f), Tol));
	}

	// ApplyRuneById does not clamp normalized channels (Zoe at M=2.5 exceeds 1).
	{
		FFieldState S = RuneDataParityBaseline();
		URuneEffects::ApplyRuneById(ERuneId::Zoe, S, 2.5f);
		TestTrue(TEXT("no clamping inside ApplyRuneById"),
			FMath::IsNearlyEqual(S.LifeForce, 0.3f + 0.35f * 2.5f, Tol));
	}

	// DATA-1/F1: asset-side parity. URuneData::EffectScalars must equal the
	// RuneTuning constants for ALL 44 runes and ALL channels (absent key == 0).
	// This is the gate that fails when the rune generator's save is skipped
	// (D5 dirty trap) or when a reimport drops scalar data.
	{
		int32 ColumnCount = 0;
		const F1RuneScalarParity::FCsvColumn* Columns = F1RuneScalarParity::CsvColumns(ColumnCount);
		int32 ScalarMismatches = 0;
		for (int32 Index = 0; Index < RuneCount; ++Index)
		{
			const ERuneId Id = static_cast<ERuneId>(Index);
			const URuneData* Asset = URuneDataRegistry::GetRuneData(Id);
			if (!Asset)
			{
				++ScalarMismatches;
				AddError(FString::Printf(TEXT("asset scalars: no asset for rune %d"), Index));
				continue;
			}
			const TMap<FName, float> Expected = F1RuneScalarParity::ExpectedScalars(Id);
			for (int32 c = 0; c < ColumnCount; ++c)
			{
				const float ExpectedValue = Expected.FindRef(FName(Columns[c].Key));
				const float AssetValue = F1RuneScalarParity::AssetScalar(Asset, Columns[c].Key);
				if (FMath::Abs(AssetValue - ExpectedValue) > Tol)
				{
					++ScalarMismatches;
					if (ScalarMismatches <= 20)
					{
						AddError(FString::Printf(TEXT("asset scalars %s.%s: asset %g != RuneTuning %g"),
							*RuneDataParityRuneName(Id), Columns[c].Key, AssetValue, ExpectedValue));
					}
				}
			}
		}
		TestEqual(TEXT("asset EffectScalars == RuneTuning (44 runes, all channels)"), ScalarMismatches, 0);
	}

	return true;
}

// ---------------------------------------------------------------------------
// Game.Data.EnvironmentParity — heat capacity / conductivity for all 10 material
// types, plus ApplyMaterialDefaults, vs SI-normalized coefficients (F2a/LOG-17).
// Pins consciously rebalanced from the legacy hardcoded table to the EnvNorm SI
// deltas (docs/data/SI-delta-table.md); Stone 1.0/0.1 is the unchanged anchor.
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnvironmentParityTest,
	"Game.Data.EnvironmentParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnvironmentParityTest::RunTest(const FString& Parameters)
{
	const float Tol = 1e-6f;

	struct FEnvRow { EMaterialType Type; float HeatCapacity; float Conductivity; };
	// F2a/LOG-17 SI rebalance: HC = (rho*cp)/(rho*cp)_Granite, Cond = 0.1*kth/kth_Granite.
	// Literals computed offline from materials.csv representatives (Oak:1550,
	// Iron:407, Water:3031 cp_l, Bioluminescent:4203, Quartz:3245, Air=MakeAirProfile
	// per LOG-18, Loam:1324, Cotton:2563, Bread:2968) — independent of EnvNorm code.
	const FEnvRow Rows[] = {
		{ EMaterialType::Stone,   1.0f,        0.1f     }, // anchor, unchanged
		{ EMaterialType::Wood,    0.631530f,   0.007f   },
		{ EMaterialType::Metal,   1.964423f,   3.2f     },
		{ EMaterialType::Water,   2.031017f,   0.024f   },
		{ EMaterialType::Flesh,   1.612965f,   0.016f   },
		{ EMaterialType::Crystal, 0.611352f,   0.26f    },
		{ EMaterialType::Air,     0.00058084f, 0.00104f },
		// Soil/Fiber/Food no longer fall through: dedicated SI references.
		{ EMaterialType::Soil,    0.765280f,   0.02f    },
		{ EMaterialType::Fiber,   1.034677f,   0.0016f  },
		{ EMaterialType::Food,    0.257670f,   0.0024f  },
	};

	for (const FEnvRow& Row : Rows)
	{
		FEnvironmentState Env;
		Env.Material = Row.Type;
		// Humidity must NOT be folded into these getters (it is applied by the
		// solver / FRunePhysicsProfile, not here). Pin that independence.
		Env.Humidity = 0.7f;

		const FString Label = FString::Printf(TEXT("material %d"), static_cast<int32>(Row.Type));
		TestEqual(*(Label + TEXT(" heat capacity")), Env.GetHeatCapacity(), Row.HeatCapacity, Tol);
		TestEqual(*(Label + TEXT(" conductivity")), Env.GetConductivity(), Row.Conductivity, Tol);
	}

	// ApplyMaterialDefaults: canonical brittleness / fracture threshold for the
	// four handled types; all other types leave the fields untouched.
	struct FDefaultRow { EMaterialType Type; float Fracture; float Brittleness; bool bChanged; };
	const FDefaultRow Defaults[] = {
		{ EMaterialType::Wood,    30.f,  0.3f, true  },
		{ EMaterialType::Stone,   50.f,  0.8f, true  },
		{ EMaterialType::Metal,   120.f, 0.6f, true  },
		{ EMaterialType::Water,   999.f, 0.0f, true  },
		{ EMaterialType::Flesh,   0.f,   0.f,  false },
		{ EMaterialType::Crystal, 0.f,   0.f,  false },
		{ EMaterialType::Air,     0.f,   0.f,  false },
		{ EMaterialType::Soil,    0.f,   0.f,  false },
		{ EMaterialType::Fiber,   0.f,   0.f,  false },
		{ EMaterialType::Food,    0.f,   0.f,  false },
	};

	for (const FDefaultRow& Row : Defaults)
	{
		FEnvironmentState Env;
		Env.Material = Row.Type;
		// Sentinel values to detect whether ApplyMaterialDefaults touched them.
		Env.FractureThreshold = 777.f;
		Env.MaterialBrittleness = 0.123f;
		Env.ApplyMaterialDefaults();

		const FString Label = FString::Printf(TEXT("defaults material %d"), static_cast<int32>(Row.Type));
		if (Row.bChanged)
		{
			TestEqual(*(Label + TEXT(" fracture threshold")), Env.FractureThreshold, Row.Fracture, Tol);
			TestEqual(*(Label + TEXT(" brittleness")), Env.MaterialBrittleness, Row.Brittleness, Tol);
		}
		else
		{
			TestEqual(*(Label + TEXT(" fracture untouched")), Env.FractureThreshold, 777.f, Tol);
			TestEqual(*(Label + TEXT(" brittleness untouched")), Env.MaterialBrittleness, 0.123f, Tol);
		}
	}

	// F2a round trip: FromMaterial -> ToEnvironmentState preserves identity, raw
	// SI-normalized coefficients (via overrides) and the SI calibration trio.
	for (const FEnvRow& Row : Rows)
	{
		const FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(Row.Type, 0.4f);
		const FEnvironmentState Env = Profile.ToEnvironmentState();
		const FString Label = FString::Printf(TEXT("roundtrip material %d"), static_cast<int32>(Row.Type));
		TestTrue(*(Label + TEXT(" identity")), Env.Material == Row.Type);
		TestEqual(*(Label + TEXT(" humidity")), Env.Humidity, 0.4f, Tol);
		TestEqual(*(Label + TEXT(" heat capacity preserved")), Env.GetHeatCapacity(), Profile.HeatCapacity, Tol);
		TestEqual(*(Label + TEXT(" conductivity preserved")), Env.GetConductivity(), Profile.Conductivity, Tol);
		TestEqual(*(Label + TEXT(" SI density")), Env.DensityKgPerM3, Profile.DensityKgPerM3, Tol);
		TestEqual(*(Label + TEXT(" SI cp")), Env.SpecificHeatJPerKgK, Profile.SpecificHeatJPerKgK, Tol);
		TestEqual(*(Label + TEXT(" SI kth")), Env.ConductivityWPerMK, Profile.ConductivityWPerMK, Tol);
		// Profile coefficients equal the SI pins (dry; humidity NOT folded in).
		TestEqual(*(Label + TEXT(" profile HC == pin")), Profile.HeatCapacity, Row.HeatCapacity, Tol);
		TestEqual(*(Label + TEXT(" profile Cond == pin")), Profile.Conductivity, Row.Conductivity, Tol);
		TestEqual(*(Label + TEXT(" dry effective HC")), Profile.GetEffectiveHeatCapacity(),
			FMath::Max(RunePhysicsTuning::HeatCapacityFloor, Row.HeatCapacity), Tol);
	}

	// Override seam: an authored coefficient survives ToEnvironmentState verbatim.
	{
		FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.0f);
		Profile.HeatCapacity = 2.5f;
		Profile.Conductivity = 0.3f;
		const FEnvironmentState Env = Profile.ToEnvironmentState();
		TestEqual(TEXT("override heat capacity"), Env.GetHeatCapacity(), 2.5f, Tol);
		TestEqual(TEXT("override conductivity"), Env.GetConductivity(), 0.3f, Tol);
	}

	// WATER-2-LEDGER / WATER-2-LEDGER-D: docs/data/materials.csv is the single source
	// for the EnvNorm triplets AND Water latent_fusion (the SPH ledger pin). Read the
	// CSV here - do not trust the constexpr. Every EnvNorm::ReferenceFor case except
	// Air (no CSV row, LOG-18: MakeAirProfile constants) is pinned to its
	// representative CSV row named in FieldState.h:59-62.
	{
		const FString CsvPath = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
		FString Content;
		TestTrue(TEXT("materials.csv readable"), FFileHelper::LoadFileToString(Content, *CsvPath));
		TArray<FString> Lines;
		Content.ParseIntoArrayLines(Lines, true);
		TestTrue(TEXT("materials.csv has rows"), Lines.Num() >= 2);
		TArray<FString> Header;
		Lines[0].ParseIntoArray(Header, TEXT(","), false);

		auto RuneDataParity_FindCsvRow = [&Lines, &Header](const FString& Id, TMap<FString, FString>& OutRow) -> bool
		{
			for (int32 i = 1; i < Lines.Num(); ++i)
			{
				TArray<FString> Cells;
				Lines[i].ParseIntoArray(Cells, TEXT(","), false);
				if (Cells.Num() == Header.Num() && Cells[0] == Id)
				{
					for (int32 c = 0; c < Header.Num(); ++c) { OutRow.Add(Header[c], Cells[c]); }
					return true;
				}
			}
			return false;
		};

		// Representative CSV row per material type (FieldState.h:59-62). Water is
		// liquid at 293 K -> specific_heat_liquid; all others take specific_heat_solid.
		struct FCsvRefRow { EMaterialType Type; const TCHAR* CsvId; const TCHAR* CpColumn; };
		const FCsvRefRow CsvRefs[] = {
			{ EMaterialType::Stone,   TEXT("Granite"),        TEXT("specific_heat_solid")  },
			{ EMaterialType::Wood,    TEXT("Oak"),            TEXT("specific_heat_solid")  },
			{ EMaterialType::Metal,   TEXT("Iron"),           TEXT("specific_heat_solid")  },
			{ EMaterialType::Water,   TEXT("Water"),          TEXT("specific_heat_liquid") },
			{ EMaterialType::Flesh,   TEXT("Bioluminescent"), TEXT("specific_heat_solid")  },
			{ EMaterialType::Crystal, TEXT("Quartz"),         TEXT("specific_heat_solid")  },
			{ EMaterialType::Soil,    TEXT("Loam"),           TEXT("specific_heat_solid")  },
			{ EMaterialType::Fiber,   TEXT("Cotton"),         TEXT("specific_heat_solid")  },
			{ EMaterialType::Food,    TEXT("Bread"),          TEXT("specific_heat_solid")  },
		};

		TMap<FString, FString> WaterRow;
		for (const FCsvRefRow& CsvRef : CsvRefs)
		{
			TMap<FString, FString> Row;
			const FString Label = FString::Printf(TEXT("CSV row id=%s"), CsvRef.CsvId);
			const bool bFound = RuneDataParity_FindCsvRow(CsvRef.CsvId, Row);
			TestTrue(*Label, bFound);
			if (!bFound) { continue; }
			if (CsvRef.Type == EMaterialType::Water) { WaterRow = Row; }

			const float CsvDensity = FCString::Atof(*Row[TEXT("density")]);
			const float CsvCp = FCString::Atof(*Row[CsvRef.CpColumn]);
			const float CsvKth = FCString::Atof(*Row[TEXT("kth")]);
			const EnvNorm::FSiReference& Si = EnvNorm::ReferenceFor(CsvRef.Type);

			// Relative tolerance 1e-6: any CSV <-> constexpr drift must be caught.
			const float DTol = 1e-6f * FMath::Max(FMath::Abs(CsvDensity), FMath::Abs(Si.DensityKgPerM3));
			const float CTol = 1e-6f * FMath::Max(FMath::Abs(CsvCp), FMath::Abs(Si.SpecificHeatJPerKgK));
			const float KTol = 1e-6f * FMath::Max(FMath::Abs(CsvKth), FMath::Abs(Si.ConductivityWPerMK));
			TestEqual(*(Label + TEXT(" density == ReferenceFor")), CsvDensity, Si.DensityKgPerM3, DTol);
			TestEqual(*(Label + TEXT(" cp == ReferenceFor")), CsvCp, Si.SpecificHeatJPerKgK, CTol);
			TestEqual(*(Label + TEXT(" kth == ReferenceFor")), CsvKth, Si.ConductivityWPerMK, KTol);

			// Sensitivity control: a 0.1% CSV drift MUST register as mismatch under
			// the same tolerance - proves the gate detects drift. Never fails here.
			TestTrue(*(Label + TEXT(" sensitivity 0.1% density drift is mismatch")),
				FMath::Abs(CsvDensity * 1.001f - Si.DensityKgPerM3) > DTol);
			TestTrue(*(Label + TEXT(" sensitivity 0.1% cp drift is mismatch")),
				FMath::Abs(CsvCp * 1.001f - Si.SpecificHeatJPerKgK) > CTol);
			TestTrue(*(Label + TEXT(" sensitivity 0.1% kth drift is mismatch")),
				FMath::Abs(CsvKth * 1.001f - Si.ConductivityWPerMK) > KTol);
		}

		// WATER-2-LEDGER pins stay: Water latent_fusion, ImportFromRow resolver and
		// the catalog resolver (materials.csv:3031).
		TestTrue(TEXT("CSV row id=Water found"), WaterRow.Num() > 0);
		if (WaterRow.Num() > 0)
		{
			const float CsvDensity = FCString::Atof(*WaterRow[TEXT("density")]);
			const float CsvCpL = FCString::Atof(*WaterRow[TEXT("specific_heat_liquid")]);
			const float CsvKth = FCString::Atof(*WaterRow[TEXT("kth")]);
			const float CsvLatent = FCString::Atof(*WaterRow[TEXT("latent_fusion")]);
			TestEqual(TEXT("CSV Water density == 1000"), CsvDensity, 1000.f, Tol);
			TestEqual(TEXT("CSV Water cp_liquid == 4217"), CsvCpL, 4217.f, Tol);
			TestEqual(TEXT("CSV Water kth == 0.6"), CsvKth, 0.6f, Tol);
			TestEqual(TEXT("CSV Water latent_fusion == 350016"), CsvLatent, 350016.f, Tol);

			const EnvNorm::FSiReference& Si = EnvNorm::ReferenceFor(EMaterialType::Water);
			TestEqual(TEXT("EnvNorm Water density == CSV density"), Si.DensityKgPerM3, CsvDensity, Tol);
			TestEqual(TEXT("EnvNorm Water cp == CSV cp_liquid"), Si.SpecificHeatJPerKgK, CsvCpL, Tol);
			TestEqual(TEXT("EnvNorm Water kth == CSV kth"), Si.ConductivityWPerMK, CsvKth, Tol);
			TestEqual(TEXT("facade catalog == EnvNorm Water density"),
				URuneShallowWaterSubsystem::CatalogWaterDensityKgM3(), Si.DensityKgPerM3, Tol);

			// Catalog resolver: UMaterialData::ImportFromRow carries latent_fusion
			// into the profile - the value the SPH freeze/thaw ledger uses.
			UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
			TestTrue(TEXT("Water ImportFromRow"), UMaterialData::ImportFromRow(Asset, WaterRow));
			TestEqual(TEXT("resolver asset latent_fusion == 350016"), Asset->LatentHeatFusion, 350016.f, Tol);
			TestEqual(TEXT("resolver profile LatentHeatFusion_JPerKg == 350016"),
				Asset->ToProfile().LatentHeatFusion_JPerKg, 350016.f, Tol);
		}
	}


	return true;
}
