#include "MaterialLabGameMode.h"

#include "Misc/AutomationTest.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"

namespace MaterialLabPhaseTests
{
	constexpr float TickSeconds = 1.f / 30.f;
	constexpr int32 MaxHeatTicks = 60 * 30;

	AMaterialLabGameMode* StartLab(UWorld* World)
	{
		AMaterialLabGameMode* GameMode = World->SpawnActor<AMaterialLabGameMode>();
		if (GameMode)
		{
			GameMode->StartPlay();
		}
		return GameMode;
	}

	AActor* FindBodyAt(UWorld* World, const FVector& Location)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (Actor && Actor->FindComponentByClass<UMaterialStateComponent>()
				&& Actor->GetActorLocation().Equals(Location, 1.f))
			{
				return Actor;
			}
		}
		return nullptr;
	}

	bool FindMetalPair(UWorld* World, AActor*& OutCopper, AActor*& OutIron)
	{
		OutCopper = FindBodyAt(World, FVector(-MaterialLab::LiveMetalOffsetXcm,
			MaterialLab::LiveMetalPairYcm, MaterialLab::LiveBodyZcm));
		OutIron = FindBodyAt(World, FVector(MaterialLab::LiveMetalOffsetXcm,
			MaterialLab::LiveMetalPairYcm, MaterialLab::LiveBodyZcm));
		return OutCopper != nullptr && OutIron != nullptr;
	}

	bool HoldBody(AActor* Body)
	{
		UPrimitiveComponent* Root = Body ? Cast<UPrimitiveComponent>(Body->GetRootComponent()) : nullptr;
		if (!Root)
		{
			return false;
		}
		// The transient test world has no floor; keep the samples inside the trigger.
		Root->SetSimulatePhysics(false);
		return true;
	}

	void TickWorld(UWorld* World)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, TickSeconds);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabCopperMeltsIronStaysTest,
	"Game.Levels.MaterialLabCopperMeltsIronStays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabCopperMeltsIronStaysTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabCopperIron"));
	if (!MaterialLabPhaseTests::StartLab(World.Get()))
	{
		AddError(TEXT("MaterialLabGameMode spawn failed"));
		return false;
	}

	AActor* Copper = nullptr;
	AActor* Iron = nullptr;
	if (!MaterialLabPhaseTests::FindMetalPair(World.Get(), Copper, Iron))
	{
		AddError(TEXT("metal fixture pair not found at anchors"));
		return false;
	}
	UMaterialStateComponent* CopperState = Copper->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* IronState = Iron->FindComponentByClass<UMaterialStateComponent>();
	if (!CopperState || !IronState
		|| !MaterialLabPhaseTests::HoldBody(Copper) || !MaterialLabPhaseTests::HoldBody(Iron))
	{
		AddError(TEXT("metal fixture state/root missing"));
		return false;
	}

	for (int32 Tick = 0; Tick < MaterialLabPhaseTests::MaxHeatTicks; ++Tick)
	{
		MaterialLabPhaseTests::TickWorld(World.Get());
		if (CopperState->GetPhase() == EMaterialPhase::Liquid)
		{
			break;
		}
	}

	TestTrue(TEXT("Copper reaches Liquid within 60 s"),
		CopperState->GetPhase() == EMaterialPhase::Liquid);
	TestTrue(TEXT("Iron remains Solid when Copper melts"),
		IronState->GetPhase() == EMaterialPhase::Solid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabMoltenPresentationTest,
	"Game.Levels.MaterialLabMoltenPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabMoltenPresentationTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabMoltenPresentation"));
	if (!MaterialLabPhaseTests::StartLab(World.Get()))
	{
		AddError(TEXT("MaterialLabGameMode spawn failed"));
		return false;
	}

	AActor* Copper = nullptr;
	AActor* Iron = nullptr;
	if (!MaterialLabPhaseTests::FindMetalPair(World.Get(), Copper, Iron)
		|| !MaterialLabPhaseTests::HoldBody(Copper)
		|| !MaterialLabPhaseTests::HoldBody(Iron))
	{
		AddError(TEXT("metal fixture pair setup failed"));
		return false;
	}
	UMaterialStateComponent* CopperState = Copper->FindComponentByClass<UMaterialStateComponent>();
	if (!CopperState)
	{
		AddError(TEXT("Copper state missing"));
		return false;
	}

	constexpr int32 MoltenMaxHeatTicks = 1200 * 30;
	MaterialLabPhaseTests::TickWorld(World.Get());
	for (int32 Tick = 1; Tick < MoltenMaxHeatTicks; ++Tick)
	{
		MaterialLabPhaseTests::TickWorld(World.Get());
		if (CopperState->GetPhase() == EMaterialPhase::Liquid)
		{
			break;
		}
	}
	for (int32 Tick = 0; Tick < 12; ++Tick)
	{
		MaterialLabPhaseTests::TickWorld(World.Get());
	}

	// molten-on-source suppressed by design (thermal fracture); visual accepted by owner in PIE.
	AActor* CopperFragment = nullptr;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || Actor == Copper || !Actor->FindComponentByClass<UGeometryCollectionComponent>())
		{
			continue;
		}
		if (UMaterialStateComponent* FragState = Actor->FindComponentByClass<UMaterialStateComponent>())
		{
			if (FragState->Profile.MaterialName == CopperState->Profile.MaterialName)
			{
				CopperFragment = Actor;
				break;
			}
		}
	}

	TestTrue(TEXT("Copper reaches Liquid within 1200 s"),
		CopperState->GetPhase() == EMaterialPhase::Liquid);
	TestTrue(TEXT("Thermal fracture hides the source body"), Copper->IsHidden());
	TestTrue(TEXT("GC fragment inherits Copper material state"), CopperFragment != nullptr);
	return true;
}
