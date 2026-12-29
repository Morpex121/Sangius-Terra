#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/BoxComponent.h"
#include "Physics/PhysicalUnits.h"
#include <cmath>
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRadiationTest, "Game.Terrain.CatalogRadiation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRadiationTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraRadiation"));
    auto* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    AActor *Source = nullptr, *Receiver = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("TerraTarget"))) continue;
        if (It->ActorHasTag(TEXT("Granite"))) Source = *It;
        else if (It->ActorHasTag(TEXT("Basalt"))) Receiver = *It;
        else It->Tags.Remove(TEXT("RuneCatalogBody"));
    }
    auto* Solver = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Source || !Receiver || !Solver) { AddError(TEXT("missing grove")); return false; }
    auto* A = Source->FindComponentByClass<UMaterialStateComponent>();
    auto* B = Receiver->FindComponentByClass<UMaterialStateComponent>();
    auto* Clock = Receiver->FindComponentByClass<URunePhysicsComponent>();
    if (!A || !B || !Clock) { AddError(TEXT("missing material or clock")); return false; }
    TestTrue(TEXT("catalog emissivity"), A->Profile.Emissivity>0.f && B->Profile.Emissivity>0.f);
    const FVector Origin(-1200,0,1000);
    Source->SetActorLocation(Origin,false,nullptr,ETeleportType::TeleportPhysics);
    Receiver->SetActorLocation(Origin+FVector(200,0,0),false,nullptr,ETeleportType::TeleportPhysics);
    auto Step = [&](int32 N) { while (N-->0) Solver->Tick(RunePhysicsTuning::FixedStepSeconds); };
    A->ApplyHeat(550.f-A->Profile.Temperature_K);
    B->ApplyHeatEnergy(0.f);
    const float Cold = B->Profile.InternalEnergy_J;
    Step(6);
    TestEqual(TEXT("below threshold"), B->Profile.InternalEnergy_J,Cold);
    A->ApplyHeat(1400.f-A->Profile.Temperature_K);
    const float Initial = A->Profile.InternalEnergy_J;
    // Independent continuous estimate at the actual bounds centres, not the
    // actor pivots. A single float ULP may remain pending after a 0.5 s run.
    const auto Disk = [](UMaterialStateComponent* M)
    {
        const double V = double(M->GetMassKg()) / M->Profile.Density_kgm3;
        return PI * std::pow(3. * V / (4. * PI), 2./3.);
    };
    const double Range = FVector::Dist(CastChecked<UPrimitiveComponent>(Source->GetRootComponent())->Bounds.Origin,
        CastChecked<UPrimitiveComponent>(Receiver->GetRootComponent())->Bounds.Origin) * .01;
    const double Predicted = .5 * PhysicalUnits::StefanBoltzmann * A->Profile.Emissivity * B->Profile.Emissivity
        * Disk(A) * Disk(B) / (PI * Range * Range)
        * (std::pow(double(A->Profile.Temperature_K),4.) - std::pow(double(B->Profile.Temperature_K),4.));
    const double QuantumJ = double(std::nextafter(Initial,TNumericLimits<float>::Max())) - Initial;
    auto* Wall = W->SpawnActor<AActor>();
    auto* Box = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Box);
    Box->SetBoxExtent(FVector(5,200,200));
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Box->SetCollisionResponseToAllChannels(ECR_Block);
    Box->RegisterComponent();
    Wall->SetActorLocation(Origin+FVector(100,0,0));
    Step(6);
    TestEqual(TEXT("wall blocks"), B->Profile.InternalEnergy_J,Cold);
    Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Clock->SetStellarField(-9.81f,293.f,.5f,0.f);
    Step(6);
    TestEqual(TEXT("stopped clock"), B->Profile.InternalEnergy_J,Cold);
    TestEqual(TEXT("no spurious debit"), A->Profile.InternalEnergy_J,Initial);
    Clock->SetStellarField(-9.81f,293.f,.5f,1.f);
    Step(2);
    TestEqual(TEXT("no update before third step"), B->Profile.InternalEnergy_J,Cold);
    Step(1);
    TestTrue(TEXT("visible receiver heats at 20 Hz"), B->Profile.InternalEnergy_J>Cold);
    Step(27);
    const double Sent = double(Initial)-A->Profile.InternalEnergy_J;
    const double Received = double(B->Profile.InternalEnergy_J)-Cold;
    TestTrue(TEXT("positive transfer"),Sent>0.);
    AddInfo(FString::Printf(TEXT("Radiation range=%.6f m continuous=%.3f J quantum=%.1f J difference=%.3f J"),
        Range,Predicted,QuantumJ,Predicted-Sent));
    TestTrue(TEXT("within one source energy quantum plus 0.1% for temperature drift"),
        FMath::Abs(Predicted-Sent) <= QuantumJ + Predicted*.001);
    TestEqual(TEXT("source debit equals receiver credit"),Sent,Received);
    TestTrue(TEXT("surface responds before core"), B->SurfaceTemperatureK>B->CoreTemperatureK);
    Receiver->SetActorLocation(Origin+FVector(400,0,0),false,nullptr,ETeleportType::TeleportPhysics);
    const float Previous = B->Profile.InternalEnergy_J;
    Step(30);
    const double Far = double(B->Profile.InternalEnergy_J)-Previous;
    TestTrue(TEXT("distance attenuates"),Far>0. && Far<Received*.4);
    AddInfo(FString::Printf(TEXT("Radiation granite %.3f basalt %.3f debit %.1f J credit %.1f J far %.1f J"),
        A->Profile.Emissivity,B->Profile.Emissivity,Sent,Received,Far));
    return true;
}
#endif
