#include "Misc/AutomationTest.h"
#include <limits>
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputComponent.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Engine/Engine.h"
#include "Misc/ScopeExit.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/WorldSettings.h"
#include "EngineUtils.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/StrongObjectPtr.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConvexElem.h"
#include "Chaos/Convex.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"
#include "RuneHybridPlaneCut.h"
#include "RuneHybridBodyReplacement.h"
#include "RuneHybridConvexActor.h"
#include "RuneEffectSolver.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "Components/DynamicMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridNativeImpulse, "Game.Runes.Physics.Hybrid.NativePointImpulse",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridNativeImpulse::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridNativeProbe"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid())
    {
        AddError(TEXT("isolated physics world unavailable"));
        return false;
    }
    if (!GEngine)
    {
        World->DestroyWorld(false);
        AddError(TEXT("engine context unavailable"));
        return false;
    }
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World.Get()); };
    AActor* Actor = World->SpawnActor<AActor>();
    UBoxComponent* Box = Actor ? NewObject<UBoxComponent>(Actor) : nullptr;
    if (!Box)
    {
        AddError(TEXT("generated body unavailable"));
        World->DestroyWorld(false);
        return false;
    }
    Actor->SetRootComponent(Box);
    Actor->AddInstanceComponent(Box);
    Box->SetBoxExtent(FVector(50, 50, 50));
    Box->SetMobility(EComponentMobility::Movable);
    Box->BodyInstance.bLockRotation = false;
    Box->BodyInstance.SetDOFLock(EDOFMode::SixDOF);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Box->SetCollisionObjectType(ECC_PhysicsBody);
    Box->SetCollisionResponseToAllChannels(ECR_Block);
    Box->RegisterComponent();
    Box->SetEnableGravity(false);
    Box->SetLinearDamping(0);
    Box->SetAngularDamping(0);
    Box->SetMassOverrideInKg(NAME_None, 10, true);
    Box->SetSimulatePhysics(true);
    const bool Simulated = Box->IsSimulatingPhysics();
    TestTrue(TEXT("native Chaos body simulates"), Simulated);
    if (Simulated)
    {
        const FVector Center = Box->GetCenterOfMass();
        Box->AddImpulseAtLocation(FVector(0, 1000, 0), Center + FVector(50, 0, 0));
        World->Tick(LEVELTICK_All, 1.f / 120.f);
        const FVector CenterVelocity = Box->GetPhysicsLinearVelocity();
        TestTrue(TEXT("10 Ns on 10 kg gives 1 m/s"), FMath::Abs(CenterVelocity.Y - 100) < .01);
        const double FirstAngularZ = Box->GetPhysicsAngularVelocityInRadians().Z;
        AddInfo(FString::Printf(TEXT("HYBRID_FIRST_SPIN z=%g"), FirstAngularZ));
        TestTrue(TEXT("first offcenter impulse cube tensor response"), FMath::Abs(FirstAngularZ - 3) < .001);
        AddInfo(FString::Printf(TEXT("HYBRID_NATIVE_DIAG inertia=%s maxAngular=%g awake=%d"),
            *Box->GetInertiaTensor().ToString(), Box->BodyInstance.MaxAngularVelocity, Box->IsAnyRigidBodyAwake()));
    }
    World->DestroyWorld(false);
    return Simulated;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridCompoundProfile, "Game.Runes.Physics.Hybrid.CompoundProfile",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridCompoundProfile::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridCompoundProfile"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid()) { return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    for (int32 Layers : {1, 3})
    {
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        Cells.Reserve(26);
        Materials.Reserve(26);
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                for (int32 Z = -(Layers / 2); Z <= Layers / 2; ++Z)
                {
                    if (X || Y || Z)
                    {
                        Cells.Add(FIntVector(X, Y, Z));
                        Materials.Add(TEXT("Stone"));
                    }
                }
            }
        }
        RuneHybridVoxelSource::FRegion Source;
        RuneHybridVoxelSource::EFailure Failure;
        double Start = FPlatformTime::Seconds();
        if (!TestTrue(TEXT("profile source created"), RuneHybridVoxelSource::Create(Cells, Materials, 20,
            FVector3d::ZeroVector, Source, Failure))) { return false; }
        const double CreateMs = (FPlatformTime::Seconds() - Start) * 1000;
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>();
        Start = FPlatformTime::Seconds();
        if (!TestTrue(TEXT("profile collision cooked and body ready"), Body->InitializeComposition(Source))) { return false; }
        const double InitializeMs = (FPlatformTime::Seconds() - Start) * 1000;
        UDynamicMeshComponent* Parent = Body->Fragments[0];
        Parent->SetEnableGravity(false);
        Parent->SetPhysicsLinearVelocity(FVector(12, 23, 34));
        const uint64 Id = Body->GetSourceRegionId(0);
        const double Volume = Body->GetCompositionVolumeCm3(0);
        Start = FPlatformTime::Seconds();
        const bool Outside = Body->CutFragment(0, FVector(1000, 0, 0), FVector::ForwardVector);
        const double RefuseMs = (FPlatformTime::Seconds() - Start) * 1000;
        TestFalse(TEXT("outside compound cut refuses"), Outside);
        TestEqual(TEXT("refusal preserves native component"), Body->Fragments[0].Get(), Parent);
        TestEqual(TEXT("refusal preserves source identity"), Body->GetSourceRegionId(0), Id);
        TestTrue(TEXT("refusal preserves motion"), Parent->GetPhysicsLinearVelocity().Equals(FVector(12, 23, 34), .001));
        TestEqual(TEXT("refusal typed partition result"), Body->LastResult, FString(TEXT("CompositionCutRefused:Partition")));
        Start = FPlatformTime::Seconds();
        const bool Cut = Body->CutFragment(0, FVector(1, 0, 0), FVector(1, .125, .0625).GetSafeNormal());
        const double CutMs = (FPlatformTime::Seconds() - Start) * 1000;
        AddInfo(FString::Printf(TEXT("HYBRID_COMPOUND_PROFILE cells=%d create_ms=%.3f initialize_cook_ms=%.3f refusal_ms=%.3f oblique_cut_ms=%.3f accepted=%d result=%s"),
            Cells.Num(), CreateMs, InitializeMs, RefuseMs, CutMs, Cut, *Body->LastResult));
        if (Layers == 1) { TestTrue(TEXT("modest oblique ring cut accepted"), Cut); }
        if (Cut)
        {
            double AfterVolume = 0, Mass = 0;
            for (int32 I = 0; I < Body->Fragments.Num(); ++I)
            {
                AfterVolume += Body->GetCompositionVolumeCm3(I);
                Mass += Body->Fragments[I]->GetMass();
                TestTrue(TEXT("oblique children simulate"), Body->Fragments[I]->IsSimulatingPhysics());
            }
            TestTrue(TEXT("oblique source volume retained"), FMath::Abs(AfterVolume - Volume) < .01);
            TestTrue(TEXT("oblique mass retained"), FMath::Abs(Mass - 10) < .001);
        }
        else
        {
            TestEqual(TEXT("failed oblique retains native parent"), Body->Fragments[0].Get(), Parent);
            TestEqual(TEXT("failed oblique retains source"), Body->GetSourceRegionId(0), Id);
            TestTrue(TEXT("failed oblique retains volume"), FMath::Abs(Body->GetCompositionVolumeCm3(0) - Volume) < .01);
            TestTrue(TEXT("failed oblique retains velocity"), Parent->GetPhysicsLinearVelocity().Equals(FVector(12, 23, 34), .001));
            TestEqual(TEXT("unsupported exposed oblique surface typed refusal"), Body->LastResult,
                FString(TEXT("CompositionCutRefused:UnsupportedMultilayerContacts")));
        }
        Body->Destroy();
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridCompoundCavity, "Game.Runes.Physics.Hybrid.CompoundCavity",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridCompoundCavity::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game,false,TEXT("HybridCompoundCavity"),
        GetTransientPackage(),false,GMaxRHIFeatureLevel,&Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT
    {
        if (World.IsValid()) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World.Get()); }
    };
    TArray<FIntVector> Cells;
    TArray<FName> Materials;
    for (int32 X=-1; X<=1; ++X)
    {
        for (int32 Y=-1; Y<=1; ++Y)
        {
            if (X || Y) { Cells.Add(FIntVector(X,Y,0)); Materials.Add(TEXT("Stone")); }
        }
    }
    RuneHybridVoxelSource::FRegion Source;
    RuneHybridVoxelSource::EFailure Failure;
    if (!RuneHybridVoxelSource::Create(Cells,Materials,20,FVector3d::ZeroVector,Source,Failure)) { return false; }
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>();
    if (!TestTrue(TEXT("live compound ring initializes"),Body && Body->InitializeComposition(Source))) { return false; }
    UDynamicMeshComponent* Ring = Body->Fragments[0];
    Ring->SetEnableGravity(false);
    Ring->SetLinearDamping(0);
    TestEqual(TEXT("ring collision eight hulls"),Ring->GetBodySetup()->AggGeom.ConvexElems.Num(),8);
    FHitResult Hit;
    TestFalse(TEXT("ray passes through actual cavity"),World->LineTraceSingleByChannel(Hit,
        FVector(0,0,-100),FVector(0,0,100),ECC_Visibility));
    TestTrue(TEXT("ray hits actual occupied wall"),World->LineTraceSingleByChannel(Hit,
        FVector(20,0,-100),FVector(20,0,100),ECC_Visibility));
    AActor* ProbeOwner = World->SpawnActor<AActor>();
    UBoxComponent* Probe = NewObject<UBoxComponent>(ProbeOwner);
    ProbeOwner->SetRootComponent(Probe);
    ProbeOwner->AddInstanceComponent(Probe);
    Probe->SetBoxExtent(FVector(2));
    Probe->SetWorldLocation(FVector(0,0,-60));
    Probe->SetMobility(EComponentMobility::Movable);
    Probe->SetCollisionObjectType(ECC_PhysicsBody);
    Probe->SetCollisionResponseToAllChannels(ECR_Block);
    Probe->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Probe->RegisterComponent();
    Probe->SetEnableGravity(false);
    Probe->SetLinearDamping(0);
    Probe->SetSimulatePhysics(true);
    Probe->SetPhysicsLinearVelocity(FVector(0,0,120));
    RuneHybridVoxelSource::FRegion Neck;
    TestTrue(TEXT("neck source"),RuneHybridVoxelSource::Create({FIntVector(-1,-1,0),FIntVector(0,-1,0),
        FIntVector(1,-1,0),FIntVector(-1,0,0),FIntVector(1,0,0),FIntVector(-1,1,0),FIntVector(1,1,0)},
        {TEXT("Stone"),TEXT("Stone"),TEXT("Stone"),TEXT("Stone"),TEXT("Stone"),TEXT("Stone"),TEXT("Stone")},
        20,FVector3d::ZeroVector,Neck,Failure));
    ARuneHybridConvexActor* NeckBody = World->SpawnActor<ARuneHybridConvexActor>(FVector(500,0,0),FRotator::ZeroRotator);
    if (TestTrue(TEXT("native thin neck initialized"),NeckBody && NeckBody->InitializeComposition(Neck)))
    {
        NeckBody->Fragments[0]->SetEnableGravity(false);
        const bool NeckCut = NeckBody->CutFragment(0,FVector(500,-10,0),FVector::RightVector);
        TestTrue(TEXT("cut removes both lobe connections to bridge"),NeckCut);
        if (NeckCut)
        {
            TestEqual(TEXT("one side has TWO disconnected lobes, total THREE native bodies"),NeckBody->Fragments.Num(),3);
            for (UDynamicMeshComponent* Child : NeckBody->Fragments)
            {
                Child->SetEnableGravity(false);
                TestTrue(TEXT("each disconnected component simulates"),Child->IsSimulatingPhysics());
            }
        }
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,RetainedWorld,Body,Probe,Frame=0,LastFrame=GFrameCounter]() mutable
        {
            if (LastFrame==GFrameCounter) { return false; }
            LastFrame=GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            if (++Frame<60) { return false; }
            TestTrue(TEXT("native body traversed cavity without filled hull"),Probe->GetCenterOfMass().Z>40);
            TestTrue(TEXT("ring did not absorb projectile momentum"),Body->Fragments[0]->GetPhysicsLinearVelocity().Size()<.1);
            const bool Cut = Body->CutFragment(0,FVector::ZeroVector,FVector::ForwardVector);
            TestTrue(TEXT("live compound directed cut"),Cut);
            if (Cut)
            {
                TestEqual(TEXT("ring cut creates two independently simulated halves"),Body->Fragments.Num(),2);
                TestTrue(TEXT("repeat directed cut of concave half"),Body->CutFragment(0,FVector::ZeroVector,FVector::RightVector));
                double Mass=0,Volume=0;
                for (int32 I=0; I<Body->Fragments.Num(); ++I)
                {
                    TestTrue(TEXT("compound child collision ready"),Body->Fragments[I]->IsSimulatingPhysics());
                    Mass+=Body->Fragments[I]->GetMass();
                    Volume+=Body->GetCompositionVolumeCm3(I);
                }
                TestTrue(TEXT("compound repeated mass conserved"),FMath::Abs(Mass-10)<.001);
                TestTrue(TEXT("compound repeated material volume conserved"),FMath::Abs(Volume-64000)<.01);
            }
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridConvexCook, "Game.Runes.Physics.Hybrid.RuntimeConvexCook",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridConvexCook::RunTest(const FString&)
{
    const auto WorldSettings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridCutBodies"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &WorldSettings));
    if (!World.IsValid()) { AddError(TEXT("child physics world missing")); return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    AActor* CookOwner = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("runtime cook owner"), CookOwner)) { return false; }
    TStrongObjectPtr<UBodySetup> Setup(NewObject<UBodySetup>(CookOwner));
    Setup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
    Setup->bNeverNeedsCookedCollisionData = false;
    Setup->AggGeom.ConvexElems.Reserve(2);
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(50, 50, 50));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    const UE::Geometry::FDynamicMesh3 Source(&Generator);
    RuneHybridPlaneCut::FResult Cut;
    RuneHybridPlaneCut::EFailure Failure;
    if (!RuneHybridPlaneCut::Stage(Source, FVector3d::ZeroVector, FVector3d(1, 0, 0), 1.e-5, Cut, Failure))
    {
        AddError(TEXT("cut geometry not available for collision"));
        return false;
    }
    for (int32 Half = 0; Half < 2; ++Half)
    {
        FKConvexElem Convex;
        const UE::Geometry::FDynamicMesh3& Part = Half == 0 ? Cut.Negative : Cut.Positive;
        Convex.VertexData.Reserve(Part.VertexCount());
        for (int32 Vertex : Part.VertexIndicesItr())
        {
            Convex.VertexData.Add(FVector(Part.GetVertex(Vertex)));
        }
        Convex.UpdateElemBox();
        Setup->AggGeom.ConvexElems.Add(MoveTemp(Convex));
    }
    const double Begin = FPlatformTime::Seconds();
    Setup->CreatePhysicsMeshes();
    const double Milliseconds = (FPlatformTime::Seconds() - Begin) * 1000;
    TestTrue(TEXT("physics meshes creation attempted"), bool(Setup->bCreatedPhysicsMeshes));
    TestFalse(TEXT("convex cooking did not fail"), bool(Setup->bFailedToCreatePhysicsMeshes));
    TestEqual(TEXT("both half shapes retained"), Setup->AggGeom.ConvexElems.Num(), 2);
    for (const FKConvexElem& Convex : Setup->AggGeom.ConvexElems)
    {
        TestTrue(TEXT("each half has actual Chaos convex"), Convex.GetChaosConvexMesh().IsValid());
    }
    AddInfo(FString::Printf(TEXT("HYBRID_COOK hulls=2 cut-derived ms=%.3f created=%d failed=%d"),
        Milliseconds, Setup->bCreatedPhysicsMeshes, Setup->bFailedToCreatePhysicsMeshes));
    for (int32 Half = 0; Half < 2; ++Half)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        UDynamicMeshComponent* Body = NewObject<UDynamicMeshComponent>(Actor);
        Actor->SetRootComponent(Body);
        Actor->AddInstanceComponent(Body);
        Body->SetMobility(EComponentMobility::Movable);
        Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body->SetCollisionObjectType(ECC_PhysicsBody);
        Body->CollisionType = CTF_UseSimpleAsComplex;
        Body->SetDeferredCollisionUpdatesEnabled(true, false);
        Body->SetMesh(Half == 0 ? MoveTemp(Cut.Negative) : MoveTemp(Cut.Positive));
        FKAggregateGeom Collision;
        Collision.ConvexElems.Add(Setup->AggGeom.ConvexElems[Half]);
        Body->SetSimpleCollisionShapes(Collision, false);
        Body->RegisterComponent();
        Body->UpdateCollision(false);
        Body->SetMassOverrideInKg(NAME_None, 5, true);
        Body->SetEnableGravity(false);
        Body->SetSimulatePhysics(true);
        TestTrue(TEXT("cut-derived child is independent simulated body"), Body->IsSimulatingPhysics());
        TestTrue(TEXT("child has expected mass"), FMath::Abs(Body->GetMass() - 5) < .001);
        const FVector ParentVelocity(100, 20, 0), ParentOmega(0, 0, 2);
        const FVector Center = Body->GetCenterOfMass();
        const FVector Inherited = ParentVelocity + FVector::CrossProduct(ParentOmega, Center);
        Body->SetPhysicsLinearVelocity(Inherited);
        Body->SetPhysicsAngularVelocityInRadians(ParentOmega);
        TestTrue(TEXT("child receives parent point velocity"), Body->GetPhysicsLinearVelocity().Equals(Inherited, .001));
        TestTrue(TEXT("child receives parent angular velocity"), Body->GetPhysicsAngularVelocityInRadians().Equals(ParentOmega, .001));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridReplacementMotion, "Game.Runes.Physics.Hybrid.ReplacementMotion",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridReplacementMotion::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridReplacement"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT
    {
        if (World.IsValid())
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(50));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    UE::Geometry::FDynamicMesh3 Source(&Generator);
    RuneHybridPlaneCut::FResult Parts;
    RuneHybridPlaneCut::EFailure CutFailure;
    if (!RuneHybridPlaneCut::Stage(Source, FVector3d::ZeroVector, FVector3d(1, 0, 0), 1.e-5, Parts, CutFailure))
    { return false; }
    AActor* Actor = World->SpawnActor<AActor>();
    UDynamicMeshComponent* Parent = NewObject<UDynamicMeshComponent>(Actor);
    Actor->SetRootComponent(Parent);
    Actor->AddInstanceComponent(Parent);
    Parent->SetMobility(EComponentMobility::Movable);
    Parent->CollisionType = CTF_UseSimpleAsComplex;
    Parent->SetDeferredCollisionUpdatesEnabled(true, false);
    FKConvexElem Hull;
    for (int32 Vertex : Source.VertexIndicesItr()) { Hull.VertexData.Add(FVector(Source.GetVertex(Vertex))); }
    Hull.UpdateElemBox();
    FKAggregateGeom Collision;
    Collision.ConvexElems.Add(MoveTemp(Hull));
    Parent->SetMesh(MoveTemp(Source));
    Parent->SetSimpleCollisionShapes(Collision, false);
    Parent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Parent->RegisterComponent();
    Parent->UpdateCollision(false);
    Parent->SetEnableGravity(false);
    Parent->SetLinearDamping(0);
    Parent->SetAngularDamping(0);
    Parent->SetMassOverrideInKg(NAME_None, 10);
    Parent->SetSimulatePhysics(true);
    Parent->SetPhysicsLinearVelocity(FVector(100, 20, 0));
    TArray<UDynamicMeshComponent*> Children;
    RuneHybridBodyReplacement::EFailure Failure;
    TestFalse(TEXT("invalid partition refuses before retiring parent"), RuneHybridBodyReplacement::ReplaceConvex(
        *Parent, MoveTemp(Parts), 0, Children, Failure));
    TestTrue(TEXT("refusal retains parent simulation"), Parent->IsSimulatingPhysics());
    TestTrue(TEXT("refusal retains parent velocity"), Parent->GetPhysicsLinearVelocity().Equals(FVector(100, 20, 0), .001));
    TestEqual(TEXT("refusal publishes no children"), Children.Num(), 0);
    TestTrue(TEXT("collision-ready replacement"), RuneHybridBodyReplacement::ReplaceConvex(
        *Parent, MoveTemp(Parts), .5, Children, Failure));
    if (Children.Num() != 2) { return false; }
    TestFalse(TEXT("parent retired from simulation"), Parent->IsSimulatingPhysics());
    const FVector Start0 = Children[0]->GetCenterOfMass();
    const FVector Start1 = Children[1]->GetCenterOfMass();
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Children, Start0, Start1, Frame = 0, LastFrame = GFrameCounter]() mutable
        {
            if (LastFrame == GFrameCounter)
            {
                return false;
            }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f / 60.f);
            if (++Frame < 12)
            {
                return false;
            }
            for (int32 Side = 0; Side < 2; ++Side)
            {
                const FVector Delta = Children[Side]->GetCenterOfMass() - (Side == 0 ? Start0 : Start1);
                AddInfo(FString::Printf(TEXT("HYBRID_CHILD_MOTION frames=%d side=%d delta=%s velocity=%s"),
                    Frame, Side, *Delta.ToString(), *Children[Side]->GetPhysicsLinearVelocity().ToString()));
                TestTrue(TEXT("child actually translates in physics scene"), Delta.X > 5);
                TestTrue(TEXT("child motion stays bounded"), Delta.Size() < 50);
            }
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridActorCommands, "Game.Runes.Physics.Hybrid.ActorCommands",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridActorCommands::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridActorCommands"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid()) { return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    ARuneHybridConvexActor* Actor = World->SpawnActor<ARuneHybridConvexActor>(
        FVector(200, 100, 300), FRotator(0, 30, 0));
    if (!Actor || !TestTrue(TEXT("generated actor initializes"), Actor->InitializeBody())) { return false; }
    TestFalse(TEXT("initialization is not duplicated"), Actor->InitializeBody());
    TestFalse(TEXT("hybrid controls reject missing player"), Actor->EnableHybridControls(nullptr));
    Actor->DisableHybridControls();
    Actor->DisableHybridControls();
    for (const TCHAR* Name : { TEXT("rune.Hybrid.Spawn"), TEXT("rune.Hybrid.Preview"),
        TEXT("rune.Hybrid.Cut"), TEXT("rune.Hybrid.Impulse") })
    {
        IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(Name);
        IConsoleCommand* Command = Object ? Object->AsCommand() : nullptr;
        if (TestNotNull(TEXT("runtime interaction command registered"), Command))
        {
            TestTrue(TEXT("no-player command handled safely"), Command->Execute(TArray<FString>(), World.Get(), *GLog));
        }
    }
    TestEqual(TEXT("no-player commands do not mutate existing body"), Actor->Fragments.Num(), 1);
    UDynamicMeshComponent* Initial = Actor->Fragments[0];
    Initial->SetEnableGravity(false);
    TestTrue(TEXT("point impulse command accepted"), Actor->ImpulseFragment(0,
        FVector(0, 1000, 0), Initial->GetCenterOfMass() + FVector(50, 0, 0)));
    TestFalse(TEXT("invalid selection refuses"), Actor->CutFragment(9, FVector::ZeroVector, FVector::UpVector));
    TestFalse(TEXT("outside plane refuses"), Actor->CutFragment(0, FVector(10000), FVector::UpVector));
    TestEqual(TEXT("refusal preserves active body count"), Actor->Fragments.Num(), 1);
    Initial->GetMesh()->SetVertex(0, FVector3d(9000));
    TestTrue(TEXT("presentation mutation cannot change source material volume"),
        FMath::Abs(Actor->GetSourceVolumeCm3(0) - 1000000) < .01);
    TestTrue(TEXT("world selected plane cuts rotated translated body"), Actor->CutFragment(0,
        FVector(200, 100, 300), Actor->GetActorForwardVector()));
    TestEqual(TEXT("two active children"), Actor->Fragments.Num(), 2);
    TestEqual(TEXT("same composition cell retains negative half"), Actor->GetSourceCell(0), FIntVector::ZeroValue);
    TestEqual(TEXT("same composition cell retains positive half"), Actor->GetSourceCell(1), FIntVector::ZeroValue);
    TestTrue(TEXT("touching same-cell halves have separate source identities"),
        Actor->GetSourceRegionId(0) != Actor->GetSourceRegionId(1));
    TestTrue(TEXT("single-cell exact partition volume"),
        FMath::Abs(Actor->GetSourceVolumeCm3(0) - 500000) < .01
        && FMath::Abs(Actor->GetSourceVolumeCm3(1) - 500000) < .01);
    TestEqual(TEXT("uniform material inherited"), Actor->GetSourceMaterial(0), Actor->GetSourceMaterial(1));
    TestEqual(TEXT("live negative source has four sparse cells"), Actor->GetCompositionCellCount(0), 4);
    TestEqual(TEXT("live positive source has four sparse cells"), Actor->GetCompositionCellCount(1), 4);
    TestTrue(TEXT("live source and presentation partition agree"),
        FMath::Abs(Actor->GetCompositionVolumeCm3(0) - Actor->GetSourceVolumeCm3(0)) < .01
        && FMath::Abs(Actor->GetCompositionVolumeCm3(1) - Actor->GetSourceVolumeCm3(1)) < .01);
    const uint64 UncutRegion = Actor->GetSourceRegionId(1);

    double TotalMass = 0;
    for (UDynamicMeshComponent* Child : Actor->Fragments)
    {
        TestTrue(TEXT("actor child simulates"), Child->IsSimulatingPhysics());
        TotalMass += Child->GetMass();
    }
    TestTrue(TEXT("uniform volume mass partition conserves mass"), FMath::Abs(TotalMass - 10) < .001);
    TestTrue(TEXT("active child can be cut again"), Actor->CutFragment(0,
        FVector(200, 100, 300), FVector::UpVector));
    TestEqual(TEXT("repeat cut publishes three active fragments"), Actor->Fragments.Num(), 3);
    TestEqual(TEXT("unselected source region unchanged"), Actor->GetSourceRegionId(1), UncutRegion);
    TestTrue(TEXT("repeat source partition conserves cell material volume"),
        FMath::Abs(Actor->GetSourceVolumeCm3(0) + Actor->GetSourceVolumeCm3(1)
            + Actor->GetSourceVolumeCm3(2) - 1000000) < .01);
    const uint64 RetainedRegion = Actor->GetSourceRegionId(0);
    TestFalse(TEXT("grazing source cut refuses without deleting material"), Actor->CutFragment(0,
        FVector(200, 100, 250), FVector::UpVector));
    TestEqual(TEXT("refusal retains source identity"), Actor->GetSourceRegionId(0), RetainedRegion);
    TestTrue(TEXT("invalid region volume is explicit zero"), Actor->GetSourceVolumeCm3(99) == 0);

    TestTrue(TEXT("child accepts independent impulse"), Actor->ImpulseFragment(2,
        FVector(100, 0, 0), Actor->Fragments[2]->GetCenterOfMass()));
    ARuneHybridConvexActor* Other = World->SpawnActor<ARuneHybridConvexActor>(
        FVector(200, 100, 300), FRotator::ZeroRotator);
    if (!Other || !Other->InitializeBody()) { return false; }
    const uint64 OtherId = Other->GetSourceRegionId(0);
    TWeakObjectPtr<UDynamicMeshComponent> Retired = Actor->Fragments[0];
    const uint64 BeforeReset = Actor->GetSourceRegionId(0);
    const FVector BeforeVelocity = Actor->Fragments[2]->GetPhysicsLinearVelocity();
    TestFalse(TEXT("another body blocks reset"), Actor->ResetBody());
    TestEqual(TEXT("blocked reset reports typed reason"), Actor->LastResult, FString(TEXT("ResetRefused:SpawnBlocked")));
    TestEqual(TEXT("blocked reset retains all fragments"), Actor->Fragments.Num(), 3);
    TestEqual(TEXT("blocked reset retains source identity"), Actor->GetSourceRegionId(0), BeforeReset);
    TestTrue(TEXT("blocked reset retains native velocity"), Actor->Fragments[2]->GetPhysicsLinearVelocity().Equals(BeforeVelocity));
    Other->SetActorLocation(FVector(900, 100, 300));
    Other->Fragments[0]->SetWorldLocation(FVector(900, 100, 300));
    TestTrue(TEXT("unblocked reset succeeds"), Actor->ResetBody());
    TestFalse(TEXT("old fragment component retired"), Retired.IsValid());
    TestEqual(TEXT("reset restores one collision body"), Actor->Fragments.Num(), 1);
    TestTrue(TEXT("reset renews identity"), Actor->GetSourceRegionId(0) > BeforeReset);
    TestTrue(TEXT("reset restores original mass"), FMath::Abs(Actor->Fragments[0]->GetMass() - 10) < .001);
    TestTrue(TEXT("reset restores zero velocity"), Actor->Fragments[0]->GetPhysicsLinearVelocity().IsNearlyZero());
    TestTrue(TEXT("reset body collision ready"), Actor->Fragments[0]->BodyInstance.IsValidBodyInstance());
    TestEqual(TEXT("other body retains its source"), Other->GetSourceRegionId(0), OtherId);
    TestTrue(TEXT("other body still simulates"), Other->Fragments[0]->IsSimulatingPhysics());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridPlayerCommands, "Game.Runes.Physics.Hybrid.PlayerCommands",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridPlayerCommands::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridPlayerCommands"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid()) { return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    APlayerController* Player = World->SpawnActor<APlayerController>();
    World->AddController(Player);
    AActor* Camera = World->SpawnActor<AActor>(FVector(0, 0, 300), FRotator::ZeroRotator);
    USceneComponent* CameraRoot = NewObject<USceneComponent>(Camera);
    Camera->SetRootComponent(CameraRoot);
    Camera->AddInstanceComponent(CameraRoot);
    CameraRoot->RegisterComponent();
    Camera->SetActorLocation(FVector(0, 0, 300));
    Player->SetViewTarget(Camera);
    Player->SetControlRotation(FRotator::ZeroRotator);
    World->InitializeActorsForPlay(FURL());
    World->GetWorldSettings()->NotifyBeginPlay();
    const auto Execute = [&World](const TCHAR* Name)
    {
        IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(Name);
        IConsoleCommand* Command = Object ? Object->AsCommand() : nullptr;
        return Command && Command->Execute(TArray<FString>(), World.Get(), *GLog);
    };
    Execute(TEXT("rune.Hybrid.Play"));
    int32 PrematureBodies = 0;
    for (TActorIterator<ARuneHybridConvexActor> It(World.Get()); It; ++It) { ++PrematureBodies; }
    TestEqual(TEXT("play without local input refuses before creating bodies"), PrematureBodies, 0);
    Execute(TEXT("rune.Hybrid.Spawn"));
    FVector StageView;
    FRotator StageRotation;
    Player->GetPlayerViewPoint(StageView, StageRotation);
    const FVector StageSpawn = StageView + StageRotation.Vector() * 300;
    Execute(TEXT("rune.Hybrid.Stage"));
    Execute(TEXT("rune.Hybrid.Stage"));
    int32 StageCount = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        if (It->ActorHasTag(TEXT("RuneHybridGeneratedStage"))) { ++StageCount; }
    }
    TestEqual(TEXT("stage setup is idempotent"), StageCount, 1);
    FHitResult Boundary;
    TestTrue(TEXT("arena back wall blocks a horizontal trace"), World->LineTraceSingleByChannel(
        Boundary, StageSpawn + FVector(700, 0, 0), StageSpawn + FVector(1000, 0, 0), ECC_Visibility));
    TestTrue(TEXT("arena obstacle blocks a horizontal trace"), World->LineTraceSingleByChannel(
        Boundary, StageSpawn + FVector(250, 250, 0), StageSpawn + FVector(600, 250, 0), ECC_Visibility));

    FHitResult Support;
    TestTrue(TEXT("generated stage supports spawn location"), World->LineTraceSingleByChannel(
        Support, StageSpawn - FVector(0, 0, 60), StageSpawn - FVector(0, 0, 120), ECC_Visibility));
    TestTrue(TEXT("support is generated stage"), Support.GetActor()
        && Support.GetActor()->ActorHasTag(TEXT("RuneHybridGeneratedStage")));
    UDynamicMeshComponent* StageSurface = Support.GetActor()
        ? Support.GetActor()->FindComponentByClass<UDynamicMeshComponent>() : nullptr;
    if (TestNotNull(TEXT("stage has generated visible surface"), StageSurface))
    {
        TestTrue(TEXT("stage surface has triangles"), StageSurface->GetMesh()->TriangleCount() > 0);
        TestTrue(TEXT("stage surface follows collision support"),
            StageSurface->GetComponentLocation().Equals(Support.GetComponent()->GetComponentLocation(), .001));
        TestTrue(TEXT("visual has no duplicate collision"),
            StageSurface->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    }
    TArray<ARuneHybridConvexActor*> Bodies;
    for (TActorIterator<ARuneHybridConvexActor> It(World.Get()); It; ++It) { Bodies.Add(*It); }
    if (!TestEqual(TEXT("player command spawned one body"), Bodies.Num(), 1)) { return false; }
    ARuneHybridConvexActor* Body = Bodies[0];
    if (!TestEqual(TEXT("spawn initialized collision"), Body->Fragments.Num(), 1)) { return false; }
    Body->Fragments[0]->SetEnableGravity(false);
    Execute(TEXT("rune.Hybrid.Spawn"));
    int32 Count = 0;
    for (TActorIterator<ARuneHybridConvexActor> It(World.Get()); It; ++It) { ++Count; }
    TestEqual(TEXT("occupied spawn refuses duplicate"), Count, 1);
    TestFalse(TEXT("non-local fixture refuses controls"), Body->EnableHybridControls(Player));
    Execute(TEXT("rune.Hybrid.Controls"));
    Execute(TEXT("rune.Hybrid.ControlsOff"));
    Execute(TEXT("rune.Hybrid.ControlsOff"));
    TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>(GEngine));
    TStrongObjectPtr<ULocalPlayer> Local(NewObject<ULocalPlayer>(GEngine));
    UClass* ViewportClass = FindObject<UClass>(nullptr, TEXT("/Script/CommonUI.CommonGameViewportClient"));
    TStrongObjectPtr<UGameViewportClient> Viewport(NewObject<UGameViewportClient>(GEngine,
        ViewportClass ? ViewportClass : UGameViewportClient::StaticClass()));
    if (ViewportClass && !GEngine->GameViewportClientClass->IsChildOf(ViewportClass))
    {
        AddExpectedError(TEXT("Using CommonUI without a CommonGameViewportClient derived game viewport client"),
            EAutomationExpectedErrorFlags::Contains, 1);
    }
    Local->PlayerAdded(Viewport.Get(), 0);
    ON_SCOPE_EXIT { Body->DisableHybridControls(); Local->PlayerRemoved(); };
    Player->SetPlayer(Local.Get());
    Player->PlayerInput = NewObject<UPlayerInput>(Player);
    TestFalse(TEXT("legacy player input refuses nonfunctional controls"), Body->EnableHybridControls(Player));
    Player->PlayerInput = NewObject<UEnhancedPlayerInput>(Player);
    UEnhancedInputLocalPlayerSubsystem* InputSubsystem = Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    if (!TestNotNull(TEXT("local enhanced input subsystem"), InputSubsystem)) { return false; }
    UInputMappingContext* Existing = NewObject<UInputMappingContext>(Local.Get());
    UInputAction* ExistingAction = NewObject<UInputAction>(Existing);
    Existing->MapKey(ExistingAction, EKeys::F9);
    InputSubsystem->AddMappingContext(Existing, 0);
    if (!TestTrue(TEXT("local player controls enabled"), Body->EnableHybridControls(Player))) { return false; }
    TestTrue(TEXT("repeated enable succeeds"), Body->EnableHybridControls(Player));
    Execute(TEXT("rune.Hybrid.Play"));
    Execute(TEXT("rune.Hybrid.Play"));
    int32 PlayBodies = 0;
    int32 PlayStages = 0;
    for (TActorIterator<ARuneHybridConvexActor> It(World.Get()); It; ++It) { ++PlayBodies; }
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        if (It->ActorHasTag(TEXT("RuneHybridGeneratedStage"))) { ++PlayStages; }
    }
    TestEqual(TEXT("play reuses enrolled body"), PlayBodies, 1);
    TestEqual(TEXT("play reuses generated stage"), PlayStages, 1);
    TInlineComponentArray<UEnhancedInputComponent*> Components(Body);
    TestEqual(TEXT("repeated enable keeps one input component"), Components.Num(), 1);
    if (Components.Num() != 1) { return false; }
    FModifyContextOptions RebuildOptions;
    RebuildOptions.bForceImmediately = true;
    InputSubsystem->RequestRebuildControlMappings(RebuildOptions);
    TArray<UInputComponent*> InputStack;
    InputStack.Add(Components[0]);
    const auto Key = [&](FKey Pressed)
    {
        Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Pressed, IE_Pressed, FPlatformTime::Cycles64()));
        Player->PlayerInput->ProcessInputStack(InputStack, 1.f / 60.f, false);
        Player->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Pressed, IE_Released, FPlatformTime::Cycles64()));
        Player->PlayerInput->ProcessInputStack(InputStack, 1.f / 60.f, false);
    };
    Key(EKeys::F9);
    TestTrue(TEXT("aimed F9 heats actual selected body"),FMath::Abs(Body->GetTemperatureK(0)-303.15)<1.e-6);
    Key(EKeys::F6);
    TestEqual(TEXT("preview key retains source body"), Body->Fragments.Num(), 1);
    Key(EKeys::F7);
    if (!TestEqual(TEXT("aimed player cut publishes children"), Body->Fragments.Num(), 2)) { return false; }
    Key(EKeys::F8);
    TestEqual(TEXT("aimed child impulse key accepted"), Body->LastResult, FString(TEXT("ImpulseAccepted")));
    const uint64 BeforeResetRegion = Body->GetSourceRegionId(0);
    Key(EKeys::F5);
    TestEqual(TEXT("reset restores one whole cube"), Body->Fragments.Num(), 1);
    TestTrue(TEXT("reset issues a fresh source identity"), Body->GetSourceRegionId(0) > BeforeResetRegion);
    TestTrue(TEXT("reset restores full source volume"), FMath::Abs(Body->GetSourceVolumeCm3(0) - 1000000) < .01);
    TestTrue(TEXT("reset retains unrelated input mapping"), InputSubsystem->HasMappingContext(Existing));
    Key(EKeys::F7);
    TestEqual(TEXT("cut controls survive reset"), Body->Fragments.Num(), 2);
    const FString BeforeAimedStrafe = Body->LastResult;
    Key(EKeys::J);
    TestEqual(TEXT("aimed J strafe does not cast"), Body->LastResult, BeforeAimedStrafe);
    Key(EKeys::H);
    TestTrue(TEXT("dedicated H casts finite gravity on aimed body"), Body->GetGravityStatusRemaining() > 0);
    Body->ApplyGravityStatus(FVector::ZeroVector, 0);
    ADefaultPawn* Navigator = World->SpawnActor<ADefaultPawn>(FVector(-300, 0, 300), FRotator::ZeroRotator);
    Player->Possess(Navigator);
    Player->SetViewTarget(Camera);
    Player->SetControlRotation(FRotator::ZeroRotator);
    Key(EKeys::I);
    TestTrue(TEXT("enhanced forward input reaches native pawn movement"), Navigator->ConsumeMovementInputVector().X > .9);
    const FString BeforeStrafeResult = Body->LastResult;
    Key(EKeys::J);
    TestTrue(TEXT("enhanced left input reaches native pawn movement"), Navigator->ConsumeMovementInputVector().Y < -.9);
    TestEqual(TEXT("strafe must not cast gravity"), Body->LastResult, BeforeStrafeResult);
    TestTrue(TEXT("strafe must not start gravity lifetime"), Body->GetGravityStatusRemaining() == 0);
    Key(EKeys::H);
    TestTrue(TEXT("gravity key does not strafe even on miss"), Navigator->ConsumeMovementInputVector().IsNearlyZero());
    Key(EKeys::U);
    TestTrue(TEXT("enhanced vertical input reaches native pawn movement"), Navigator->ConsumeMovementInputVector().Z > .9);
    World->DeltaTimeSeconds = 1.f / 60.f;
    Key(EKeys::Right);
    TestTrue(TEXT("enhanced yaw is exactly 60 degrees/second independent of legacy scale"),
        FMath::Abs(Player->RotationInput.Yaw - 1) < 1.e-5);
    Player->RotationInput = FRotator::ZeroRotator;
    Key(EKeys::Down);
    TestTrue(TEXT("enhanced pitch has positive down convention and 60 degrees/second"),
        FMath::Abs(Player->RotationInput.Pitch - 1) < 1.e-5);
    Player->RotationInput = FRotator::ZeroRotator;
    World->DeltaTimeSeconds = 1.f / 30.f;
    Key(EKeys::Left);
    TestTrue(TEXT("enhanced yaw scales with elapsed frame time"),
        FMath::Abs(Player->RotationInput.Yaw + 2) < 1.e-5);
    Player->RotationInput = FRotator::ZeroRotator;
    Player->SetIgnoreLookInput(true);
    Key(EKeys::Right);
    Key(EKeys::Down);
    TestTrue(TEXT("hybrid look respects native ignore input"), Player->RotationInput.IsNearlyZero());
    Player->SetIgnoreLookInput(false);
    Player->RotationInput = FRotator::ZeroRotator;
    Player->SetViewTarget(Camera);
    Body->DisableHybridControls();
    InputStack.Reset();
    InputSubsystem->RequestRebuildControlMappings(RebuildOptions);
    TestTrue(TEXT("unrelated context survives disable"), InputSubsystem->HasMappingContext(Existing));
    Body->LastResult = TEXT("DisabledSentinel");
    Key(EKeys::F8);
    TestEqual(TEXT("disabled impulse key has no effect"), Body->LastResult, FString(TEXT("DisabledSentinel")));
    Navigator->ConsumeMovementInputVector();
    Key(EKeys::I);
    TestTrue(TEXT("disabled enhanced navigation has no effect"), Navigator->ConsumeMovementInputVector().IsNearlyZero());

    InputSubsystem->RemoveMappingContext(Existing);
    AActor* Wall = World->SpawnActor<AActor>();
    UBoxComponent* Blocker = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Blocker);
    Wall->AddInstanceComponent(Blocker);
    Blocker->SetBoxExtent(FVector(10, 100, 100));
    Blocker->SetWorldLocation(FVector(100, 0, 300));
    Blocker->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Blocker->SetCollisionResponseToAllChannels(ECR_Block);
    Blocker->RegisterComponent();
    FHitResult Occlusion;
    TestTrue(TEXT("wall blocks visibility ray"), World->LineTraceSingleByChannel(Occlusion, FVector(0, 0, 300), FVector(300, 0, 300), ECC_Visibility));
    TestTrue(TEXT("wall is nearest hit"), Occlusion.GetActor() == Wall);
    Execute(TEXT("rune.Hybrid.Cut"));
    TestEqual(TEXT("occluder prevents cutting enrolled body behind it"), Body->Fragments.Num(), 2);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridSupportedCut, "Game.Runes.Physics.Hybrid.SupportedSpinningCut",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridSupportedCut::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridSupportedCut"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    AActor* Stage = World->SpawnActor<AActor>();
    UBoxComponent* Floor = NewObject<UBoxComponent>(Stage);
    Stage->SetRootComponent(Floor);
    Stage->AddInstanceComponent(Floor);
    Floor->SetBoxExtent(FVector(400, 400, 20));
    Floor->SetWorldLocation(FVector(0, 0, -20));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetCollisionResponseToAllChannels(ECR_Block);
    Floor->RegisterComponent();
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(FVector(0, 0, 130), FRotator::ZeroRotator);
    if (!Body || !Body->InitializeBody())
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World.Get());
        return false;
    }
    Body->Fragments[0]->SetPhysicsAngularVelocityInRadians(FVector(0, 0, 1));
    Body->Fragments[0]->SetPhysicsLinearVelocity(FVector(30, 0, 0));
    const bool Cut = Body->CutFragment(0, FVector(0, 0, 130), FVector::ForwardVector);
    TestTrue(TEXT("supported spinning parent replacement accepted"), Cut);
    if (!Cut)
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World.Get());
        return false;
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Body, Frame = 0, LastFrame = GFrameCounter,
            Lowest = 10000.0, Highest = -10000.0]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f / 60.f);
            for (UDynamicMeshComponent* Child : Body->Fragments)
            {
                const FVector Center = Child->GetCenterOfMass();
                Lowest = FMath::Min(Lowest, Center.Z);
                Highest = FMath::Max(Highest, Center.Z);
            }
            if (++Frame < 180) { return false; }
            TestEqual(TEXT("two children remain independently active"), Body->Fragments.Num(), 2);
            TestTrue(TEXT("gravity actually lowered children"), Lowest < 100);
            TestTrue(TEXT("no sibling collision launch"), Highest < 160);
            for (UDynamicMeshComponent* Child : Body->Fragments)
            {
                const FVector Center = Child->GetCenterOfMass();
                const FVector Velocity = Child->GetPhysicsLinearVelocity();
                const FVector Omega = Child->GetPhysicsAngularVelocityInRadians();
                AddInfo(FString::Printf(TEXT("HYBRID_SUPPORT frames=%d center=%s velocity=%s omega=%s minZ=%g maxZ=%g"),
                    Frame, *Center.ToString(), *Velocity.ToString(), *Omega.ToString(), Lowest, Highest));
                TestTrue(TEXT("child stays above collision support"), Center.Z > 15 && Center.Z < 90);
                TestTrue(TEXT("contact motion settles without explosion"), !Velocity.ContainsNaN() && Velocity.Size() < 20);
                TestTrue(TEXT("angular motion remains finite and bounded"), !Omega.ContainsNaN() && Omega.Size() < 5);
                TestTrue(TEXT("child remains collision ready"), Child->BodyInstance.IsValidBodyInstance());
            }
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridArenaContact, "Game.Runes.Physics.Hybrid.ArenaContact",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridArenaContact::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridArenaContact"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    APlayerController* Player = World->SpawnActor<APlayerController>();
    World->AddController(Player);
    AActor* Camera = World->SpawnActor<AActor>();
    USceneComponent* CameraRoot = NewObject<USceneComponent>(Camera);
    Camera->SetRootComponent(CameraRoot);
    Camera->AddInstanceComponent(CameraRoot);
    CameraRoot->RegisterComponent();
    Camera->SetActorLocation(FVector(0, 0, 300));
    Player->SetViewTarget(Camera);
    Player->SetControlRotation(FRotator::ZeroRotator);
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    IConsoleManager::Get().ProcessUserConsoleInput(TEXT("rune.Hybrid.Stage"), *GLog, World.Get());
    FVector View;
    FRotator Rotation;
    Player->GetPlayerViewPoint(View, Rotation);
    const FVector Spawn = View + Rotation.Vector() * 300;
    IConsoleManager::Get().ProcessUserConsoleInput(TEXT("rune.Hybrid.Ring"), *GLog, World.Get());
    ARuneHybridConvexActor* SpawnedRing = nullptr;
    for (TActorIterator<ARuneHybridConvexActor> It(World.Get()); It; ++It) { SpawnedRing = *It; }
    if (!TestTrue(TEXT("ring command spawns above existing generated support"),IsValid(SpawnedRing)))
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World.Get());
        return false;
    }
    TestEqual(TEXT("ring command has eight source cells"),SpawnedRing->GetCompositionCellCount(0),8);
    TestTrue(TEXT("ring reset does not hit support at initial pose"),SpawnedRing->ResetBody());
    SpawnedRing->Destroy();
    ARuneHybridConvexActor* Moving = World->SpawnActor<ARuneHybridConvexActor>(Spawn + FVector(100, 250, 0), FRotator::ZeroRotator);
    ARuneHybridConvexActor* Target = World->SpawnActor<ARuneHybridConvexActor>(Spawn + FVector(250, 250, 0), FRotator::ZeroRotator);
    if (Moving && Moving->Fragments.IsEmpty()) { Moving->InitializeBody(); }
    if (Target && Target->Fragments.IsEmpty()) { Target->InitializeBody(); }
    if (!Moving || !Target || Moving->Fragments.Num() != 1 || Target->Fragments.Num() != 1)
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World.Get());
        return false;
    }
    Moving->Fragments[0]->SetPhysicsLinearVelocity(FVector(600, 0, 0));
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Moving, Target, Spawn, Frame = 0, LastFrame = GFrameCounter,
            PeakTargetSpeed = 0.0, MaxTargetX = -10000.0]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f / 60.f);
            const FVector Center = Target->Fragments[0]->GetCenterOfMass();
            PeakTargetSpeed = FMath::Max(PeakTargetSpeed, Target->Fragments[0]->GetPhysicsLinearVelocity().X);
            MaxTargetX = FMath::Max(MaxTargetX, Center.X - Spawn.X);
            if (++Frame < 180) { return false; }
            AddInfo(FString::Printf(TEXT("HYBRID_ARENA frames=%d peakTargetVx=%g maxTargetX=%g final=%s"),
                Frame, PeakTargetSpeed, MaxTargetX, *Center.ToString()));
            TestTrue(TEXT("native body contact transfers forward motion"), PeakTargetSpeed > 20);
            TestTrue(TEXT("target actually moves toward obstacle"), MaxTargetX > 260);
            TestTrue(TEXT("generated obstacle stops target before far face"), MaxTargetX < 365);
            for (ARuneHybridConvexActor* Body : {Moving, Target})
            {
                const FVector Position = Body->Fragments[0]->GetCenterOfMass();
                const FVector Velocity = Body->Fragments[0]->GetPhysicsLinearVelocity();
                TestTrue(TEXT("arena floor retains dynamic bodies"), Position.Z > Spawn.Z - 50);
                TestTrue(TEXT("arena contact settles without nonfinite explosion"), !Velocity.ContainsNaN() && Velocity.Size() < 20);
            }
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridBulkHeat, "Game.Runes.Physics.Hybrid.BulkHeat",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridBulkHeat::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridBulkHeat"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World.Get());
    };
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>();
    if (!Body || !Body->InitializeBody()) { return false; }
    const FGuid Operation = FGuid::NewGuid();
    if (!TestTrue(TEXT("bulk heat command accepted"), Body->HeatFragment(0,80000,Operation))) { return false; }
    TestTrue(TEXT("80kJ/(10kg*800J/kgK) gives 10K"),FMath::Abs(Body->GetTemperatureK(0)-303.15)<1.e-6);
    TestFalse(TEXT("duplicate operation cannot deposit twice"),Body->HeatFragment(0,80000,Operation));
    TestFalse(TEXT("invalid operation refuses"),Body->HeatFragment(0,100,FGuid()));
    const FGuid RetryOperation = FGuid::NewGuid();
    TestFalse(TEXT("nonfinite heat refuses"),Body->HeatFragment(0,std::numeric_limits<double>::infinity(),RetryOperation));
    TestTrue(TEXT("refused operation can retry valid zero deposit"),Body->HeatFragment(0,0,RetryOperation));
    TestFalse(TEXT("negative absolute temperature refuses"),Body->HeatFragment(0,-1.e10,FGuid::NewGuid()));
    TestFalse(TEXT("invalid selection refuses"),Body->HeatFragment(9,100,FGuid::NewGuid()));
    TestTrue(TEXT("refusals preserve thermal state"),FMath::Abs(Body->GetTemperatureK(0)-303.15)<1.e-6);
    if (!TestTrue(TEXT("heated cube cuts"),Body->CutFragment(0,FVector::ZeroVector,FVector::ForwardVector))) { return false; }
    double Energy=0;
    for (int32 I=0; I<Body->Fragments.Num(); ++I)
    {
        TestTrue(TEXT("children inherit uniform bulk temperature"),FMath::Abs(Body->GetTemperatureK(I)-303.15)<1.e-6);
        Energy+=Body->Fragments[I]->GetMass()*Body->GetSpecificHeatJPerKgK(I)*(Body->GetTemperatureK(I)-293.15);
    }
    TestTrue(TEXT("split conserves deposited thermal energy"),FMath::Abs(Energy-80000)<.1);
    TestFalse(TEXT("duplicate after split cannot reheat child"),Body->HeatFragment(1,80000,Operation));
    TestTrue(TEXT("reset original cube"),Body->ResetBody());
    TestTrue(TEXT("reset restores ambient"),FMath::Abs(Body->GetTemperatureK(0)-293.15)<1.e-6);
    TestFalse(TEXT("reset does not erase exactly once history"),Body->HeatFragment(0,80000,Operation));
    Body->Destroy();

    TArray<FIntVector> Cells;
    TArray<FName> Materials;
    for (int32 X=-1; X<=1; ++X)
    {
        for (int32 Y=-1; Y<=1; ++Y)
        {
            if (X || Y) { Cells.Add(FIntVector(X,Y,0)); Materials.Add(TEXT("NominalLowCapacity")); }
        }
    }
    RuneHybridVoxelSource::FRegion Source;
    RuneHybridVoxelSource::EFailure Failure;
    if (!RuneHybridVoxelSource::Create(Cells,Materials,20,FVector3d::ZeroVector,Source,Failure)) { return false; }
    ARuneHybridConvexActor* Ring = World->SpawnActor<ARuneHybridConvexActor>(FVector(500,0,0),FRotator::ZeroRotator);
    Ring->SpecificHeatJPerKgK=400;
    if (!TestTrue(TEXT("configured uniform ring initializes"),Ring->InitializeComposition(Source))) { return false; }
    Ring->SpecificHeatJPerKgK=999;
    TestTrue(TEXT("ring heat accepted"),Ring->HeatFragment(0,80000,FGuid::NewGuid()));
    TestTrue(TEXT("captured profile gives 20K not later edited value"),FMath::Abs(Ring->GetTemperatureK(0)-313.15)<1.e-6);
    if (!TestTrue(TEXT("heated compound cuts"),Ring->CutFragment(0,FVector(500,0,0),FVector::ForwardVector))) { return false; }
    Energy=0;
    for (int32 I=0; I<Ring->Fragments.Num(); ++I)
    {
        Energy+=Ring->Fragments[I]->GetMass()*Ring->GetSpecificHeatJPerKgK(I)*(Ring->GetTemperatureK(I)-293.15);
    }
    TestTrue(TEXT("compound thermal partition energy"),FMath::Abs(Energy-80000)<.1);
    TestTrue(TEXT("ring reset retains original composition"),Ring->ResetBody());
    TestEqual(TEXT("ring reset eight source cells"),Ring->GetCompositionCellCount(0),8);
    TestTrue(TEXT("ring reset volume not cube"),FMath::Abs(Ring->GetCompositionVolumeCm3(0)-64000)<.01);
    FHitResult Hit;
    TestFalse(TEXT("reset retains physical hole"),World->LineTraceSingleByChannel(Hit,
        FVector(500,0,-100),FVector(500,0,100),ECC_Visibility));
    for (int32 I=0; I<1023; ++I)
    {
        if (!Ring->HeatFragment(0,0,FGuid::NewGuid())) { AddError(TEXT("heat history filled prematurely")); return false; }
    }
    TestFalse(TEXT("history capacity refuses without clearing deduplication"),Ring->HeatFragment(0,80000,FGuid::NewGuid()));
    TestEqual(TEXT("explicit history refusal"),Ring->LastResult,FString(TEXT("HeatRefused:OperationHistoryCapacity")));
    TestTrue(TEXT("capacity refusal preserves temperature"),FMath::Abs(Ring->GetTemperatureK(0)-293.15)<1.e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridLocalExposure, "Game.Runes.Physics.Hybrid.LocalExposure",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridLocalExposure::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridLocalExposure"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT
    {
        if (World.IsValid())
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>();
    if (!Body || !Body->InitializeBody()) { return false; }
    UDynamicMeshComponent* Original = Body->Fragments[0];
    const FGuid Weak = FGuid::NewGuid();
    if (!TestTrue(TEXT("weak exposure accepts momentum without fracture"),Body->ExposeFragment(0,
        FVector(50,0,0),FVector::ForwardVector,FVector(1000,0,0),1,Weak))) { return false; }
    TestEqual(TEXT("weak work retains parent"),Body->Fragments[0].Get(),Original);
    Original->SetEnableGravity(false);
    Original->SetLinearDamping(0);
    Original->SetAngularDamping(0);
    TestFalse(TEXT("duplicate exposure refuses"),Body->ExposeFragment(0,FVector(50,0,0),
        FVector::ForwardVector,FVector(1000,0,0),1,Weak));
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Body, Original, Weak, Frame=0, LastFrame=GFrameCounter]() mutable
        {
            if (LastFrame==GFrameCounter) { return false; }
            LastFrame=GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            if (++Frame==1)
            {
                TestTrue(TEXT("weak native momentum gives100cm/s once"),
                    Original->GetPhysicsLinearVelocity().Equals(FVector(100,0,0),.01));
                const FVector Point=Original->GetComponentTransform().TransformPosition(FVector(50,0,0));
                TestFalse(TEXT("negative work refuses"),Body->ExposeFragment(0,Point,
                    FVector::ForwardVector,FVector(1000,0,0),-1,FGuid::NewGuid()));
                TestFalse(TEXT("deep interior refuses without impulse"),Body->ExposeFragment(0,
                    Original->GetComponentLocation(),FVector::ForwardVector,FVector(1000,0,0),1.e8,FGuid::NewGuid()));
                TestEqual(TEXT("refusals preserve parent"),Body->Fragments[0].Get(),Original);
                Body->ChipWorkJPerCm3=999;
                const FGuid Strong=FGuid::NewGuid();
                const bool Accepted=Body->ExposeFragment(0,Point,FVector::ForwardVector,
                    FVector(1000,0,0),10001,Strong);
                TestTrue(TEXT("captured nominal work detaches cap"),Accepted);
                TestEqual(TEXT("two pieces not explosion"),Body->Fragments.Num(),2);
                TestFalse(TEXT("duplicate after replacement refuses"),Body->ExposeFragment(0,Point,
                    FVector::ForwardVector,FVector(1000,0,0),10001,Strong));
                for (UDynamicMeshComponent* Part : Body->Fragments)
                {
                    Part->SetEnableGravity(false); Part->SetLinearDamping(0); Part->SetAngularDamping(0);
                }
                return false;
            }
            double Volume=0,Mass=0; FVector Momentum=FVector::ZeroVector;
            for (int32 I=0; I<Body->Fragments.Num(); ++I)
            {
                UDynamicMeshComponent* Part=Body->Fragments[I];
                TestTrue(TEXT("native chip collision ready"),Part->IsSimulatingPhysics() && Part->BodyInstance.IsValidBodyInstance());
                Volume+=Body->GetCompositionVolumeCm3(I); Mass+=Part->GetMass();
                Momentum+=Part->GetPhysicsLinearVelocity()*Part->GetMass();
            }
            AddInfo(FString::Printf(TEXT("HYBRID_EXPOSURE integrated_momentum=%s"),*Momentum.ToString()));
            TestTrue(TEXT("source volume conserved"),FMath::Abs(Volume-1000000)<.1);
            TestTrue(TEXT("10kg conserved"),FMath::Abs(Mass-10)<.001);
            TestTrue(TEXT("two operations native momentum2000"),Momentum.Equals(FVector(2000,0,0),.1));
            if (Body->Fragments.Num()==2)
            {
                TestTrue(TEXT("cap10percent"),FMath::Abs(FMath::Min(Body->GetCompositionVolumeCm3(0),
                    Body->GetCompositionVolumeCm3(1))-100000)<.1);
            }
            TestTrue(TEXT("reset accepted"),Body->ResetBody());
            TestFalse(TEXT("reset preserves exposure operation history"),Body->ExposeFragment(0,FVector(50,0,0),
                FVector::ForwardVector,FVector(1000,0,0),1,Weak));
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridAftershock, "Game.Runes.Physics.Hybrid.Aftershock",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridAftershock::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridAftershock"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT
    {
        if (World.IsValid())
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    ARuneHybridConvexActor* Soft = World->SpawnActor<ARuneHybridConvexActor>(FVector(200,0,0),FRotator::ZeroRotator);
    ARuneHybridConvexActor* Tough = World->SpawnActor<ARuneHybridConvexActor>(FVector(200,500,0),FRotator::ZeroRotator);
    if (!Soft || !Tough) { return false; }
    Tough->ChipWorkJPerCm3=.3;
    if (!Soft->InitializeBody() || !Tough->InitializeBody()) { return false; }
    for (ARuneHybridConvexActor* Body : {Soft,Tough})
    {
        if (!Body->CutFragment(0,Body->GetActorLocation(),FVector::RightVector)) { return false; }
    }
    const FGuid Operation=FGuid::NewGuid();
    TestFalse(TEXT("invalid radius refuses"),Soft->Aftershock(FVector::ZeroVector,0,1000,20000,Operation));
    TestFalse(TEXT("empty wave refuses without consuming identity"),Soft->Aftershock(FVector(-1000,0,0),50,1000,20000,Operation));
    if (!TestTrue(TEXT("valid wave reaches snapshotted soft fragments"),Soft->Aftershock(
        FVector::ZeroVector,500,1000,20000,Operation))) { return false; }
    TestEqual(TEXT("each original chips once, children not recursively visited"),Soft->Fragments.Num(),4);
    TestFalse(TEXT("same event cannot hit newly created children"),Soft->Aftershock(FVector::ZeroVector,500,1000,20000,Operation));
    if (!TestTrue(TEXT("same wave identity allowed on different enrolled actor"),Tough->Aftershock(
        FVector(0,500,0),500,1000,20000,Operation))) { return false; }
    TestEqual(TEXT("tough profile momentum only under same work"),Tough->Fragments.Num(),2);
    for (ARuneHybridConvexActor* Body : {Soft,Tough})
    {
        double Volume=0,Mass=0;
        for (int32 I=0; I<Body->Fragments.Num(); ++I)
        {
            UDynamicMeshComponent* Part=Body->Fragments[I];
            Part->SetEnableGravity(false); Part->SetLinearDamping(0); Part->SetAngularDamping(0);
            TestTrue(TEXT("collision-ready wave output"),Part->IsSimulatingPhysics());
            Volume+=Body->GetCompositionVolumeCm3(I); Mass+=Part->GetMass();
        }
        TestTrue(TEXT("wave conserves composition"),FMath::Abs(Volume-1.e6)<.1);
        TestTrue(TEXT("wave conserves mass"),FMath::Abs(Mass-10)<.001);
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld=MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,RetainedWorld,Soft,Tough,Operation,Frame=0,LastFrame=GFrameCounter]() mutable
        {
            if (LastFrame==GFrameCounter) { return false; }
            LastFrame=GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            if (++Frame<3) { return false; }
            FVector SoftMomentum=FVector::ZeroVector,ToughMomentum=FVector::ZeroVector;
            for (UDynamicMeshComponent* Part : Soft->Fragments)
            {
                SoftMomentum+=Part->GetPhysicsLinearVelocity()*Part->GetMass();
            }
            for (UDynamicMeshComponent* Part : Tough->Fragments)
            {
                ToughMomentum+=Part->GetPhysicsLinearVelocity()*Part->GetMass();
            }
            AddInfo(FString::Printf(TEXT("HYBRID_AFTERSHOCK soft=%s tough=%s"),
                *SoftMomentum.ToString(),*ToughMomentum.ToString()));
            TestTrue(TEXT("weak tough neighbors actually move without explosion"),ToughMomentum.X>1000 && ToughMomentum.X<1500);
            TestTrue(TEXT("same external momentum independent of nominal fracture profile"),SoftMomentum.Equals(ToughMomentum,.5));
            TestTrue(TEXT("wave reset accepted"),Soft->ResetBody());
            TestFalse(TEXT("reset retains wave identity"),Soft->Aftershock(FVector::ZeroVector,500,1000,20000,Operation));
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridMotionField, "Game.Runes.Physics.Hybrid.MotionField",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridMotionField::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridMotionField"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    ARuneHybridConvexActor* Field=World->SpawnActor<ARuneHybridConvexActor>();
    ARuneHybridConvexActor* Drag=World->SpawnActor<ARuneHybridConvexActor>(FVector(0,500,0),FRotator::ZeroRotator);
    ARuneHybridConvexActor* Control=World->SpawnActor<ARuneHybridConvexActor>(FVector(0,1000,0),FRotator::ZeroRotator);
    if (!Field || !Drag || !Control) { return false; }
    for (ARuneHybridConvexActor* Body : {Field,Drag,Control})
    {
        if (Body->Fragments.IsEmpty() && !Body->InitializeBody())
        {
            World->DestroyWorld(false); GEngine->DestroyWorldContext(World.Get()); return false;
        }
        if (!Body->HasActorBegunPlay()) { Body->DispatchBeginPlay(); }
        Body->Fragments[0]->SetEnableGravity(false);
        Body->Fragments[0]->SetLinearDamping(0);
    }
    TestFalse(TEXT("disabled by default"),Field->IsActorTickEnabled());
    if (!TestTrue(TEXT("bounded extra acceleration accepted"),Field->ConfigureMotionField(FVector(120,0,0),0)))
    {
        World->DestroyWorld(false); GEngine->DestroyWorldContext(World.Get()); return false;
    }
    TestFalse(TEXT("negative drag refuses"),Field->ConfigureMotionField(FVector::ZeroVector,-1));
    TestFalse(TEXT("unbounded acceleration refuses"),Field->ConfigureMotionField(FVector(5001,0,0),0));
    TestTrue(TEXT("refusal retains field"),Field->GetExtraAcceleration().Equals(FVector(120,0,0)));
    TestTrue(TEXT("drag accepted"),Drag->ConfigureMotionField(FVector::ZeroVector,2));
    TestFalse(TEXT("native drag needs no actor force tick"),Drag->IsActorTickEnabled());
    Drag->Fragments[0]->SetPhysicsLinearVelocity(FVector(100,0,0));
    Control->Fragments[0]->SetPhysicsLinearVelocity(FVector(100,0,0));
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld=MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,RetainedWorld,Field,Drag,Control,Frame=0,LastFrame=GFrameCounter]() mutable
        {
            if (LastFrame==GFrameCounter) { return false; }
            LastFrame=GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            ++Frame;
            if (Frame==15)
            {
                const FVector Center=Field->Fragments[0]->GetComponentLocation();
                TestTrue(TEXT("live accelerated parent cuts"),Field->CutFragment(0,Center+FVector(0,10,0),FVector::RightVector));
                TestEqual(TEXT("two native children"),Field->Fragments.Num(),2);
                TestTrue(TEXT("drag body cuts in motion"),Drag->CutFragment(0,
                    Drag->Fragments[0]->GetComponentLocation(),FVector::RightVector));
                for (UDynamicMeshComponent* Part : Drag->Fragments)
                {
                    TestEqual(TEXT("cut inherits native drag"),Part->GetLinearDamping(),2.f);
                }
            }
            if (Frame<30) { return false; }
            FVector Momentum=FVector::ZeroVector;
            for (UDynamicMeshComponent* Part : Field->Fragments)
            {
                Momentum+=Part->GetPhysicsLinearVelocity()*Part->GetMass();
            }
            double DragSpeed=0;
            for (UDynamicMeshComponent* Part : Drag->Fragments)
            {
                DragSpeed+=Part->GetPhysicsLinearVelocity().X*Part->GetMass()/10.;
            }
            AddInfo(FString::Printf(TEXT("HYBRID_MOTION_FIELD frames=30 momentum=%s dragSpeed=%.6f control=%.6f"),
                *Momentum.ToString(),DragSpeed,Control->Fragments[0]->GetPhysicsLinearVelocity().X));
            TestTrue(TEXT("native acceleration once across unequal motion stages"),Momentum.Equals(FVector(600,0,0),25));
            TestTrue(TEXT("native drag decays velocity"),DragSpeed>32 && DragSpeed<42);
            TestTrue(TEXT("unenrolled control not affected"),FMath::Abs(Control->Fragments[0]->GetPhysicsLinearVelocity().X-100)<.01);
            TestTrue(TEXT("field can change after cut"),Field->ConfigureMotionField(FVector(0,0,-200),3));
            for (UDynamicMeshComponent* Part : Field->Fragments)
            {
                TestEqual(TEXT("drag applies to every child"),Part->GetLinearDamping(),3.f);
            }
            TestTrue(TEXT("reset with configured field"),Field->ResetBody());
            TestEqual(TEXT("reset keeps configured drag"),Field->Fragments[0]->GetLinearDamping(),3.f);
            TestTrue(TEXT("reset keeps extra gravity"),Field->GetExtraAcceleration().Equals(FVector(0,0,-200)));
            TestTrue(TEXT("explicit off accepted"),Field->ConfigureMotionField(FVector::ZeroVector,0));
            TestFalse(TEXT("off disables tick"),Field->IsActorTickEnabled());
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridGrab, "Game.Runes.Physics.Hybrid.GrabDrag",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridGrab::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridGrab"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>();
    if (!Body) { return false; }
    if (Body->Fragments.IsEmpty()) { Body->InitializeBody(); }
    if (Body->Fragments.IsEmpty()) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World.Get()); return false; }
    if (!Body->HasActorBegunPlay()) { Body->DispatchBeginPlay(); }
    Body->Fragments[0]->SetEnableGravity(false);
    AActor* WallActor = World->SpawnActor<AActor>();
    UBoxComponent* Wall = NewObject<UBoxComponent>(WallActor);
    WallActor->SetRootComponent(Wall);
    WallActor->AddInstanceComponent(Wall);
    Wall->SetMobility(EComponentMobility::Static);
    Wall->SetCollisionObjectType(ECC_WorldStatic);
    Wall->SetBoxExtent(FVector(10,300,300));
    Wall->SetWorldLocation(FVector(200,0,0));
    Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Wall->SetCollisionResponseToAllChannels(ECR_Block);
    Wall->RegisterComponent();
    AddInfo(FString::Printf(TEXT("HYBRID_GRAB wall=%s physics=%d actorCollision=%d"),*Wall->GetComponentLocation().ToString(),Wall->IsPhysicsStateCreated(),WallActor->GetActorEnableCollision()));
    TestFalse(TEXT("remote surface refuses"),Body->GrabFragment(0,FVector(-500,0,0)));
    TestTrue(TEXT("native surface grab accepted"),Body->GrabFragment(0,FVector(50,0,0)));
    TestFalse(TEXT("second grab refuses"),Body->GrabFragment(0,FVector(50,0,0)));
    TestFalse(TEXT("unbounded target refuses"),Body->SetGrabTarget(FVector(5000,0,0)));
    TestTrue(TEXT("target beyond wall admitted as spring target"),Body->SetGrabTarget(FVector(400,0,0)));
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld=MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,RetainedWorld,Body,Wall,Frame=0,LastFrame=GFrameCounter]() mutable
        {
            if (LastFrame==GFrameCounter) { return false; }
            LastFrame=GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            ++Frame;

            if (Frame==90)
            {
                const double X=Body->Fragments[0]->GetComponentLocation().X;
                AddInfo(FString::Printf(TEXT("HYBRID_GRAB blocked_x=%.6f"),X));
                TestTrue(TEXT("native spring actually pulls"),X>70);
                TestTrue(TEXT("wall blocks held body without teleport"),X<151);
                Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            if (Frame<150) { return false; }
            const FVector Center=Body->Fragments[0]->GetComponentLocation();
            AddInfo(FString::Printf(TEXT("HYBRID_GRAB unblocked_x=%.6f"),Center.X));
            TestTrue(TEXT("removing wall permits continued native pull"),Center.X>220);
            TestFalse(TEXT("refused cut retains grab"),Body->CutFragment(0,Center+FVector(1000,0,0),FVector::ForwardVector));
            TestTrue(TEXT("failed transaction keeps constraint"),Body->IsGrabbing());
            TestTrue(TEXT("held body cuts"),Body->CutFragment(0,Center,FVector::RightVector));
            TestFalse(TEXT("successful replacement releases retired parent"),Body->IsGrabbing());
            TestTrue(TEXT("grab new child"),Body->GrabFragment(0,Body->Fragments[0]->GetComponentLocation()+FVector(50,-25,0)));
            Body->DisableHybridControls();
            TestFalse(TEXT("controls off releases"),Body->IsGrabbing());
            TestTrue(TEXT("regrab child"),Body->GrabFragment(0,Body->Fragments[0]->GetComponentLocation()+FVector(50,-25,0)));
            TestTrue(TEXT("reset stages before release"),Body->ResetBody());
            TestFalse(TEXT("reset releases"),Body->IsGrabbing());
            TestFalse(TEXT("no force or grab disables actor tick"),Body->IsActorTickEnabled());
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridRoomLoad, "Game.Runes.Physics.Hybrid.RoomLoad",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridRoomLoad::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridRoomLoad"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    bool Retained = false;
    ON_SCOPE_EXIT
    {
        if (!Retained)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    TArray<ARuneHybridConvexActor*> Bodies;
    Bodies.Reserve(4);
    for (int32 I = 0; I < 4; ++I)
    {
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        Cells.Reserve(26);
        Materials.Reserve(26);
        const int32 Layers = 1;
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                for (int32 Z = -(Layers / 2); Z <= Layers / 2; ++Z)
                {
                    if (X || Y || Z)
                    {
                        Cells.Add(FIntVector(X, Y, Z));
                        Materials.Add(TEXT("Stone"));
                    }
                }
            }
        }
        RuneHybridVoxelSource::FRegion Source;
        RuneHybridVoxelSource::EFailure Failure;
        if (!TestTrue(TEXT("load source created"), RuneHybridVoxelSource::Create(Cells, Materials, 20,
            FVector3d::ZeroVector, Source, Failure))) { return false; }
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(
            FVector(0, I * 200, 0), FRotator::ZeroRotator);
        if (!Body || !TestTrue(TEXT("load body initialized"), Body->InitializeComposition(Source))) { return false; }
        Bodies.Add(Body);
    }
    for (int32 Cycle = 0; Cycle < 12; ++Cycle)
    {
        for (int32 I = 0; I < Bodies.Num(); ++I)
        {
            ARuneHybridConvexActor* Body = Bodies[I];
            const int32 Cells = 8;
            const FVector Origin = Body->GetActorLocation();
            double Start = FPlatformTime::Seconds();
            const bool Reset = Body->ResetBody();
            const double ResetMs = (FPlatformTime::Seconds() - Start) * 1000;
            if (!TestTrue(TEXT("load reset admitted"), Reset)) { return false; }
            UDynamicMeshComponent* Parent = Body->Fragments[0];
            const uint64 Id = Body->GetSourceRegionId(0);
            const double Volume = Body->GetCompositionVolumeCm3(0);
            Parent->SetEnableGravity(false);
            Parent->SetPhysicsLinearVelocity(FVector(10, 0, 0));
            Start = FPlatformTime::Seconds();
            const bool Refused = !Body->CutFragment(0, Origin + FVector(1000, 0, 0), FVector::ForwardVector);
            const double RefuseMs = (FPlatformTime::Seconds() - Start) * 1000;
            TestTrue(TEXT("load outside cut refused"), Refused);
            TestEqual(TEXT("load refusal preserves component"), Body->Fragments[0].Get(), Parent);
            TestEqual(TEXT("load refusal preserves source identity"), Body->GetSourceRegionId(0), Id);
            TestTrue(TEXT("load refusal preserves velocity"), Parent->GetPhysicsLinearVelocity().Equals(FVector(10, 0, 0), .001));
            Start = FPlatformTime::Seconds();
            const bool First = Body->CutFragment(0, Origin, FVector::ForwardVector);
            const double FirstMs = (FPlatformTime::Seconds() - Start) * 1000;
            if (!TestTrue(TEXT("load first cut accepted"), First)) { return false; }
            Start = FPlatformTime::Seconds();
            const bool Second = Body->CutFragment(0, Origin, FVector::RightVector);
            const double SecondMs = (FPlatformTime::Seconds() - Start) * 1000;
            if (!TestTrue(TEXT("load repeated child cut accepted"), Second)) { return false; }
            TestEqual(TEXT("load repeated cuts leave three fragments"), Body->Fragments.Num(), 3);
            double Mass = 0, AfterVolume = 0;
            int32 Hulls = 0, RetainedCells = 0;
            for (int32 Part = 0; Part < Body->Fragments.Num(); ++Part)
            {
                UDynamicMeshComponent* Fragment = Body->Fragments[Part];
                TestTrue(TEXT("load all children collision ready"), Fragment->IsSimulatingPhysics() && Fragment->IsPhysicsStateCreated());
                Fragment->SetEnableGravity(false);
                Mass += Fragment->GetMass();
                AfterVolume += Body->GetCompositionVolumeCm3(Part);
                Hulls += Fragment->GetBodySetup()->AggGeom.ConvexElems.Num();
                RetainedCells += Body->GetCompositionCellCount(Part);
            }
            TestTrue(TEXT("load source volume retained"), FMath::Abs(AfterVolume - Volume) < .01);
            TestTrue(TEXT("load native mass retained"), FMath::Abs(Mass - 10) < .001);
            AddInfo(FString::Printf(TEXT("HYBRID_LOAD cycle=%d actor=%d source_cells=%d fragments=%d hulls=%d retained_cells=%d reset_ms=%.6f refusal_ms=%.6f cut1_ms=%.6f cut2_ms=%.6f"),
                Cycle, I, Cells, Body->Fragments.Num(), Hulls, RetainedCells, ResetMs, RefuseMs, FirstMs, SecondMs));
        }
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    TArray<FVector> InitialPositions;
    InitialPositions.Reserve(12);
    for (ARuneHybridConvexActor* Body : Bodies)
    {
        for (UDynamicMeshComponent* Fragment : Body->Fragments)
        {
            InitialPositions.Add(Fragment->GetComponentLocation());
        }
    }
    Retained = true;
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Bodies, InitialPositions, Frame = 0, LastFrame = GFrameCounter]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            const double Start = FPlatformTime::Seconds();
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f / 60.f);
            const double TickMs = (FPlatformTime::Seconds() - Start) * 1000;
            AddInfo(FString::Printf(TEXT("HYBRID_LOAD_TICK frame=%d bodies=12 world_tick_ms=%.6f"), Frame, TickMs));
            if (++Frame < 180) { return false; }
            int32 Moving = 0;
            int32 PartIndex = 0;
            for (ARuneHybridConvexActor* Body : Bodies)
            {
                for (UDynamicMeshComponent* Fragment : Body->Fragments)
                {
                    TestTrue(TEXT("load children remain simulated"), Fragment->IsSimulatingPhysics());
                    TestFalse(TEXT("load finite native trajectory"), Fragment->GetComponentLocation().ContainsNaN());
                    const double DeltaX = Fragment->GetComponentLocation().X - InitialPositions[PartIndex++].X;
                    AddInfo(FString::Printf(TEXT("HYBRID_LOAD_MOTION part=%d dx=%.6f velocity=%s"), PartIndex, DeltaX, *Fragment->GetPhysicsLinearVelocity().ToString()));
                    if (DeltaX > 5) { ++Moving; }
                }
            }
            TestEqual(TEXT("all twelve load children actually move"), Moving, 12);
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridShellMotion, "Game.Runes.Physics.Hybrid.ShellMotion",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridShellMotion::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridShellMotion"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    bool Retained = false;
    ON_SCOPE_EXIT
    {
        if (!Retained)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    TArray<ARuneHybridConvexActor*> Bodies;
    Bodies.Reserve(4);
    for (int32 I = 0; I < 4; ++I)
    {
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        Cells.Reserve(26);
        Materials.Reserve(26);
        const int32 Layers = I == 0 ? 1 : 3;
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                for (int32 Z = -(Layers / 2); Z <= Layers / 2; ++Z)
                {
                    if (X || Y || Z)
                    {
                        Cells.Add(FIntVector(X, Y, Z));
                        Materials.Add(TEXT("Stone"));
                    }
                }
            }
        }
        RuneHybridVoxelSource::FRegion Source;
        RuneHybridVoxelSource::EFailure Failure;
        if (!TestTrue(TEXT("load source created"), RuneHybridVoxelSource::Create(Cells, Materials, 20,
            FVector3d::ZeroVector, Source, Failure))) { return false; }
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(
            FVector(0, I * 200, 0), FRotator::ZeroRotator);
        if (!Body || !TestTrue(TEXT("load body initialized"), Body->InitializeComposition(Source))) { return false; }
        Bodies.Add(Body);
    }
    for (int32 Cycle = 0; Cycle < 1; ++Cycle)
    {
        for (int32 I = 0; I < Bodies.Num(); ++I)
        {
            ARuneHybridConvexActor* Body = Bodies[I];
            const int32 Cells = I == 0 ? 8 : 26;
            const FVector Origin = Body->GetActorLocation();
            double Start = FPlatformTime::Seconds();
            const bool Reset = Body->ResetBody();
            const double ResetMs = (FPlatformTime::Seconds() - Start) * 1000;
            if (!TestTrue(TEXT("load reset admitted"), Reset)) { return false; }
            UDynamicMeshComponent* Parent = Body->Fragments[0];
            const uint64 Id = Body->GetSourceRegionId(0);
            const double Volume = Body->GetCompositionVolumeCm3(0);
            Parent->SetEnableGravity(false);
            Parent->SetPhysicsLinearVelocity(FVector(10, 0, 0));
            Start = FPlatformTime::Seconds();
            const bool Refused = !Body->CutFragment(0, Origin + FVector(1000, 0, 0), FVector::ForwardVector);
            const double RefuseMs = (FPlatformTime::Seconds() - Start) * 1000;
            TestTrue(TEXT("load outside cut refused"), Refused);
            TestEqual(TEXT("load refusal preserves component"), Body->Fragments[0].Get(), Parent);
            TestEqual(TEXT("load refusal preserves source identity"), Body->GetSourceRegionId(0), Id);
            TestTrue(TEXT("load refusal preserves velocity"), Parent->GetPhysicsLinearVelocity().Equals(FVector(10, 0, 0), .001));
            double FirstMs = 0, SecondMs = 0;
            if (I == 0)
            {
                if (!TestTrue(TEXT("ring first cut accepted"), Body->CutFragment(0, Origin, FVector::ForwardVector))) { return false; }
                if (!TestTrue(TEXT("ring repeated cut accepted"), Body->CutFragment(0, Origin, FVector::RightVector))) { return false; }
            }
            else
            {
                for (FVector Normal : {FVector::ForwardVector, FVector::RightVector})
                {
                    const bool Cut = Body->CutFragment(0, Origin, Normal);
                    if (!TestFalse(TEXT("unverified multilayer compound cut refuses before replacement"), Cut)) { return false; }
                    TestEqual(TEXT("multilayer cut typed refusal"), Body->LastResult,
                        FString(TEXT("CompositionCutRefused:UnsupportedMultilayerContacts")));
                    TestEqual(TEXT("multilayer refusal retains one body"), Body->Fragments.Num(), 1);
                    TestEqual(TEXT("multilayer refusal retains parent"), Body->Fragments[0].Get(), Parent);
                    TestEqual(TEXT("multilayer refusal retains lineage"), Body->GetSourceRegionId(0), Id);
                    TestTrue(TEXT("multilayer refusal retains source volume"), FMath::Abs(Body->GetCompositionVolumeCm3(0) - Volume) < .01);
                    TestTrue(TEXT("multilayer refusal retains native velocity"), Parent->GetPhysicsLinearVelocity().Equals(FVector(10,0,0), .001));
                    TestTrue(TEXT("multilayer refusal retains native pose"), Parent->GetComponentLocation().Equals(Origin, .001));
                }
            }
            double Mass = 0, AfterVolume = 0;
            int32 Hulls = 0, RetainedCells = 0;
            for (int32 Part = 0; Part < Body->Fragments.Num(); ++Part)
            {
                UDynamicMeshComponent* Fragment = Body->Fragments[Part];
                TestTrue(TEXT("load all children collision ready"), Fragment->IsSimulatingPhysics() && Fragment->IsPhysicsStateCreated());
                Fragment->SetEnableGravity(false);
                Mass += Fragment->GetMass();
                AfterVolume += Body->GetCompositionVolumeCm3(Part);
                Hulls += Fragment->GetBodySetup()->AggGeom.ConvexElems.Num();
                for (int32 H = 0; H < Fragment->GetBodySetup()->AggGeom.ConvexElems.Num(); ++H)
                {
                    const FKConvexElem& Hull = Fragment->GetBodySetup()->AggGeom.ConvexElems[H];
                    const auto Cooked = Hull.GetChaosConvexMesh();
                    FBox Bounds(ForceInit);
                    for (const auto& Vertex : Cooked->GetVertices()) { Bounds += FVector(Vertex); }
                    AddInfo(FString::Printf(TEXT("HYBRID_SHELL_HULL actor=%d part=%d hull=%d input=%s cooked=%s margin=%.6f"),
                        I, Part, H, *Hull.ElemBox.ToString(), *Bounds.ToString(), double(Cooked->GetMargin())));
                }

                RetainedCells += Body->GetCompositionCellCount(Part);
            }
            TestTrue(TEXT("load source volume retained"), FMath::Abs(AfterVolume - Volume) < .01);
            TestTrue(TEXT("load native mass retained"), FMath::Abs(Mass - 10) < .001);
            AddInfo(FString::Printf(TEXT("HYBRID_SHELL cycle=%d actor=%d source_cells=%d fragments=%d hulls=%d retained_cells=%d reset_ms=%.6f refusal_ms=%.6f cut1_ms=%.6f cut2_ms=%.6f"),
                Cycle, I, Cells, Body->Fragments.Num(), Hulls, RetainedCells, ResetMs, RefuseMs, FirstMs, SecondMs));
        }
    }
    for (int32 I = 0; I < Bodies.Num(); ++I)
    {
        ARuneHybridConvexActor* Body = Bodies[I];
        for (int32 A = 0; A < Body->Fragments.Num(); ++A)
        {
            UDynamicMeshComponent* Part = Body->Fragments[A];
            for (int32 B = 0; B < Body->Fragments.Num(); ++B)
            {
                if (A == B) { continue; }
                double MaxDepth = 0;
                for (const FKConvexElem& Hull : Part->GetBodySetup()->AggGeom.ConvexElems)
                {
                    FMTDResult MTD;
                    if (Body->Fragments[B]->BodyInstance.OverlapTest(
                        Part->GetComponentTransform().TransformPosition(Hull.ElemBox.GetCenter()),
                        Part->GetComponentQuat(), FCollisionShape::MakeBox(Hull.ElemBox.GetExtent()), &MTD))
                    {
                        MaxDepth = FMath::Max(MaxDepth, double(MTD.Distance));
                    }
                }
                AddInfo(FString::Printf(TEXT("HYBRID_SHELL_CONTACT actor=%d part=%d other=%d native_box_mtd_max=%.6f"), I, A, B, MaxDepth));
            }
        }
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    TArray<FVector> InitialPositions;
    InitialPositions.Reserve(12);
    for (ARuneHybridConvexActor* Body : Bodies)
    {
        for (UDynamicMeshComponent* Fragment : Body->Fragments)
        {
            InitialPositions.Add(Fragment->GetComponentLocation());
        }
    }
    Retained = true;
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Bodies, InitialPositions, Frame = 0, LastFrame = GFrameCounter]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            const double Start = FPlatformTime::Seconds();
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f / 60.f);
            const double TickMs = (FPlatformTime::Seconds() - Start) * 1000;
            AddInfo(FString::Printf(TEXT("HYBRID_SHELL_TICK frame=%d bodies=12 world_tick_ms=%.6f"), Frame, TickMs));
            if (++Frame < 180) { return false; }
            int32 Moving = 0;
            int32 PartIndex = 0;
            for (ARuneHybridConvexActor* Body : Bodies)
            {
                for (UDynamicMeshComponent* Fragment : Body->Fragments)
                {
                    TestTrue(TEXT("load children remain simulated"), Fragment->IsSimulatingPhysics());
                    TestFalse(TEXT("load finite native trajectory"), Fragment->GetComponentLocation().ContainsNaN());
                    const double DeltaX = Fragment->GetComponentLocation().X - InitialPositions[PartIndex++].X;
                    AddInfo(FString::Printf(TEXT("HYBRID_SHELL_MOTION part=%d dx=%.6f velocity=%s"), PartIndex, DeltaX, *Fragment->GetPhysicsLinearVelocity().ToString()));
                    if (DeltaX > 5) { ++Moving; }
                    TestTrue(TEXT("refused shells and admitted rings retain forward speed"),
                        FMath::Abs(Fragment->GetPhysicsLinearVelocity().X - 9.704) < .1);
                    TestTrue(TEXT("no spontaneous transverse acceleration"),
                        FMath::Abs(Fragment->GetPhysicsLinearVelocity().Y) < .01
                        && FMath::Abs(Fragment->GetPhysicsLinearVelocity().Z) < .01);
                }
            }
            TestEqual(TEXT("all six admitted/refused children actually move"), Moving, 6);
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridContactProfiles, "Game.Runes.Physics.Hybrid.ContactProfiles",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridContactProfiles::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridContactProfiles"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    bool Retained = false;
    ON_SCOPE_EXIT
    {
        if (!Retained)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    AActor* Stage = World->SpawnActor<AActor>();
    UBoxComponent* Floor = NewObject<UBoxComponent>(Stage);
    Stage->SetRootComponent(Floor);
    Stage->AddInstanceComponent(Floor);
    Floor->SetBoxExtent(FVector(1500, 500, 20));
    Floor->SetWorldLocation(FVector(0, 0, -20));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetCollisionResponseToAllChannels(ECR_Block);
    Floor->RegisterComponent();
    TArray<ARuneHybridConvexActor*> Bodies;
    Bodies.Reserve(2);
    for (int32 I = 0; I < 2; ++I)
    {
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                if (X || Y) { Cells.Add(FIntVector(X,Y,0)); Materials.Add(TEXT("Stone")); }
            }
        }
        RuneHybridVoxelSource::FRegion Source;
        RuneHybridVoxelSource::EFailure Failure;
        if (!RuneHybridVoxelSource::Create(Cells,Materials,20,FVector3d::ZeroVector,Source,Failure)) { return false; }
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(
            FVector(0,I == 0 ? -150 : 150,50),FRotator::ZeroRotator);
        if (!TestTrue(TEXT("contact ring initialized"),Body->InitializeComposition(Source))) { return false; }
        if (!TestTrue(TEXT("configure live contact profile"), Body->ConfigureContactProfile(I == 0 ? 0 : 1, 0))) { return false; }
        UPhysicalMaterial* Contact = Body->ContactMaterial;
        TestEqual(TEXT("initial native contact profile"),Body->Fragments[0]->GetBodyInstance()->GetSimplePhysicalMaterial(),Contact);
        TestFalse(TEXT("invalid friction refuses"), Body->ConfigureContactProfile(-1, 0));
        TestFalse(TEXT("invalid restitution refuses"), Body->ConfigureContactProfile(0, 2));
        TestFalse(TEXT("nonfinite friction refuses"), Body->ConfigureContactProfile(std::numeric_limits<double>::infinity(), 0));
        TestEqual(TEXT("refusal retains material identity"), Body->ContactMaterial.Get(), Contact);
        Bodies.Add(Body);
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    Retained = true;
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Bodies, Frame = 0, LastFrame = GFrameCounter,
            StartX = TArray<double>{}, SlideX = TArray<double>{}]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            ++Frame;
            if (Frame == 120)
            {
                for (ARuneHybridConvexActor* Body : Bodies)
                {
                    UDynamicMeshComponent* Part = Body->Fragments[0];
                    TestTrue(TEXT("ring landed on support"),Part->GetCenterOfMass().Z > 5 && Part->GetCenterOfMass().Z < 20);
                    TestTrue(TEXT("ring settled before slide"),Part->GetPhysicsLinearVelocity().Size() < 5);
                    StartX.Add(Part->GetComponentLocation().X);
                    Part->SetPhysicsLinearVelocity(FVector(100,0,0));
                }
            }
            if (Frame == 180)
            {
                for (int32 I = 0; I < Bodies.Num(); ++I)
                {
                    ARuneHybridConvexActor* Body = Bodies[I];
                    UDynamicMeshComponent* Parent = Body->Fragments[0];
                    SlideX.Add(Parent->GetComponentLocation().X-StartX[I]);
                    const FVector Origin = Parent->GetComponentLocation();
                    const FVector BeforeCutVelocity = Parent->GetPhysicsLinearVelocity();
                    TestTrue(TEXT("contact first cut"),Body->CutFragment(0,Origin,FVector::ForwardVector));
                    TestTrue(TEXT("contact repeated cut"),Body->CutFragment(0,Origin,FVector::RightVector));
                    TestEqual(TEXT("three contact children"),Body->Fragments.Num(),3);
                    for (UDynamicMeshComponent* Part : Body->Fragments)
                    {
                        TestEqual(TEXT("contact profile survives replacement"),Part->GetBodyInstance()->GetSimplePhysicalMaterial(),Body->ContactMaterial.Get());
                    }
                    AddInfo(FString::Printf(TEXT("HYBRID_CONTACT profile=%d slide_cm=%.6f pre_cut_v=%s"),I,SlideX[I],*BeforeCutVelocity.ToString()));
                }
                TestTrue(TEXT("low friction travels at least 40cm"),SlideX[0]>40);
                TestTrue(TEXT("high friction travels at least 20cm less"),SlideX[0]-SlideX[1]>20);
            }
            if (Frame < 360) { return false; }
            for (int32 I = 0; I < Bodies.Num(); ++I)
            {
                ARuneHybridConvexActor* Body = Bodies[I];
                double Mass = 0, Volume = 0;
                for (int32 J = 0; J < Body->Fragments.Num(); ++J)
                {
                    UDynamicMeshComponent* Part = Body->Fragments[J];
                    const FVector Center = Part->GetCenterOfMass();
                    const FVector V = Part->GetPhysicsLinearVelocity();
                    AddInfo(FString::Printf(TEXT("HYBRID_CONTACT_CHILD profile=%d part=%d center=%s velocity=%s"),I,J,*Center.ToString(),*V.ToString()));
                    TestTrue(TEXT("contact children remain above support"),Center.Z>2 && Center.Z<45);
                    TestTrue(TEXT("no contact launch"),!V.ContainsNaN() && V.Size()<120);
                    TestTrue(TEXT("contact child native ready"),Part->BodyInstance.IsValidBodyInstance());
                    Mass += Part->GetMass();
                    Volume += Body->GetCompositionVolumeCm3(J);
                }
                TestTrue(TEXT("contact mass partition"),FMath::Abs(Mass-10)<.001);
                TestTrue(TEXT("contact volume partition"),FMath::Abs(Volume-64000)<.01);
                TestTrue(TEXT("contact original reset"),Body->ResetBody());
                if (!Body->Fragments.IsEmpty())
                {
                    TestEqual(TEXT("reset native profile"),Body->Fragments[0]->GetBodyInstance()->GetSimplePhysicalMaterial(),Body->ContactMaterial.Get());
                }
            }
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridStackContacts, "Game.Runes.Physics.Hybrid.StackContacts",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridStackContacts::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridStackContacts"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    bool Retained = false;
    ON_SCOPE_EXIT
    {
        if (!Retained)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    AActor* Stage = World->SpawnActor<AActor>();
    UBoxComponent* Floor = NewObject<UBoxComponent>(Stage);
    Stage->SetRootComponent(Floor);
    Stage->AddInstanceComponent(Floor);
    Floor->SetBoxExtent(FVector(1500, 500, 20));
    Floor->SetWorldLocation(FVector(0, 0, -20));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetCollisionResponseToAllChannels(ECR_Block);
    Floor->RegisterComponent();
    UBoxComponent* Wall = NewObject<UBoxComponent>(Stage);
    Stage->AddInstanceComponent(Wall);
    Wall->SetupAttachment(Floor);
    Wall->SetBoxExtent(FVector(20, 500, 150));
    Wall->SetWorldLocation(FVector(200, 0, 150));
    Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Wall->SetCollisionResponseToAllChannels(ECR_Block);
    Wall->RegisterComponent();
    TArray<ARuneHybridConvexActor*> Bodies;
    Bodies.Reserve(4);
    for (int32 I = 0; I < 4; ++I)
    {
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                if (X || Y) { Cells.Add(FIntVector(X,Y,0)); Materials.Add(TEXT("Stone")); }
            }
        }
        RuneHybridVoxelSource::FRegion Source;
        RuneHybridVoxelSource::EFailure Failure;
        if (!RuneHybridVoxelSource::Create(Cells,Materials,20,FVector3d::ZeroVector,Source,Failure)) { return false; }
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(
            FVector(I < 2 ? -100 : 100, I < 2 ? -150 : (I == 2 ? 100 : 200), I == 1 ? 75 : 50),FRotator::ZeroRotator);
        if (!TestTrue(TEXT("contact ring initialized"),Body->InitializeComposition(Source))) { return false; }
        if (!TestTrue(TEXT("configure live contact profile"), Body->ConfigureContactProfile(1, 0))) { return false; }
        UPhysicalMaterial* Contact = Body->ContactMaterial;
        TestEqual(TEXT("initial native contact profile"),Body->Fragments[0]->GetBodyInstance()->GetSimplePhysicalMaterial(),Contact);
        TestFalse(TEXT("invalid friction refuses"), Body->ConfigureContactProfile(-1, 0));
        TestFalse(TEXT("invalid restitution refuses"), Body->ConfigureContactProfile(0, 2));
        TestFalse(TEXT("nonfinite friction refuses"), Body->ConfigureContactProfile(std::numeric_limits<double>::infinity(), 0));
        TestEqual(TEXT("refusal retains material identity"), Body->ContactMaterial.Get(), Contact);
        Bodies.Add(Body);
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    Retained = true;
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Bodies, Frame = 0, LastFrame = GFrameCounter]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All,1.f/60.f);
            ++Frame;
            if (Frame == 120)
            {
                for (int32 I = 0; I < Bodies.Num(); ++I)
                {
                    UDynamicMeshComponent* Part = Bodies[I]->Fragments[0];
                    const double ExpectedZ = I == 1 ? 30 : 10;
                    TestTrue(TEXT("stack/floor support height"), FMath::Abs(Part->GetCenterOfMass().Z - ExpectedZ) < 3);
                    TestTrue(TEXT("stack settles before interaction"), Part->GetPhysicsLinearVelocity().Size() < 5);
                    AddInfo(FString::Printf(TEXT("HYBRID_STACK_SETTLED body=%d center=%s velocity=%s"),
                        I, *Part->GetCenterOfMass().ToString(), *Part->GetPhysicsLinearVelocity().ToString()));
                    if (I >= 2) { Part->SetPhysicsLinearVelocity(FVector(300, 0, 0)); }
                }
            }
            if (Frame == 180)
            {
                for (int32 I = 0; I < Bodies.Num(); ++I)
                {
                    ARuneHybridConvexActor* Body = Bodies[I];
                    const FVector Origin = Body->Fragments[0]->GetComponentLocation();
                    if (I >= 2)
                    {
                        TestTrue(TEXT("wall reached by native motion"), Origin.X > 130 && Origin.X < 153);
                        TestTrue(TEXT("wall stops incoming X motion"), FMath::Abs(Body->Fragments[0]->GetPhysicsLinearVelocity().X) < 10);
                    }
                    TestTrue(TEXT("loaded stack/wall first cut"), Body->CutFragment(0, Origin, FVector::ForwardVector));
                    TestTrue(TEXT("loaded stack/wall repeat cut"), Body->CutFragment(0, Origin, FVector::RightVector));
                    TestEqual(TEXT("three loaded contact children"), Body->Fragments.Num(), 3);
                }
            }
            if (Frame == 480)
            {
                for (int32 I = 0; I < Bodies.Num(); ++I)
                {
                    UDynamicMeshComponent* Part = Bodies[I]->Fragments[0];
                    const double ExpectedZ = I == 1 ? 30 : 10;
                    TestTrue(TEXT("reset bodies settle on native support again"), FMath::Abs(Part->GetCenterOfMass().Z - ExpectedZ) < 3);
                    TestTrue(TEXT("reset settles without launch"), Part->GetPhysicsLinearVelocity().Size() < 5);
                    TestTrue(TEXT("reset native ready"), Part->BodyInstance.IsValidBodyInstance());
                    AddInfo(FString::Printf(TEXT("HYBRID_STACK_RESET body=%d center=%s velocity=%s"),
                        I, *Part->GetCenterOfMass().ToString(), *Part->GetPhysicsLinearVelocity().ToString()));
                }
                (*RetainedWorld)->DestroyWorld(false);
                GEngine->DestroyWorldContext(RetainedWorld->Get());
                RetainedWorld->Reset();
                return true;
            }
            if (Frame != 360) { return false; }
            for (int32 I = 0; I < Bodies.Num(); ++I)
            {
                ARuneHybridConvexActor* Body = Bodies[I];
                double Mass = 0, Volume = 0;
                for (int32 J = 0; J < Body->Fragments.Num(); ++J)
                {
                    UDynamicMeshComponent* Part = Body->Fragments[J];
                    const FVector Center = Part->GetCenterOfMass();
                    const FVector V = Part->GetPhysicsLinearVelocity();
                    AddInfo(FString::Printf(TEXT("HYBRID_STACK_CHILD profile=%d part=%d center=%s velocity=%s"),I,J,*Center.ToString(),*V.ToString()));
                    TestTrue(TEXT("contact children remain above support"),Center.Z>2 && Center.Z<55 && Center.X<180);
                    TestTrue(TEXT("no contact launch"),!V.ContainsNaN() && V.Size()<20);
                    TestTrue(TEXT("contact child native ready"),Part->BodyInstance.IsValidBodyInstance());
                    Mass += Part->GetMass();
                    Volume += Body->GetCompositionVolumeCm3(J);
                }
                TestTrue(TEXT("contact mass partition"),FMath::Abs(Mass-10)<.001);
                TestTrue(TEXT("contact volume partition"),FMath::Abs(Volume-64000)<.01);
            }
            const TArray<TObjectPtr<UDynamicMeshComponent>> Before = Bodies[0]->Fragments;
            TestFalse(TEXT("bottom reset refuses occupied original spawn"), Bodies[0]->ResetBody());
            TestEqual(TEXT("blocked reset reason"), Bodies[0]->LastResult, FString(TEXT("ResetRefused:SpawnBlocked")));
            TestTrue(TEXT("blocked reset retains native fragments"), Before == Bodies[0]->Fragments);
            for (int32 I = Bodies.Num()-1; I >= 0; --I)
            {
                TestTrue(TEXT("top-first ordered safe reset"), Bodies[I]->ResetBody());
                TestEqual(TEXT("ordered reset intact body"), Bodies[I]->Fragments.Num(), 1);
            }
            return false;
        }));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridRestitution, "Game.Runes.Physics.Hybrid.Restitution",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridRestitution::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridRestitution"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    bool Retained = false;
    ON_SCOPE_EXIT
    {
        if (!Retained)
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World.Get());
        }
    };
    AActor* Stage = World->SpawnActor<AActor>();
    UBoxComponent* Floor = NewObject<UBoxComponent>(Stage);
    Stage->SetRootComponent(Floor);
    Stage->AddInstanceComponent(Floor);
    Floor->SetBoxExtent(FVector(1000, 1000, 20));
    Floor->SetWorldLocation(FVector(0, 0, -20));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetCollisionResponseToAllChannels(ECR_Block);
    Floor->RegisterComponent();
    UPhysicalMaterial* InelasticFloor = NewObject<UPhysicalMaterial>(Stage);
    InelasticFloor->Restitution = 0;
    Floor->SetPhysMaterialOverride(InelasticFloor);
    TArray<ARuneHybridConvexActor*> Bodies;
    for (int32 I = 0; I < 2; ++I)
    {
        ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(
            FVector(0, I * 250, 250), FRotator::ZeroRotator);
        if (!Body || !Body->InitializeBody() || !Body->ConfigureContactProfile(0, I == 0 ? 0 : 0.8)) { return false; }
        Bodies.Add(Body);
    }
    TSharedRef<TStrongObjectPtr<UWorld>> RetainedWorld = MakeShared<TStrongObjectPtr<UWorld>>(World.Get());
    Retained = true;
    World.Reset();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this, RetainedWorld, Bodies, Frame = 0, LastFrame = GFrameCounter,
            Upward = TArray<double>{0, 0}, ReboundHeight = TArray<double>{0, 0}]() mutable
        {
            if (LastFrame == GFrameCounter) { return false; }
            LastFrame = GFrameCounter;
            (*RetainedWorld)->Tick(LEVELTICK_All, 1.f/60.f);
            ++Frame;
            for (int32 I = 0; I < Bodies.Num(); ++I)
            {
                UDynamicMeshComponent* Part = Bodies[I]->Fragments[0];
                const double Vz = Part->GetPhysicsLinearVelocity().Z;
                Upward[I] = FMath::Max(Upward[I], Vz);
                if (Vz > 1) { ReboundHeight[I] = FMath::Max(ReboundHeight[I], Part->GetCenterOfMass().Z - 50); }
            }
            if (Frame < 120) { return false; }
            for (int32 I = 0; I < Bodies.Num(); ++I)
            {
                AddInfo(FString::Printf(TEXT("HYBRID_RESTITUTION profile=%d upward_cm_s=%.6f rebound_cm=%.6f"),
                    I, Upward[I], ReboundHeight[I]));
            }
            TestTrue(TEXT("inelastic cube does not rebound above 10cm"), ReboundHeight[0] < 10);
            TestTrue(TEXT("elastic cube rebounds above 50cm"), ReboundHeight[1] > 50);
            TestTrue(TEXT("elastic impulse produces upward speed above 200cm/s"), Upward[1] > 200);
            TestTrue(TEXT("coefficient 0.8 does not add mechanical height"), ReboundHeight[1] < 210);
            (*RetainedWorld)->DestroyWorld(false);
            GEngine->DestroyWorldContext(RetainedWorld->Get());
            RetainedWorld->Reset();
            return true;
        }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridHeatChip, "Game.Runes.Physics.Hybrid.HeatChip",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridHeatChip::RunTest(const FString&)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false, TEXT("HybridHeatChip"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    if (!World.IsValid() || !GEngine) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World.Get());
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World.Get()); };
    ARuneHybridConvexActor* Cold = World->SpawnActor<ARuneHybridConvexActor>();
    ARuneHybridConvexActor* Hot = World->SpawnActor<ARuneHybridConvexActor>(FVector(500,0,0), FRotator::ZeroRotator);
    if (!Cold || !Hot || !Cold->InitializeBody() || !Hot->InitializeBody()) { return false; }
    Hot->ThermalSofteningPerK=0;
    Hot->MinimumThermalResistance=1;
    if (!TestTrue(TEXT("external 800kJ retained"), Hot->HeatFragment(0,800000,FGuid::NewGuid()))) { return false; }
    TestTrue(TEXT("800kJ gives 393.15K"), FMath::Abs(Hot->GetTemperatureK(0)-393.15)<1.e-6);
    TestTrue(TEXT("cold same geometry/work accepts momentum only"), Cold->ExposeFragment(0,FVector(50,0,0),
        FVector::ForwardVector,FVector::ZeroVector,7500,FGuid::NewGuid()));
    TestEqual(TEXT("cold 10kJ cap remains intact"), Cold->Fragments.Num(),1);
    TestTrue(TEXT("heated same 7500J exposure accepted"), Hot->ExposeFragment(0,FVector(550,0,0),
        FVector::ForwardVector,FVector::ZeroVector,7500,FGuid::NewGuid()));
    if (!TestEqual(TEXT("authored hot 5kJ cap detaches"), Hot->Fragments.Num(),2)) { return false; }
    TestTrue(TEXT("captured hot resistance survives property edits"), FMath::Abs(Hot->GetResistanceFraction(0)-.5)<1.e-9);
    double Energy=0, Mass=0, Volume=0;
    for (int32 I=0; I<Hot->Fragments.Num(); ++I)
    {
        TestTrue(TEXT("children collision ready"), Hot->Fragments[I]->BodyInstance.IsValidBodyInstance());
        TestTrue(TEXT("children inherit resistance profile"), FMath::Abs(Hot->GetResistanceFraction(I)-.5)<1.e-9);
        TestTrue(TEXT("children temperature retained"), FMath::Abs(Hot->GetTemperatureK(I)-393.15)<1.e-6);
        const double ChildMass=Hot->Fragments[I]->GetMass();
        Mass+=ChildMass; Volume+=Hot->GetCompositionVolumeCm3(I);
        Energy+=ChildMass*Hot->GetSpecificHeatJPerKgK(I)*(Hot->GetTemperatureK(I)-293.15);
    }
    TestTrue(TEXT("10kg partition"), FMath::Abs(Mass-10)<.001);
    TestTrue(TEXT("source volume partition"), FMath::Abs(Volume-1.e6)<.1);
    TestTrue(TEXT("800kJ partition not copied"), FMath::Abs(Energy-800000)<.1);
    const double ChildCapacity=Hot->Fragments[0]->GetMass()*Hot->GetSpecificHeatJPerKgK(0);
    TestTrue(TEXT("subsequent child cooling"), Hot->HeatFragment(0,-ChildCapacity*100,FGuid::NewGuid()));
    TestTrue(TEXT("cooled child returns to293.15K"), FMath::Abs(Hot->GetTemperatureK(0)-293.15)<1.e-6);
    TestTrue(TEXT("cooled child resistance restored"), FMath::Abs(Hot->GetResistanceFraction(0)-1)<1.e-9);
    TestTrue(TEXT("sibling not cooled"), FMath::Abs(Hot->GetTemperatureK(1)-393.15)<1.e-6);
    AddInfo(FString::Printf(TEXT("HYBRID_HEAT_CHIP cold_parts=%d hot_parts=%d partition_energy_J=%.6f mass_kg=%.6f"),
        Cold->Fragments.Num(),Hot->Fragments.Num(),Energy,Mass));
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridFiniteGravity, "Game.Runes.Physics.Hybrid.FiniteGravity",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridFiniteGravity::RunTest(const FString&)
{
    if (!GEngine) { return false; }
    FRune Gebo;
    Gebo.Id=ERuneId::Gebo;
    const FRuneEffectPackage Package=URuneEffectSolver::BuildEffectPackage({Gebo},FEnvironmentState(),FVector::ForwardVector,0);
    TestTrue(TEXT("actual isolated Gebo package admitted"),Package.bValid && Package.bHasGravity);
    TestTrue(TEXT("actual admitted delta not camera rotated"),Package.GravityDelta.Equals(FVector(0,0,-5),1.e-6));
    for (int32 Rate : {30,60,120})
    {
        const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false)
            .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        TSharedRef<TStrongObjectPtr<UWorld>> World=MakeShared<TStrongObjectPtr<UWorld>>(
            UWorld::CreateWorld(EWorldType::Game,false,FName(*FString::Printf(TEXT("FiniteGravity%d"),Rate)),
                GetTransientPackage(),false,GMaxRHIFeatureLevel,&Settings));
        if (!World->IsValid()) { return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World->Get());
        (*World)->SetShouldTick(false);
        (*World)->GetWorldSettings()->bGlobalGravitySet=true;
        (*World)->GetWorldSettings()->GlobalGravityZ=-981;
        (*World)->InitializeActorsForPlay(FURL());
        (*World)->BeginPlay();
        TArray<ARuneHybridConvexActor*> Bodies;
        Bodies.Reserve(3);
        for (int32 I=0; I<3; ++I)
        {
            ARuneHybridConvexActor* Body=(*World)->SpawnActor<ARuneHybridConvexActor>(
                FVector(0,I*500,0),FRotator::ZeroRotator);
            if (!Body) { return false; }
            if (Body->Fragments.IsEmpty()) { Body->InitializeBody(); }
            if (!Body->HasActorBegunPlay()) { Body->DispatchBeginPlay(); }
            Body->Fragments[0]->SetLinearDamping(0);
            Body->Fragments[0]->SetMassOverrideInKg(NAME_None,I==0 ? 1 : 10,true);
            Body->Fragments[0]->SetEnableGravity(true);
            if (!TestTrue(TEXT("finite gravity accepted"),Body->ApplyGravityStatus(FVector(0,0,-500),3.005)))
            {
                (*World)->DestroyWorld(false); GEngine->DestroyWorldContext(World->Get()); return false;
            }
            TestTrue(TEXT("cast has no bonus impulse"),Body->Fragments[0]->GetPhysicsLinearVelocity().IsNearlyZero());
            Bodies.Add(Body);
        }
        TestFalse(TEXT("invalid duration refuses"),Bodies[0]->ApplyGravityStatus(FVector(0,0,-100),-1));
        TestFalse(TEXT("nonfinite duration refuses"),Bodies[0]->ApplyGravityStatus(FVector::ZeroVector,
            std::numeric_limits<double>::infinity()));
        TestFalse(TEXT("overprofile delta refuses"),Bodies[0]->ApplyGravityStatus(FVector(0,0,-3001),3));
        TestEqual(TEXT("refusal preserves lifetime"),Bodies[0]->GetGravityStatusRemaining(),3.005);
        Bodies[2]->Fragments[0]->SetSimulatePhysics(false);
        TestFalse(TEXT("static body refuses without mutation"),Bodies[2]->ApplyGravityStatus(FVector(0,0,100),1));
        TestEqual(TEXT("static refusal retains delta"),Bodies[2]->GetGravityStatusDelta(),FVector(0,0,-500));
        Bodies[2]->Fragments[0]->SetSimulatePhysics(true);
        Bodies[2]->Fragments[0]->PutAllRigidBodiesToSleep();
        TestTrue(TEXT("sleeping status accepted"),Bodies[2]->ApplyGravityStatus(FVector(0,0,-500),3.005));
        TestTrue(TEXT("cast wakes sleeping native body"),Bodies[2]->Fragments[0]->IsAnyRigidBodyAwake());
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
            [this,World,Bodies,Rate,Frame=0,LastFrame=GFrameCounter]() mutable
            {
                if (LastFrame==GFrameCounter) { return false; }
                LastFrame=GFrameCounter;
                const float Step=Rate==120 ? (Frame%2==0 ? 1.f/80.f : 1.f/240.f) : 1.f/Rate;
                (*World)->Tick(LEVELTICK_All,Step);
                ++Frame;
                if (Frame==Rate)
                {
                    TestTrue(TEXT("refresh replaces not stacks"),Bodies[2]->ApplyGravityStatus(FVector(0,0,-500),.25));
                    TestTrue(TEXT("recast different delta replaces"),Bodies[2]->ApplyGravityStatus(FVector(0,0,200),.505));
                    TestTrue(TEXT("refresh lifetime exact"),FMath::Abs(Bodies[2]->GetGravityStatusRemaining()-.505)<1.e-9);
                }
                if (Frame==Rate*3/2)
                {
                    const double Remaining=Bodies[1]->GetGravityStatusRemaining();
                    const FVector Center=Bodies[1]->Fragments[0]->GetComponentLocation();
                    TestTrue(TEXT("gravity parent cuts"),Bodies[1]->CutFragment(0,Center+FVector(0,10,0),FVector::RightVector));
                    TestEqual(TEXT("children keep original expiry"),Bodies[1]->GetGravityStatusRemaining(),Remaining);
                }
                if (Frame<Rate*4) { return false; }
                for (int32 I=0; I<Bodies.Num(); ++I)
                {
                    const double ExpectedV=-981*4+(I==2 ? -500+200*.505 : -500*3.005);
                    const double ExpectedZ=.5*-981*16+(I==2 ? -500*(4-.5)+200*.505*(3-.505/2) : -500*3.005*(4-3.005/2));
                    for (UDynamicMeshComponent* Part : Bodies[I]->Fragments)
                    {
                        const double V=Part->GetPhysicsLinearVelocity().Z;
                        const double Z=Part->GetComponentLocation().Z;
                        AddInfo(FString::Printf(TEXT("HYBRID_FINITE_GRAVITY rate=%d body=%d mass=%.6f z=%.6f oracle_z=%.6f vz=%.6f oracle_vz=%.6f"),
                            Rate,I,Part->GetMass(),Z,ExpectedZ,V,ExpectedV));
                        TestTrue(TEXT("expiry impulse matches independent ballistic oracle"),FMath::Abs(V-ExpectedV)<2);
                        TestTrue(TEXT("position within one semiimplicit integration step"),FMath::Abs(Z-ExpectedZ)<FMath::Abs(ExpectedV)*(Rate==120 ? 1.0/80 : 1.0/Rate)+3);
                    }
                    TestEqual(TEXT("status expired"),Bodies[I]->GetGravityStatusRemaining(),0.0);
                    TestFalse(TEXT("expiry disables unneeded tick"),Bodies[I]->IsActorTickEnabled());
                }
                TestTrue(TEXT("recast after expiry"),Bodies[0]->ApplyGravityStatus(FVector(0,0,-500),3));
                TestTrue(TEXT("explicit cancellation"),Bodies[0]->ApplyGravityStatus(FVector::ZeroVector,0));
                TestFalse(TEXT("cancel disables tick"),Bodies[0]->IsActorTickEnabled());
                (*World)->DestroyWorld(false);
                GEngine->DestroyWorldContext(World->Get());
                World->Reset();
                return true;
            }));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridThermalReservoir, "Game.Runes.Physics.Hybrid.ThermalReservoir",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridThermalReservoir::RunTest(const FString&)
{
    if (!GEngine) { return false; }
    for (int32 Rate : {30,60})
    {
        const auto Settings=UWorld::InitializationValues().AllowAudioPlayback(false)
            .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
        TSharedRef<TStrongObjectPtr<UWorld>> World=MakeShared<TStrongObjectPtr<UWorld>>(
            UWorld::CreateWorld(EWorldType::Game,false,FName(*FString::Printf(TEXT("Reservoir%d"),Rate)),
                GetTransientPackage(),false,GMaxRHIFeatureLevel,&Settings));
        if (!World->IsValid()) { return false; }
        GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World->Get());
        (*World)->SetShouldTick(false);
        (*World)->InitializeActorsForPlay(FURL());
        (*World)->BeginPlay();
        ARuneHybridConvexActor* Body=(*World)->SpawnActor<ARuneHybridConvexActor>();
        if (!Body) { return false; }
        if (Body->Fragments.IsEmpty()) { Body->InitializeBody(); }
        if (!Body->HasActorBegunPlay()) { Body->DispatchBeginPlay(); }
        Body->Fragments[0]->SetEnableGravity(false);
        const FGuid Operation=FGuid::NewGuid();
        if (!TestTrue(TEXT("finite reservoir accepted"),Body->StartThermalReservoir(10,800,493.15,8000,2.005,Operation)))
        {
            (*World)->DestroyWorld(false); GEngine->DestroyWorldContext(World->Get()); return false;
        }
        TestEqual(TEXT("no cast time heat"),Body->GetTemperatureK(0),293.15);
        TestFalse(TEXT("active replacement cannot mint reservoir energy"),Body->StartThermalReservoir(10,800,1000,8000,1,FGuid::NewGuid()));
        TestEqual(TEXT("active refusal retains reservoir"),Body->GetReservoirTemperatureK(),493.15);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
            [this,World,Body,Operation,Rate,Frame=0,LastFrame=GFrameCounter,Phase=0,Initial=TArray<double>(),Capacities=TArray<double>()]() mutable
            {
                if (LastFrame==GFrameCounter) { return false; }
                LastFrame=GFrameCounter;
                (*World)->Tick(LEVELTICK_All,1.f/Rate);
                ++Frame;
                if (Phase==1)
                {
                    if (Frame<Rate*2) { return false; }
                    double Total=0,Weighted=0;
                    for (int32 I=0; I<Initial.Num(); ++I) { Total+=Capacities[I]; Weighted+=Capacities[I]*Initial[I]; }
                    const double Mean=Weighted/Total;
                    const double Equilibrium=(Weighted+800*293.15)/(Total+800);
                    const double ExpectedMean=Equilibrium+(Mean-Equilibrium)*FMath::Exp(-800*(1/Total+1.0/800));
                    const double ExpectedReservoir=Equilibrium+(293.15-Equilibrium)*FMath::Exp(-800*(1/Total+1.0/800));
                    double Residual=800*(Body->GetReservoirTemperatureK()-293.15);
                    for (int32 I=0; I<Initial.Num(); ++I)
                    {
                        const double ExpectedChild=ExpectedMean+(Initial[I]-Mean)*FMath::Exp(-800/Total);
                        TestTrue(TEXT("nonuniform child analytic cooling"),FMath::Abs(Body->GetTemperatureK(I)-ExpectedChild)<.001);
                        Residual+=Capacities[I]*(Body->GetTemperatureK(I)-Initial[I]);
                    }
                    TestTrue(TEXT("cold finite reservoir oracle"),FMath::Abs(Body->GetReservoirTemperatureK()-ExpectedReservoir)<.001);
                    TestTrue(TEXT("second exchange energy balance"),FMath::Abs(Residual)<.1);
                    TestEqual(TEXT("second duration expired"),Body->GetThermalExchangeRemaining(),0.0);
                    AddInfo(FString::Printf(TEXT("HYBRID_RESERVOIR_COOLING rate=%d reservoir_K=%.9f oracle_K=%.9f residual_J=%.9f"),
                        Rate,Body->GetReservoirTemperatureK(),ExpectedReservoir,Residual));
                    (*World)->DestroyWorld(false); GEngine->DestroyWorldContext(World->Get()); World->Reset();
                    return true;
                }
                if (Frame==Rate)
                {
                    TestTrue(TEXT("heated parent cuts during exchange"),Body->CutFragment(0,FVector(0,10,0),FVector::RightVector));
                    TestEqual(TEXT("two thermal children"),Body->Fragments.Num(),2);
                }
                if (Frame<Rate*3) { return false; }
                const double Expected=393.15-100*FMath::Exp(-2*2.005);
                double Energy=8000*(Body->GetReservoirTemperatureK()-493.15);
                for (int32 I=0; I<Body->Fragments.Num(); ++I)
                {
                    TestTrue(TEXT("cut child oracle temperature"),FMath::Abs(Body->GetTemperatureK(I)-Expected)<.001);
                    TestTrue(TEXT("no thermal overshoot"),Body->GetTemperatureK(I)>=293.15 && Body->GetTemperatureK(I)<=493.15);
                    Energy+=Body->Fragments[I]->GetMass()*Body->GetSpecificHeatJPerKgK(I)*(Body->GetTemperatureK(I)-293.15);
                }
                TestTrue(TEXT("finite source plus children balance"),FMath::Abs(Energy)<.1);
                TestEqual(TEXT("duration expired"),Body->GetThermalExchangeRemaining(),0.0);
                TestFalse(TEXT("thermal-only tick retires"),Body->IsActorTickEnabled());
                TestFalse(TEXT("same operation cannot recreate source"),Body->StartThermalReservoir(10,800,493.15,8000,2,Operation));
                TestFalse(TEXT("negative conductance refused"),Body->StartThermalReservoir(10,800,493.15,-1,2,FGuid::NewGuid()));
                TestFalse(TEXT("invalid capacity refused"),Body->StartThermalReservoir(0,800,493.15,1,2,FGuid::NewGuid()));
                TestFalse(TEXT("nonfinite duration refused"),Body->StartThermalReservoir(10,800,493.15,1,
                    std::numeric_limits<double>::infinity(),FGuid::NewGuid()));
                AddInfo(FString::Printf(TEXT("HYBRID_RESERVOIR rate=%d expected_K=%.9f energy_residual_J=%.9f heat_to_body_J=%.6f"),
                    Rate,Expected,Energy,Body->GetReservoirHeatToBodyJ()));
                UDynamicMeshComponent* Selected=Body->Fragments[0];
                const FVector Surface=Selected->GetComponentTransform().TransformPosition(FVector(50,-20,0));
                const double ColdCapWork=Body->GetCompositionVolumeCm3(0)*.1*.1;
                TestTrue(TEXT("reservoir heat changes subsequent chip outcome"),Body->ExposeFragment(0,Surface,
                    FVector::ForwardVector,FVector::ZeroVector,ColdCapWork*.75,FGuid::NewGuid()));
                TestEqual(TEXT("heated child shallow cap detached"),Body->Fragments.Num(),3);
                TestTrue(TEXT("local child heat creates nonuniform states"),Body->HeatFragment(0,10000,FGuid::NewGuid()));
                for (int32 I=0; I<Body->Fragments.Num(); ++I)
                {
                    Initial.Add(Body->GetTemperatureK(I));
                    Capacities.Add(Body->Fragments[I]->GetMass()*Body->GetSpecificHeatJPerKgK(I));
                }
                TestTrue(TEXT("new explicit cold reservoir"),Body->StartThermalReservoir(1,800,293.15,800,1,FGuid::NewGuid()));
                Phase=1; Frame=0;
                return false;
            }));
    }
    return true;
}
#endif
