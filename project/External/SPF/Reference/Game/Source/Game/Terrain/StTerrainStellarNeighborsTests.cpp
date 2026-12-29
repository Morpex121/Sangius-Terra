#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneTypes.h"
#include <cmath>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainStellarNeighborsTest, "Game.Terrain.StellarNeighbors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainStellarNeighborsTest::RunTest(const FString& Parameters)
{
    // Independent worlds: residual flux or a previously hot source cannot
    // cause a false positive when testing the second stellar phase.
    for (ERuneId Id : {ERuneId::TheOne, ERuneId::Chaos})
    {
        const bool bStar = Id == ERuneId::TheOne;
        const FName SourceKey(bStar ? TEXT("Star") : TEXT("Supernova"));
        CreatureFightFixture::FWorld Fixture(bStar ? TEXT("TerraStarNeighbors") : TEXT("TerraNovaNeighbors"));
        UWorld* W = Fixture.Get();
        auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
        if (!TestNotNull(TEXT("TerraLab mode"), Mode)) { return false; }
        Mode->StartPlay();
        Mode->Tick(.26f);
        Mode->Tick(.26f);
        AActor* Source = nullptr;
        AActor* Receiver = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(TEXT("Granite"))) { Source = *It; }
            else if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(TEXT("Basalt"))) { Receiver = *It; }
            else { It->Tags.Remove(TEXT("RuneCatalogBody")); }
        }
        auto* Coordinator = W->GetSubsystem<URunePhysicsWorldSubsystem>();
        if (!Source || !Receiver || !Coordinator) { AddError(TEXT("missing grove pair or coordinator")); return false; }
        auto* A = Source->FindComponentByClass<UMaterialStateComponent>();
        auto* B = Receiver->FindComponentByClass<UMaterialStateComponent>();
        auto* Emitter = Source->FindComponentByClass<URunePhysicsComponent>();
        auto* Neighbor = Receiver->FindComponentByClass<URunePhysicsComponent>();
        if (!A || !B || !Emitter || !Neighbor) { AddError(TEXT("incomplete catalog pair")); return false; }
        const FVector Origin(-1200,0,1000);
        Source->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
        Receiver->SetActorLocation(Origin + FVector(200,0,0), false, nullptr, ETeleportType::TeleportPhysics);
        A->ApplyHeatEnergy(0.f);
        B->ApplyHeatEnergy(0.f);
        const float Cold = B->Profile.InternalEnergy_J;
        const float ColdK = B->Profile.Temperature_K;
        const float Dt = RunePhysicsTuning::FixedStepSeconds;
        for (int32 I = 0; I < 3; ++I) { Coordinator->Tick(Dt); }
        TestEqual(TEXT("no ambient transfer"), B->Profile.InternalEnergy_J, Cold);

        FRune Rune;
        Rune.Id = Id;
        Rune.Magnitude = 1.f;
        FRuneCastContext Context;
        Context.CastDirection = FVector::ForwardVector;
        Context.HitPosition = Source->GetActorLocation();
        URuneMatrix::CastChainAtActorDetailed(Source, {Rune}, Context);
        TestTrue(TEXT("stellar phase seeded"), Emitter->GetStellarState().CosmicPhase ==
            (bStar ? ECosmicState::Star : ECosmicState::Supernova));
        TestEqual(TEXT("no direct credit to neighbor"), B->Profile.InternalEnergy_J, Cold);
        const float Initial = A->Profile.InternalEnergy_J;
        int32 FirstCredit = 0;
        // The 20 Hz pass advances every third fixed step. A transfer can
        // require multiple passes before the source's float ULP is affordable.
        const int32 Steps = bStar ? 69 : 9;
        for (int32 Step = 1; Step <= Steps; ++Step)
        {
            const float Before = B->Profile.InternalEnergy_J;
            Coordinator->Tick(Dt);
            const float After = B->Profile.InternalEnergy_J;
            if (Step % 3 != 0) { TestEqual(TEXT("no inter-pass heating"), After, Before); }
            if (After > Before && FirstCredit == 0) { FirstCredit = Step; }
        }
        const double Injected = Emitter->GetMagicInjectionJ(SourceKey);
        const double Received = double(B->Profile.InternalEnergy_J) - Cold;
        const double Quantum = double(std::nextafter(A->Profile.InternalEnergy_J, TNumericLimits<float>::Max()))
            - A->Profile.InternalEnergy_J;
        TestTrue(TEXT("stellar heat enters catalog material"), Injected > 0. && A->Profile.InternalEnergy_J > Initial);
        TestTrue(TEXT("radiation reaches neighbor on the 20 Hz clock"), FirstCredit > 0 && FirstCredit % 3 == 0);
        TestTrue(TEXT("at least one source quantum received"), Quantum > 0. && Received >= Quantum);
        TestTrue(TEXT("neighbor heats at its surface"), B->Profile.Temperature_K > ColdK &&
            B->SurfaceTemperatureK > B->CoreTemperatureK);
        TestTrue(TEXT("no direct magic in receiver"), Neighbor->GetMagicInjectionJ(TEXT("Cast")) == 0.f &&
            Neighbor->GetMagicInjectionJ(TEXT("Star")) == 0.f && Neighbor->GetMagicInjectionJ(TEXT("Supernova")) == 0.f);
        AddInfo(FString::Printf(TEXT("StellarNeighbors %s steps=%d first=%d T=%.3f K injected=%.1f J quantum=%.1f J received=%.1f J"),
            *SourceKey.ToString(), Steps, FirstCredit, A->Profile.Temperature_K, Injected, Quantum, Received));
        Emitter->ReleaseFieldControllers();
    }
    return true;
}
#endif
