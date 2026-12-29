// Feature 22 gate: shallow-water bridge. Verifies the facade exists, the GPU grid config
// applies, the MaterialStateComponent phase bridge (Liquid active / Solid stops / melt
// resumes), and that RegisterCastImpact is callable and routes honestly.
//
// HEADLESS BLOCKER (concrete, for the owner): automation runs -nullrhi
// (tools/ue/build_ue.ps1 line 58). UShallowWaterSubsystem::ShouldCreateSubsystem
// (Engine/Plugins/Experimental/WaterAdvanced/Source/WaterAdvanced/Private/ShallowWaterSubsystem.cpp:148)
// returns false when !FApp::CanEverRender(), so the sim subsystem is NOT created headless
// and RegisterCastImpact returns NoSim. A real registered wave additionally requires
// InitializeShallowWater to succeed (valid PlayerController + pawn + plugin MPC/NS/NDC
// assets, ShallowWaterSubsystem.cpp:260-386). Full real-wave verification needs an RHI
// editor run; this test asserts the documented headless contract instead of faking a wave.

#include "Misc/AutomationTest.h"

#include "RuneShallowWaterSubsystem.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "ShallowWaterSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneShallowWaterImpactTest,
	"Game.Runes.ShallowWaterImpact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneShallowWaterImpactTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("RuneShallowWater"));

	// The facade is a plain world subsystem (not render-gated): it must exist even headless.
	URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(World.Get());
	if (!TestNotNull(TEXT("rune shallow-water bridge subsystem"), Bridge))
	{
		return false;
	}

	// GPU grid config lands on the ShallowWaterSettings CDO (512 resolution) even headless.
	Bridge->ConfigureGrid(512, 2000.f);
	const UShallowWaterSettings* Settings = GetDefault<UShallowWaterSettings>();
	if (!TestNotNull(TEXT("shallow-water settings"), Settings))
	{
		return false;
	}
	TestEqual(TEXT("GPU grid resolution 512"), Settings->ShallowWaterSimParameters.ResolutionMaxAxis, 512);
	TestTrue(TEXT("world grid size positive"), Settings->ShallowWaterSimParameters.WorldGridSize > 0.f);

	// Phase bridge on a real MaterialStateComponent (water profile).
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* WaterActor = World.Get()->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("water actor"), WaterActor))
	{
		return false;
	}
	UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(WaterActor);
	Material->Profile = MakeWaterProfile();
	Material->Profile.Phase = EMaterialPhase::Liquid;
	WaterActor->AddInstanceComponent(Material);
	Material->RegisterComponent();

	Bridge->RegisterWaterBodyPhase(WaterActor);
	TestTrue(TEXT("Liquid phase keeps sim active"), Bridge->IsLiquidPhaseActive());

	Material->Profile.Phase = EMaterialPhase::Solid;
	TestTrue(TEXT("Solid (frozen) phase stops sim"), !Bridge->IsLiquidPhaseActive());
	TestTrue(TEXT("frozen water refuses cast impact (phase gate precedes sim lookup)"),
		URuneShallowWaterSubsystem::RegisterCastImpact(World.Get(), FVector::ZeroVector,
			FVector(0.f, 0.f, -100.f), 25.f) == ERuneWaterImpactResult::Frozen);

	Material->Profile.Phase = EMaterialPhase::Liquid;
	TestTrue(TEXT("melt back to Liquid re-activates sim"), Bridge->IsLiquidPhaseActive());

	// Argument validation is independent of the sim.
	TestTrue(TEXT("zero radius rejected"),
		URuneShallowWaterSubsystem::RegisterCastImpact(World.Get(), FVector::ZeroVector,
			FVector(0.f, 0.f, -100.f), 0.f) == ERuneWaterImpactResult::InvalidArgs);

	// Real-wave routing. Headless the sim is absent (documented blocker) -> NoSim, nothing
	// forwarded. With an RHI the API must be callable and forward when a wave is registered.
	UShallowWaterSubsystem* Sim = World.Get()->GetSubsystem<UShallowWaterSubsystem>();
	const ERuneWaterImpactResult Result = URuneShallowWaterSubsystem::RegisterCastImpact(
		World.Get(), FVector::ZeroVector, FVector(0.f, 0.f, -500.f), 30.f);
	if (Sim == nullptr)
	{
		TestTrue(TEXT("headless: sim absent -> NoSim (nullrhi blocker, ShallowWaterSubsystem.cpp:148)"),
			Result == ERuneWaterImpactResult::NoSim);
		TestEqual(TEXT("headless: no impact forwarded"), Bridge->GetForwardedImpactCount(), 0);
		AddWarning(TEXT("WaterAdvanced sim unavailable under -nullrhi: ShouldCreateSubsystem gates on FApp::CanEverRender (ShallowWaterSubsystem.cpp:148). Real-wave verification requires an RHI editor run with a player pawn."));
	}
	else
	{
		TestTrue(TEXT("impact API callable with sim present"),
			Result == ERuneWaterImpactResult::Registered
			|| Result == ERuneWaterImpactResult::NotInitialized
			|| Result == ERuneWaterImpactResult::NoWaterBody);
		if (Result == ERuneWaterImpactResult::Registered)
		{
			TestEqual(TEXT("real wave forwarded exactly once"), Bridge->GetForwardedImpactCount(), 1);
		}
	}
	return true;
}