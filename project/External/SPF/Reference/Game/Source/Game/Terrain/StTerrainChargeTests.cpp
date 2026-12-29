#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Components/BoxComponent.h"
#include "Runes/RuneChargeMaterial.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RuneTypes.h"
#include "Runes/SliceRouter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSparkBalance, "Game.Terrain.SparkBalance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraSparkBalance::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraSparkBalance"));
    auto* W=Fixture.Get();
    auto* Mode=W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    AActor *Copper=nullptr, *Granite=nullptr;
    auto* Solver=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("TerraTarget"))) continue;
        if (It->ActorHasTag(TEXT("Copper"))) Copper=*It;
        if (It->ActorHasTag(TEXT("Granite"))) Granite=*It;
    }
    if (!Solver || !Copper || !Granite) { AddError(TEXT("missing grove")); return false; }
    auto* P=Copper->FindComponentByClass<URunePhysicsComponent>();
    auto* G=Granite->FindComponentByClass<URunePhysicsComponent>();
    auto* M=Copper->FindComponentByClass<UMaterialStateComponent>();
    if (!P || !G || !M) { AddError(TEXT("missing physics")); return false; }
    TestEqual(TEXT("granite electrical zero"), RuneChargeMaterial::Conductivity(G),0.f);
    const float K=RuneChargeMaterial::Conductivity(P);
    TestNearlyEqual(TEXT("copper calibrated"),K,3.2f,.0001f);
    auto Pump=[&](int32 Steps){while (Steps-->0) Solver->Tick(RunePhysicsTuning::FixedStepSeconds);};
    const FVector Origin(-1100,0,700);
    Copper->SetActorLocation(Origin,false,nullptr,ETeleportType::TeleportPhysics);
    Granite->SetActorLocation(Origin+FVector(40,0,0),false,nullptr,ETeleportType::TeleportPhysics);
    Pump(12);
    const FString Pair=Copper->GetName()<Granite->GetName() ? Copper->GetName()+TEXT("|")+Granite->GetName() :
        Granite->GetName()+TEXT("|")+Copper->GetName();
    TestTrue(TEXT("real cached pair"),Solver->GetContactPairIds().Contains(Pair));
    FRune Spark; Spark.Id=ERuneId::Spark; Spark.Magnitude=1.f;
    FRuneCastContext Ctx; Ctx.CastDirection=FVector::ForwardVector;
    Ctx.HitComponent=CastChecked<UPrimitiveComponent>(Copper->GetRootComponent());
    Ctx.HitPosition=Origin;
    P->ApplyCast({Spark},Ctx);
    TestNearlyEqual(TEXT("spark deposited"),P->GetStoredCharge(),25.f,.0001f);
    P->SetStellarField(-9.81f,293.f,.5f,0.f);
    Pump(12);
    TestNearlyEqual(TEXT("zero clock stops all discharge"),P->GetStoredCharge(),25.f,.0001f);
    P->SetStellarField(-9.81f,293.f,.5f,1.f);
    Pump(60);
    const float Remaining=P->GetStoredCharge();
    TestNearlyEqual(TEXT("insulator leaves passive decay only"),Remaining,25.f*FMath::Exp(-.2f),.001f);
    TestEqual(TEXT("no receiver accumulation"),G->GetStoredCharge(),0.f);
    Granite->SetActorLocation(Origin+FVector(800,0,0),false,nullptr,ETeleportType::TeleportPhysics);
    Pump(12);
    TArray<AActor*> Pieces;
    if (!TestTrue(TEXT("slice charged copper"),SliceRouter::TrySlice(Copper,Origin,FVector::UpVector,11.f,nullptr,&Pieces))) return false;
    TArray<AActor*> Halves;
    double Born=0.;
    for (auto* A : Pieces)
    {
        auto* Child=A->FindComponentByClass<URunePhysicsComponent>();
        if (!Child) { AddError(TEXT("missing fragment physics")); return false; }
        Born+=Child->GetStoredCharge();
        Child->ApplyContactChargeDelta(-Child->GetStoredCharge());
        if (!A->ActorHasTag(TEXT("SliceKerfChip"))) Halves.Add(A);
        else A->SetActorLocation(Origin+FVector(0,800,0),false,nullptr,ETeleportType::TeleportPhysics);
    }
    TestTrue(TEXT("no creation on split"),Born>0. && Born<=P->GetStoredCharge()+.001);
    if (!TestEqual(TEXT("two halves"),Halves.Num(),2)) return false;
    auto* A=Halves[0]->FindComponentByClass<URunePhysicsComponent>();
    auto* B=Halves[1]->FindComponentByClass<URunePhysicsComponent>();
    auto* MB=Halves[1]->FindComponentByClass<UMaterialStateComponent>();
    MB->Profile.OxidationLevel=.5f;
    TestNearlyEqual(TEXT("live oxidation"),RuneChargeMaterial::Conductivity(B),K*.5f,.0001f);
    B->SetStellarField(-9.81f,293.f,.5f,.5f);
    Pump(12);
    A->ApplyContactChargeDelta(8.f);
    Pump(60);
    TestNearlyEqual(TEXT("one exponential: passive + oxidized half clock"),A->GetStoredCharge(),
        8.f*FMath::Exp(-(.2f+.25f*K)),.001f);
    TestEqual(TEXT("one way contact"),B->GetStoredCharge(),0.f);
    AddInfo(FString::Printf(TEXT("Spark copper k %.4f granite k 0 passive 1s %.6f live split %.6f oxidized contact 1s %.6f"),
        K,Remaining,Born,A->GetStoredCharge()));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraChargeDistance,"Game.Terrain.ChargeDistance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraChargeDistance::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraChargeDistance"));
    auto* W=Fixture.Get();
    auto* Solver=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    auto* Actor=W->SpawnActor<AActor>();
    CreatureFightFixture::AnchorLocation(Actor,FVector(30000,0,0));
    auto* P=URunePhysicsComponent::AddToActor(Actor,EMaterialType::Metal,0.f);
    if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
    P->ApplyContactChargeDelta(-25.f);
    for (int32 I=0;I<60;++I) Solver->Tick(RunePhysicsTuning::FixedStepSeconds);
    TestTrue(TEXT("far tier"),P->GetSimLodTier()==URunePhysicsComponent::ESimLodTier::Far);
    TestNearlyEqual(TEXT("far decay"),P->GetStoredCharge(),-25.f*FMath::Exp(-.2f),.001f);
    Actor->SetActorLocation(FVector(10000,0,0));
    for (int32 I=0;I<60;++I) Solver->Tick(RunePhysicsTuning::FixedStepSeconds);
    TestTrue(TEXT("medium tier"),P->GetSimLodTier()==URunePhysicsComponent::ESimLodTier::Medium);
    TestNearlyEqual(TEXT("medium decay"),P->GetStoredCharge(),-25.f*FMath::Exp(-.4f),.001f);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFarContact,"Game.Terrain.FarChargeContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraFarContact::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraFarContact"));
    auto* W=Fixture.Get();
    auto* Solver=W->GetSubsystem<URunePhysicsWorldSubsystem>();
    auto Spawn=[&](double X)
    {
        auto* Actor=W->SpawnActor<AActor>();
        auto* Box=NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Box);
        Box->SetBoxExtent(FVector(30.));
        Box->RegisterComponent();
        Actor->SetActorLocation(FVector(X,0,500));
        auto* P=URunePhysicsComponent::AddToActor(Actor,EMaterialType::Metal,0.f);
        if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
        return P;
    };
    auto* A=Spawn(30000.);
    auto* B=Spawn(30060.);
    auto Pump=[&](int32 Steps){while (Steps-->0) Solver->Tick(RunePhysicsTuning::FixedStepSeconds);};
    Pump(12);
    TestEqual(TEXT("one physical pair"),Solver->GetActivePairCount(),1);
    TestTrue(TEXT("both distant"),A->GetSimLodTier()==URunePhysicsComponent::ESimLodTier::Far &&
        B->GetSimLodTier()==URunePhysicsComponent::ESimLodTier::Far);
    B->SetStellarField(-9.81f,293.f,.5f,0.f);
    A->ApplyContactChargeDelta(25.f);
    Pump(60);
    TestNearlyEqual(TEXT("frozen receiver blocks current only"), A->GetStoredCharge(),25.f*FMath::Exp(-.2f),.001f);
    B->SetStellarField(-9.81f,293.f,.5f,1.f);
    Pump(30);
    const float K=A->GetProfile().GetEffectiveConductivity();
    TestNearlyEqual(TEXT("distant contact drains once"), A->GetStoredCharge(),25.f*FMath::Exp(-.2f-.5f*(.2f+K)),.001f);
    TestEqual(TEXT("no receiver accumulation"),B->GetStoredCharge(),0.f);
    TestEqual(TEXT("no full physics wake"),Solver->GetLastFullSimCount(),0);
    return true;
}
#endif
