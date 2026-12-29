#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRadiationLoad,"Game.Terrain.RadiationRotation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRadiationLoad::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraRadiationRotation"));
    auto* W=Fixture.Get();
    auto* Solver=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Solver) return false;
    TArray<UMaterialStateComponent*> States;
    TArray<float> Initial;
    // Unoccluded receivers isolate scheduling from differences in silhouettes.
    for (int32 I=0;I<200;++I)
    {
        auto* Actor=W->SpawnActor<AActor>();
        Actor->Tags.Add(TEXT("RuneCatalogBody"));
        auto* Box=NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Box);
        Box->SetBoxExtent(FVector(.5));
        Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Box->RegisterComponent();
        if (I) Actor->SetActorLocation(FVector(150.+20.*(I%10),20.*((I/10)%10),20.*(I/100)));
        auto* M=NewObject<UMaterialStateComponent>(Actor);
        M->MassKg=100.f;
        M->Profile=MakeIronProfile();
        M->Profile.Emissivity=.85f;
        M->Profile.Temperature_K=I ? 300.f : 3000.f;
        M->Profile.InternalEnergy_J=0.f;
        M->RegisterComponent();
        M->ApplyHeatEnergy(0.f);
        States.Add(M);
        Initial.Add(M->Profile.InternalEnergy_J);
        auto* P=URunePhysicsComponent::AddToActor(Actor,EMaterialType::Stone,0.f);
        if (!P) return false;
        if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
        P->MarkInteracted();
    }
    TestEqual(TEXT("all fixtures entered solver"), Solver->GetRegisteredComponentCount(),States.Num());
    const double Start=FPlatformTime::Seconds();
    int32 Seen=0;
    for (int32 Pass=0;Pass<7;++Pass)
    {
        for (int32 Step=0;Step<3;++Step) Solver->Tick(RunePhysicsTuning::FixedStepSeconds);
        int32 NewSeen=0;
        double Balance=0.;
        for (int32 I=0;I<States.Num();++I)
        {
            const double Delta=double(States[I]->Profile.InternalEnergy_J)-Initial[I];
            Balance+=Delta;
            if (I && Delta>0.) ++NewSeen;
        }
        TestTrue(TEXT("at most 32 newly heated bodies per pass"), NewSeen-Seen<=32);
        TestEqual(TEXT("balanced each pass"),Balance,0.);
        Seen=NewSeen;
        if (!Pass) TestEqual(TEXT("first pass fills budget"),Seen,32);
    }
    TestEqual(TEXT("all receivers reached"),Seen,199);
    AddInfo(FString::Printf(TEXT("RadiationRotation seen=%d coordinator 21 fixed steps %.3f ms"),
        Seen,(FPlatformTime::Seconds()-Start)*1000.));
    return true;
}
#endif
