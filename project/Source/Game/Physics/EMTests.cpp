#include "Misc/AutomationTest.h"
#include "Physics/EMTuning.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Runes/FieldState.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "Runes/RunePhysicsComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMFieldClampTest, "Game.Physics.EM.FieldClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEMFieldClampTest::RunTest(const FString&)
{
	FFieldState State;
	State.MagneticField = FVector(0.0f, 0.0f, 1.0f);
	State.ElectricPotential = 5000.0f;
	State.Clamp();
	TestTrue(TEXT("Magnetic field is preserved"), State.MagneticField.Equals(FVector(0.0f, 0.0f, 1.0f)));
	TestEqual(TEXT("Electric potential is clamped"), State.ElectricPotential, EMTuning::ElectricPotentialLimit);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMLorentzForceTest, "Game.Physics.EM.LorentzForce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEMLorentzForceTest::RunTest(const FString&)
{
	const FVector Start(-1.,0.,0.),End(1.,0.,0.),At(0.,1.,0.);
    const FVector B=UEMNetworkSubsystem::SegmentTesla(Start,End,At,10.,UE_DOUBLE_PI);
    TestTrue(TEXT("finite wire SI sign and scale"),B.Equals(FVector(0.,0.,1.e-6/FMath::Sqrt(3.)),1.e-16));
    TestTrue(TEXT("reverse current"),UEMNetworkSubsystem::SegmentTesla(Start,End,At,-10.,UE_DOUBLE_PI).Equals(-B,1.e-16));
    TestTrue(TEXT("axis stays finite"),UEMNetworkSubsystem::SegmentTesla(Start,End,FVector::ZeroVector,10.,.01).IsZero());
    TestTrue(TEXT("Expected Lorentz force"),
		URunePhysicsComponent::ComputeLorentzForce(
			2.0f, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 1.0f))
			.Equals(FVector(0.0f, -2.0f, 0.0f)));
	TestTrue(TEXT("Zero charge gives zero force"),
		URunePhysicsComponent::ComputeLorentzForce(
			0.0f, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 1.0f)).IsNearlyZero());
	TestTrue(TEXT("Zero field gives zero force"),
		URunePhysicsComponent::ComputeLorentzForce(
			2.0f, FVector(1.0f, 0.0f, 0.0f), FVector::ZeroVector).IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMLightningDischargeTest, "Game.Physics.EM.LightningDischarge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEMLightningDischargeTest::RunTest(const FString&)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	auto SpawnBody = [World](const FVector& Location, EMaterialType Material)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(Location);
		return URunePhysicsComponent::AddToActor(Actor, Material, 0.0f);
	};
	URunePhysicsComponent* Source = SpawnBody(FVector::ZeroVector, EMaterialType::Stone);
	URunePhysicsComponent* Near = SpawnBody(FVector(100, 0, 0), EMaterialType::Metal);
	URunePhysicsComponent* Far = SpawnBody(FVector(300, 0, 0), EMaterialType::Metal);
	const float SourceTemperature = Source->GetTemperature();
	const float TargetTemperature = Near->GetTemperature();
	int32 Discharges = 0;
	const FDelegateHandle Handle = Source->OnLightningDischarge.AddLambda([&Discharges]() { ++Discharges; });
	Source->ApplyContactChargeDelta(15.0f);
	Source->TickFixedStep(RunePhysicsTuning::FixedStepSeconds, nullptr);
	TestEqual(TEXT("Source charge is discharged"), Source->GetStoredCharge(), 0.0f);
	TestEqual(TEXT("Nearest conductor dissipates the arc without storing it"), Near->GetStoredCharge(), 0.0f);
	const float AfterArc = Source->GetTemperature();
	Near->TickFixedStep(RunePhysicsTuning::FixedStepSeconds, nullptr);
	TestEqual(TEXT("No reverse discharge"), Source->GetStoredCharge(), 0.f);
	TestEqual(TEXT("No repeated source heating"), AfterArc,
		Source->GetTemperature());
	TestEqual(TEXT("Far conductor is unchanged"), Far->GetStoredCharge(), 0.0f);
	TestTrue(TEXT("Source heats up"), Source->GetTemperature() > SourceTemperature);
	TestTrue(TEXT("Target heats up"), Near->GetTemperature() > TargetTemperature);
	TestEqual(TEXT("Discharge delegate called once"), Discharges, 1);
	Source->OnLightningDischarge.Remove(Handle);
	World->DestroyWorld(false);
	return true;
}

#endif
