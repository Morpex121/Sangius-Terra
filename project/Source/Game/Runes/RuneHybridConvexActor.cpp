#include "RuneHybridConvexActor.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputModifiers.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsHandleComponent.h"
#include "RuneHybridBodyReplacement.h"
#include "RuneHybridPlaneCut.h"
#include "RuneHybridMaterialModel.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "World/WorldRulesData.h"

namespace
{
double Volume(const UE::Geometry::FDynamicMesh3& Mesh)
{
    double Sum = 0;
    for (int32 Triangle : Mesh.TriangleIndicesItr())
    {
        const UE::Geometry::FIndex3i Vertices = Mesh.GetTriangle(Triangle);
        Sum += FVector3d::DotProduct(Mesh.GetVertex(Vertices.A),
            FVector3d::CrossProduct(Mesh.GetVertex(Vertices.B), Mesh.GetVertex(Vertices.C))) / 6;
    }
    return FMath::Abs(Sum);
}
// B2 (SingleSource): per-object fragment budget mirrors WorldRules::FragmentCap
// (32) - the same cap FractureGC::MaxFragmentsPerObject uses; legacy 16 retired.
constexpr int32 MaxFragments = WorldRules::FragmentCap;
}

ARuneHybridConvexActor::ARuneHybridConvexActor()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("HybridRoot"));
}

void ARuneHybridConvexActor::BeginPlay()
{
    Super::BeginPlay();
    if (Fragments.IsEmpty()) { InitializeBody(); }
}

bool ARuneHybridConvexActor::InitializeBody()
{
    check(IsInGameThread());
    double InitialFraction;
    RuneHybridMaterialModel::EFailure ProfileFailure;
    const RuneHybridMaterialModel::FResistanceProfile Resistance{1,293.15,ThermalSofteningPerK,MinimumThermalResistance};
    if (!RuneHybridMaterialModel::ResistanceFraction(Resistance,293.15,InitialFraction,ProfileFailure))
    { LastResult = TEXT("ThermalResistanceProfileRefused"); return false; }
    if (!FMath::IsFinite(SpecificHeatJPerKgK) || SpecificHeatJPerKgK <= 0
        || !FMath::IsFinite(ChipWorkJPerCm3) || ChipWorkJPerCm3 <= 0)
    {
        LastResult = TEXT("ThermalProfileRefused");
        return false;
    }
    if (!Fragments.IsEmpty() || !GetActorScale3D().Equals(FVector::OneVector))
    {
        LastResult = TEXT("AlreadyInitializedOrUnsupportedScale");
        return false;
    }
    TArray<FIntVector> Cells;
    TArray<FName> Materials;
    for (int32 X=0; X<2; ++X)
    {
        for (int32 Y=0; Y<2; ++Y)
        {
            for (int32 Z=0; Z<2; ++Z)
            {
                Cells.Add(FIntVector(X,Y,Z));
                Materials.Add(TEXT("UniformPrototype"));
            }
        }
    }
    RuneHybridVoxelSource::FRegion Composition;
    RuneHybridVoxelSource::EFailure SourceFailure;
    if (!RuneHybridVoxelSource::Create(Cells, Materials, 50, FVector3d(-25), Composition, SourceFailure))
    {
        LastResult = TEXT("SourceCompositionNotReady");
        return false;
    }
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(50));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    UE::Geometry::FDynamicMesh3 Mesh(&Generator);
    FKConvexElem Hull;
    for (int32 Vertex : Mesh.VertexIndicesItr())
    {
        Hull.VertexData.Add(FVector(Mesh.GetVertex(Vertex)));
    }
    Hull.UpdateElemBox();
    FKAggregateGeom Collision;
    Collision.ConvexElems.Add(MoveTemp(Hull));
    UDynamicMeshComponent* Body = NewObject<UDynamicMeshComponent>(this);
    AddInstanceComponent(Body);
    Body->SetWorldTransform(GetActorTransform());
    Body->SetMobility(EComponentMobility::Movable);
    Body->CollisionType = CTF_UseSimpleAsComplex;
    Body->bUseAsyncCooking = false;
    Body->SetDeferredCollisionUpdatesEnabled(true, false);
    Body->SetMesh(UE::Geometry::FDynamicMesh3(Mesh));
    Body->SetSimpleCollisionShapes(Collision, false);
    Body->SetCollisionObjectType(ECC_PhysicsBody);
    Body->SetCollisionResponseToAllChannels(ECR_Block);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Body->RegisterComponent();
    Body->UpdateCollision(false);
    Body->SetPhysMaterialOverride(ContactMaterial);
    Body->SetMassOverrideInKg(NAME_None, 10);
    Body->SetSimulatePhysics(true);
    if (!Body->IsSimulatingPhysics() || !Body->BodyInstance.IsValidBodyInstance())
    {
        Body->DestroyComponent();
        LastResult = TEXT("CollisionNotReady");
        return false;
    }
    FSourceRegion Region;
    Region.Solid = MoveTemp(Mesh);
    Region.Composition = MoveTemp(Composition);
    Region.Id = NextRegionId++;
    Region.SpecificHeatJPerKgK = SpecificHeatJPerKgK;
    Region.Resistance = Resistance;
    Region.ChipWorkJPerCm3 = ChipWorkJPerCm3;
    SourceRegions.Add(MoveTemp(Region));
    Fragments.Add(Body);
    ApplyMotionFieldSettings();
    LastResult = TEXT("Initialized");
    return true;
}

bool ARuneHybridConvexActor::InitializeComposition(const RuneHybridVoxelSource::FRegion& Composition)
{
    check(IsInGameThread());
    double InitialFraction;
    RuneHybridMaterialModel::EFailure ProfileFailure;
    const RuneHybridMaterialModel::FResistanceProfile Resistance{1,293.15,ThermalSofteningPerK,MinimumThermalResistance};
    if (!RuneHybridMaterialModel::ResistanceFraction(Resistance,293.15,InitialFraction,ProfileFailure))
    { LastResult = TEXT("ThermalResistanceProfileRefused"); return false; }
    if (!FMath::IsFinite(SpecificHeatJPerKgK) || SpecificHeatJPerKgK <= 0
        || !FMath::IsFinite(ChipWorkJPerCm3) || ChipWorkJPerCm3 <= 0)
    {
        LastResult = TEXT("ThermalProfileRefused");
        return false;
    }
    if (!Fragments.IsEmpty() || !GetActorScale3D().Equals(FVector::OneVector))
    {
        LastResult = TEXT("CompositionRefused:AlreadyInitializedOrScale");
        return false;
    }
    RuneHybridVoxelSource::EFailure Failure;
    TArray<RuneHybridVoxelSource::FRegion> Connected;
    UE::Geometry::FDynamicMesh3 Surface;
    FKAggregateGeom Shapes;
    if (!RuneHybridVoxelSource::ExtractComponents(Composition,Connected,Failure) || Connected.Num()!=1
        || !RuneHybridVoxelSource::BuildCompound(Composition,Surface,Shapes,Failure))
    {
        LastResult = TEXT("CompositionRefused:InvalidOrDisconnectedGeometry");
        return false;
    }
    const FName Material = Composition.Cells[0].Material;
    for (const RuneHybridVoxelSource::FCell& Cell : Composition.Cells)
    {
        if (Cell.Material != Material)
        {
            LastResult = TEXT("CompositionRefused:HeterogeneousMechanicsUnsupported");
            return false;
        }
    }
    UDynamicMeshComponent* Body = NewObject<UDynamicMeshComponent>(this);
    AddInstanceComponent(Body);
    Body->SetWorldTransform(GetActorTransform());
    Body->SetMobility(EComponentMobility::Movable);
    Body->CollisionType = CTF_UseSimpleAsComplex;
    Body->bUseAsyncCooking = false;
    Body->SetDeferredCollisionUpdatesEnabled(true,false);
    Body->SetMesh(UE::Geometry::FDynamicMesh3(Surface));
    Body->SetSimpleCollisionShapes(Shapes,false);
    Body->RegisterComponent();
    Body->UpdateCollision(false);
    UBodySetup* Setup = Body->GetBodySetup();
    bool Ready = Setup && !Setup->bFailedToCreatePhysicsMeshes
        && Setup->AggGeom.ConvexElems.Num()==Shapes.ConvexElems.Num();
    if (Ready)
    {
        for (const FKConvexElem& Hull : Setup->AggGeom.ConvexElems) { Ready &= Hull.GetChaosConvexMesh().IsValid(); }
    }
    if (!Ready)
    {
        Body->DestroyComponent();
        LastResult = TEXT("CompositionRefused:CollisionNotReady");
        return false;
    }
    Body->SetCollisionObjectType(ECC_PhysicsBody);
    Body->SetCollisionResponseToAllChannels(ECR_Block);
    Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Body->SetPhysMaterialOverride(ContactMaterial);
    Body->SetMassOverrideInKg(NAME_None,10);
    Body->SetSimulatePhysics(true);
    if (!Body->IsSimulatingPhysics())
    {
        Body->DestroyComponent();
        LastResult = TEXT("CompositionRefused:BodyNotReady");
        return false;
    }
    FSourceRegion Region;
    Region.Solid = MoveTemp(Surface);
    Region.Composition = Composition;
    Region.Material = Material;
    Region.Id = NextRegionId++;
    Region.bCompound = true;
    Region.SpecificHeatJPerKgK = SpecificHeatJPerKgK;
    Region.Resistance = Resistance;
    Region.ChipWorkJPerCm3 = ChipWorkJPerCm3;
    if (!InitialComposition.IsSet()) { InitialComposition = Composition; }
    SourceRegions.Add(MoveTemp(Region));
    Fragments.Add(Body);
    ApplyMotionFieldSettings();
    LastResult = TEXT("CompositionInitialized:UniformCompoundProxyMass");
    return true;
}

bool ARuneHybridConvexActor::CutComposition(int32 FragmentIndex, FVector WorldOrigin, FVector WorldNormal)
{
    UDynamicMeshComponent* Parent = Fragments[FragmentIndex];
    const FTransform Transform = Parent->GetComponentTransform();
    RuneHybridVoxelSource::FPartition Split;
    RuneHybridVoxelSource::EFailure Failure;
    if (!RuneHybridVoxelSource::Partition(SourceRegions[FragmentIndex].Composition,
        FVector3d(Transform.InverseTransformPosition(WorldOrigin)),
        FVector3d(Transform.InverseTransformVectorNoScale(WorldNormal)),Split,Failure))
    {
        LastResult = TEXT("CompositionCutRefused:Partition");
        return false;
    }
    const RuneHybridVoxelSource::FRegion& ParentComposition = SourceRegions[FragmentIndex].Composition;
    FIntVector Minimum = ParentComposition.Cells[0].Index;
    FIntVector Maximum = Minimum;
    for (const RuneHybridVoxelSource::FCell& Cell : ParentComposition.Cells)
    {
        Minimum.X = FMath::Min(Minimum.X, Cell.Index.X);
        Minimum.Y = FMath::Min(Minimum.Y, Cell.Index.Y);
        Minimum.Z = FMath::Min(Minimum.Z, Cell.Index.Z);
        Maximum.X = FMath::Max(Maximum.X, Cell.Index.X);
        Maximum.Y = FMath::Max(Maximum.Y, Cell.Index.Y);
        Maximum.Z = FMath::Max(Maximum.Z, Cell.Index.Z);
    }
    if (Minimum.X != Maximum.X && Minimum.Y != Maximum.Y && Minimum.Z != Maximum.Z)
    {
        LastResult = TEXT("CompositionCutRefused:UnsupportedMultilayerContacts");
        return false;
    }
    TArray<RuneHybridVoxelSource::FRegion> Negative,Positive;
    if (!RuneHybridVoxelSource::ExtractComponents(Split.Negative,Negative,Failure)
        || !RuneHybridVoxelSource::ExtractComponents(Split.Positive,Positive,Failure))
    {
        LastResult = TEXT("CompositionCutRefused:Connectivity");
        return false;
    }
    Negative.Append(MoveTemp(Positive));
    if (Fragments.Num()-1+Negative.Num()>MaxFragments)
    {
        LastResult = TEXT("FragmentCapacity");
        return false;
    }
    TArray<RuneHybridBodyReplacement::FPart> Parts;
    TArray<FSourceRegion> Regions;
    const double VolumeBefore = RuneHybridVoxelSource::VolumeCm3(SourceRegions[FragmentIndex].Composition);
    for (RuneHybridVoxelSource::FRegion& Composition : Negative)
    {
        RuneHybridBodyReplacement::FPart Part;
        if (!RuneHybridVoxelSource::BuildCompound(Composition,Part.Surface,Part.Collision,Failure))
        {
            LastResult = TEXT("CompositionCutRefused:SurfaceOrCollision");
            return false;
        }
        Part.MassFraction = RuneHybridVoxelSource::VolumeCm3(Composition)/VolumeBefore;
        FSourceRegion Region;
        Region.Solid = Part.Surface;
        Region.Composition = MoveTemp(Composition);
        Region.Material = SourceRegions[FragmentIndex].Material;
        Region.bCompound = true;
        Region.Resistance = SourceRegions[FragmentIndex].Resistance;
        Region.ChipWorkJPerCm3 = SourceRegions[FragmentIndex].ChipWorkJPerCm3;
        Region.TemperatureK = SourceRegions[FragmentIndex].TemperatureK;
        Region.SpecificHeatJPerKgK = SourceRegions[FragmentIndex].SpecificHeatJPerKgK;
        Regions.Add(MoveTemp(Region));
        Parts.Add(MoveTemp(Part));
    }
    TArray<UDynamicMeshComponent*> StagedBodies;
    RuneHybridBodyReplacement::EFailure ReplacementFailure;
    if (!RuneHybridBodyReplacement::ReplaceCompound(*Parent,MoveTemp(Parts),StagedBodies,ReplacementFailure))
    {
        LastResult = TEXT("CompositionCutRefused:Replacement");
        return false;
    }
    for (int32 I=0; I<Regions.Num(); ++I)
    {
        Regions[I].Id = NextRegionId++;
        if (I==0)
        {
            SourceRegions[FragmentIndex] = MoveTemp(Regions[I]);
            Fragments[FragmentIndex] = StagedBodies[I];
        }
        else
        {
            SourceRegions.Add(MoveTemp(Regions[I]));
            Fragments.Add(StagedBodies[I]);
        }
    }
    if (GrabHandle && GrabHandle->GetGrabbedComponent() == Parent) { ReleaseGrab(); }
    Parent->DestroyComponent();
    ApplyMotionFieldSettings();
    LastResult = TEXT("CutAccepted:UniformCompoundProxyMass");
    return true;
}

bool ARuneHybridConvexActor::ResetBody()
{
    check(IsInGameThread());
    if (!GetWorld() || Fragments.IsEmpty() || SourceRegions.Num() != Fragments.Num()
        || !GetActorScale3D().Equals(FVector::OneVector))
    {
        LastResult = TEXT("ResetRefused:InvalidBodyOrScale");
        return false;
    }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridReset), false);
    Query.AddIgnoredActor(this);
    FBox Bounds(FVector(-50), FVector(50));
    if (InitialComposition.IsSet())
    {
        Bounds = FBox(ForceInit);
        for (const RuneHybridVoxelSource::FCell& Cell : InitialComposition->Cells)
        {
            for (int32 Vertex : Cell.Solid.VertexIndicesItr())
            {
                Bounds += FVector(Cell.Solid.GetVertex(Vertex));
            }
        }
    }
    if (GetWorld()->OverlapBlockingTestByChannel(GetActorTransform().TransformPosition(Bounds.GetCenter()),
        GetActorQuat(), ECC_PhysicsBody, FCollisionShape::MakeBox(Bounds.GetExtent()+FVector(1)), Query))
    {
        LastResult = TEXT("ResetRefused:SpawnBlocked");
        return false;
    }
    TArray<TObjectPtr<UDynamicMeshComponent>> PreviousFragments = MoveTemp(Fragments);
    TArray<FSourceRegion> PreviousRegions = MoveTemp(SourceRegions);
    if (!(InitialComposition.IsSet() ? InitializeComposition(InitialComposition.GetValue()) : InitializeBody()))
    {
        Fragments = MoveTemp(PreviousFragments);
        SourceRegions = MoveTemp(PreviousRegions);
        LastResult = TEXT("ResetRefused:CollisionNotReady");
        return false;
    }
    ReleaseGrab();
    for (UDynamicMeshComponent* Fragment : PreviousFragments)
    {
        if (IsValid(Fragment))
        {
            Fragment->DestroyComponent();
        }
    }
    LastResult = InitialComposition.IsSet() ? TEXT("ResetAccepted:OriginalCompoundProxyMass")
        : TEXT("ResetAccepted:UniformConvexProxyMass");
    return true;
}

bool ARuneHybridConvexActor::CutFragment(int32 FragmentIndex, FVector WorldOrigin, FVector WorldNormal)
{
    check(IsInGameThread());
    if (!Fragments.IsValidIndex(FragmentIndex) || !IsValid(Fragments[FragmentIndex])
        || WorldOrigin.ContainsNaN() || WorldNormal.ContainsNaN() || !WorldNormal.Normalize())
    {
        LastResult = TEXT("InvalidSelectionOrPlane");
        return false;
    }
    if (Fragments.Num() >= MaxFragments)
    {
        LastResult = TEXT("FragmentCapacity");
        return false;
    }
    if (SourceRegions.Num() != Fragments.Num())
    {
        LastResult = TEXT("SourceRegionMismatch");
        return false;
    }
    if (SourceRegions[FragmentIndex].bCompound)
    {
        return CutComposition(FragmentIndex,WorldOrigin,WorldNormal);
    }
    UDynamicMeshComponent* Parent = Fragments[FragmentIndex];
    const FTransform Transform = Parent->GetComponentTransform();
    RuneHybridPlaneCut::FResult Parts;
    RuneHybridPlaneCut::EFailure CutFailure;
    if (!RuneHybridPlaneCut::Stage(SourceRegions[FragmentIndex].Solid,
        FVector3d(Transform.InverseTransformPosition(WorldOrigin)),
        FVector3d(Transform.InverseTransformVectorNoScale(WorldNormal)), 1.e-5, Parts, CutFailure))
    {
        LastResult = FString::Printf(TEXT("CutRefused:%d"), static_cast<int32>(CutFailure));
        return false;
    }
    const double NegativeVolume = Volume(Parts.Negative);
    const double PositiveVolume = Volume(Parts.Positive);
    RuneHybridVoxelSource::FPartition CompositionParts;
    RuneHybridVoxelSource::EFailure SourceFailure;
    if (!RuneHybridVoxelSource::Partition(SourceRegions[FragmentIndex].Composition,
        FVector3d(Transform.InverseTransformPosition(WorldOrigin)),
        FVector3d(Transform.InverseTransformVectorNoScale(WorldNormal)), CompositionParts, SourceFailure))
    {
        LastResult = TEXT("CompositionCutRefused");
        return false;
    }
    if (RuneHybridVoxelSource::CountComponents(CompositionParts.Negative) != 1
        || RuneHybridVoxelSource::CountComponents(CompositionParts.Positive) != 1)
    {
        LastResult = TEXT("CompositionDisconnectedUnsupported");
        return false;
    }
    if (FMath::Abs(RuneHybridVoxelSource::VolumeCm3(CompositionParts.Negative)-NegativeVolume) > .01
        || FMath::Abs(RuneHybridVoxelSource::VolumeCm3(CompositionParts.Positive)-PositiveVolume) > .01)
    {
        LastResult = TEXT("CompositionSurfaceMismatch");
        return false;
    }
    FSourceRegion NegativeRegion;
    FSourceRegion PositiveRegion;
    NegativeRegion.Composition = MoveTemp(CompositionParts.Negative);
    PositiveRegion.Composition = MoveTemp(CompositionParts.Positive);
    NegativeRegion.Solid.Copy(Parts.Negative);
    PositiveRegion.Solid.Copy(Parts.Positive);
    NegativeRegion.Cell = PositiveRegion.Cell = SourceRegions[FragmentIndex].Cell;
    NegativeRegion.Material = PositiveRegion.Material = SourceRegions[FragmentIndex].Material;
    NegativeRegion.Resistance = PositiveRegion.Resistance = SourceRegions[FragmentIndex].Resistance;
    NegativeRegion.ChipWorkJPerCm3 = PositiveRegion.ChipWorkJPerCm3
        = SourceRegions[FragmentIndex].ChipWorkJPerCm3;
    NegativeRegion.TemperatureK = PositiveRegion.TemperatureK = SourceRegions[FragmentIndex].TemperatureK;
    NegativeRegion.SpecificHeatJPerKgK = PositiveRegion.SpecificHeatJPerKgK
        = SourceRegions[FragmentIndex].SpecificHeatJPerKgK;
    TArray<UDynamicMeshComponent*> StagedChildren;
    RuneHybridBodyReplacement::EFailure Failure;
    if (!RuneHybridBodyReplacement::ReplaceConvex(*Parent, MoveTemp(Parts),
        NegativeVolume / (NegativeVolume + PositiveVolume), StagedChildren, Failure))
    {
        LastResult = FString::Printf(TEXT("ReplacementRefused:%d"), static_cast<int32>(Failure));
        return false;
    }
    NegativeRegion.Id = NextRegionId++;
    PositiveRegion.Id = NextRegionId++;
    SourceRegions[FragmentIndex] = MoveTemp(NegativeRegion);
    SourceRegions.Add(MoveTemp(PositiveRegion));
    Fragments[FragmentIndex] = StagedChildren[0];
    Fragments.Add(StagedChildren[1]);
    if (GrabHandle && GrabHandle->GetGrabbedComponent() == Parent) { ReleaseGrab(); }
    Parent->DestroyComponent();
    ApplyMotionFieldSettings();
    LastResult = TEXT("CutAccepted:UniformConvexProxyMass");
    return true;
}

bool ARuneHybridConvexActor::ImpulseFragment(int32 FragmentIndex, FVector Impulse, FVector WorldPoint)
{
    check(IsInGameThread());
    if (!Fragments.IsValidIndex(FragmentIndex) || !IsValid(Fragments[FragmentIndex])
        || Impulse.ContainsNaN() || WorldPoint.ContainsNaN() || !Fragments[FragmentIndex]->IsSimulatingPhysics())
    {
        LastResult = TEXT("InvalidImpulseOrSelection");
        return false;
    }
    Fragments[FragmentIndex]->AddImpulseAtLocation(Impulse, WorldPoint);
    LastResult = TEXT("ImpulseAccepted");
    return true;
}


void ARuneHybridConvexActor::EndPlay(const EEndPlayReason::Type Reason)
{
    DisableHybridControls();
    Super::EndPlay(Reason);
}

bool ARuneHybridConvexActor::EnableHybridControls(APlayerController* Player)
{
    if (!IsValid(Player) || Player->GetWorld() != GetWorld()
        || !Cast<UEnhancedPlayerInput>(Player->PlayerInput))
    {
        return false;
    }
    ULocalPlayer* Local = Player->GetLocalPlayer();
    UEnhancedInputLocalPlayerSubsystem* Subsystem = Local
        ? Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (!Subsystem)
    {
        return false;
    }
    if (HybridPlayer == Player && HybridInput)
    {
        return true;
    }
    DisableHybridControls();
    HybridPlayer = Player;
    HybridContext = NewObject<UInputMappingContext>(this);
    HybridInput = NewObject<UEnhancedInputComponent>(this);
    AddInstanceComponent(HybridInput);
    HybridInput->RegisterComponent();
    HybridInput->bBlockInput = false;
    UInputAction* Grab = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Grab, EKeys::G);
    HybridInput->BindAction(Grab, ETriggerEvent::Started, this, &ARuneHybridConvexActor::GrabInput);
    UInputAction* Contact = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Contact, EKeys::M);
    HybridInput->BindAction(Contact, ETriggerEvent::Started, this, &ARuneHybridConvexActor::ContactProfileInput);
    UInputAction* Gravity = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Gravity, EKeys::H);
    HybridInput->BindAction(Gravity, ETriggerEvent::Started, this, &ARuneHybridConvexActor::GravityInput);
    UInputAction* Field = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Field, EKeys::N);
    HybridInput->BindAction(Field, ETriggerEvent::Started, this, &ARuneHybridConvexActor::MotionFieldInput);
    UInputAction* Wave = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Wave, EKeys::B);
    HybridInput->BindAction(Wave, ETriggerEvent::Started, this, &ARuneHybridConvexActor::AftershockInput);
    UInputAction* Exposure = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Exposure, EKeys::F10);
    HybridInput->BindAction(Exposure, ETriggerEvent::Started, this, &ARuneHybridConvexActor::ExposureInput);
    UInputAction* Heat = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Heat, EKeys::F9);
    HybridInput->BindAction(Heat, ETriggerEvent::Started, this, &ARuneHybridConvexActor::HeatInput);
    UInputAction* View = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(View, EKeys::F4);
    HybridInput->BindAction(View, ETriggerEvent::Started, this, &ARuneHybridConvexActor::ViewInput);
    UInputAction* Reset = NewObject<UInputAction>(HybridContext);
    UInputAction* Preview = NewObject<UInputAction>(HybridContext);
    UInputAction* Cut = NewObject<UInputAction>(HybridContext);
    UInputAction* Impulse = NewObject<UInputAction>(HybridContext);
    HybridContext->MapKey(Reset, EKeys::F5);
    HybridInput->BindAction(Reset, ETriggerEvent::Started, this, &ARuneHybridConvexActor::ResetInput);
    HybridContext->MapKey(Preview, EKeys::F6);
    HybridContext->MapKey(Cut, EKeys::F7);
    HybridContext->MapKey(Impulse, EKeys::F8);
    HybridInput->BindAction(Preview, ETriggerEvent::Started, this, &ARuneHybridConvexActor::PreviewInput);
    HybridInput->BindAction(Cut, ETriggerEvent::Started, this, &ARuneHybridConvexActor::CutInput);
    HybridInput->BindAction(Impulse, ETriggerEvent::Started, this, &ARuneHybridConvexActor::ImpulseInput);
    const auto Axis = [this](FKey Positive, FKey Negative)
    {
        UInputAction* Action = NewObject<UInputAction>(HybridContext);
        Action->ValueType = EInputActionValueType::Axis1D;
        Action->bConsumesActionAndAxisMappings = true;
        Action->TriggerEventsThatConsumeLegacyKeys = static_cast<int32>(ETriggerEvent::Triggered);
        HybridContext->MapKey(Action, Positive);
        FEnhancedActionKeyMapping& Mapping = HybridContext->MapKey(Action, Negative);
        Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(HybridContext));
        return Action;
    };
    HybridInput->BindAction(Axis(EKeys::I, EKeys::K), ETriggerEvent::Triggered, this, &ARuneHybridConvexActor::ForwardInput);
    HybridInput->BindAction(Axis(EKeys::L, EKeys::J), ETriggerEvent::Triggered, this, &ARuneHybridConvexActor::RightInput);
    HybridInput->BindAction(Axis(EKeys::U, EKeys::O), ETriggerEvent::Triggered, this, &ARuneHybridConvexActor::UpInput);
    HybridInput->BindAction(Axis(EKeys::Right, EKeys::Left), ETriggerEvent::Triggered, this, &ARuneHybridConvexActor::YawInput);
    HybridInput->BindAction(Axis(EKeys::Down, EKeys::Up), ETriggerEvent::Triggered, this, &ARuneHybridConvexActor::PitchInput);
    GetWorldTimerManager().SetTimer(AimFeedbackTimer, this, &ARuneHybridConvexActor::UpdateAimFeedback, .1f, true);
    Player->PushInputComponent(HybridInput);
    Subsystem->AddMappingContext(HybridContext, 10);
    return true;
}

void ARuneHybridConvexActor::DisableHybridControls()
{
    ReleaseGrab();
    GetWorldTimerManager().ClearTimer(AimFeedbackTimer);
    if (GEngine)
    {
        GEngine->RemoveOnScreenDebugMessage(0x48594149);
    }

    if (APlayerController* Player = HybridPlayer.Get())
    {
        if (ULocalPlayer* Local = Player->GetLocalPlayer())
        {
            if (UEnhancedInputLocalPlayerSubsystem* Subsystem = Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
            {
                if (HybridContext)
                {
                    Subsystem->RemoveMappingContext(HybridContext);
                }
            }
        }
        if (HybridInput)
        {
            Player->PopInputComponent(HybridInput);
        }
    }
    if (HybridInput)
    {
        HybridInput->DestroyComponent();
    }
    HybridInput = nullptr;
    HybridContext = nullptr;
    HybridPlayer.Reset();
}

void ARuneHybridConvexActor::RunInputCommand(const TCHAR* Name)
{
    IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(Name);
    IConsoleCommand* Command = Object ? Object->AsCommand() : nullptr;
    if (Command && HybridPlayer.IsValid() && GetWorld()->GetFirstPlayerController() == HybridPlayer.Get())
    {
        Command->Execute(TArray<FString>(), GetWorld(), *GLog);
    }
}

void ARuneHybridConvexActor::ViewInput() { RunInputCommand(TEXT("rune.Hybrid.View")); }
void ARuneHybridConvexActor::ResetInput() { RunInputCommand(TEXT("rune.Hybrid.Reset")); }
void ARuneHybridConvexActor::PreviewInput() { RunInputCommand(TEXT("rune.Hybrid.Preview")); }
void ARuneHybridConvexActor::CutInput() { RunInputCommand(TEXT("rune.Hybrid.Cut")); }
void ARuneHybridConvexActor::ImpulseInput() { RunInputCommand(TEXT("rune.Hybrid.Impulse")); }
void ARuneHybridConvexActor::AftershockInput() { RunInputCommand(TEXT("rune.Hybrid.Aftershock")); }
void ARuneHybridConvexActor::ExposureInput() { RunInputCommand(TEXT("rune.Hybrid.Exposure")); }
void ARuneHybridConvexActor::HeatInput() { RunInputCommand(TEXT("rune.Hybrid.Heat")); }

uint64 ARuneHybridConvexActor::GetSourceRegionId(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].Id : 0;
}

double ARuneHybridConvexActor::GetSourceVolumeCm3(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? Volume(SourceRegions[FragmentIndex].Solid) : 0;
}

FIntVector ARuneHybridConvexActor::GetSourceCell(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].Cell : FIntVector(INDEX_NONE);
}

FName ARuneHybridConvexActor::GetSourceMaterial(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].Material : NAME_None;
}

void ARuneHybridConvexActor::MoveNavigation(const FInputActionValue& Value, FVector Direction)
{
    APlayerController* Player = HybridPlayer.Get();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (IsValid(Pawn) && Pawn->GetMovementComponent())
    {
        Pawn->AddMovementInput(Direction, Value.Get<float>());
    }
}

void ARuneHybridConvexActor::ForwardInput(const FInputActionValue& Value)
{
    if (HybridPlayer.IsValid())
    {
        MoveNavigation(Value, FRotator(0, HybridPlayer->GetControlRotation().Yaw, 0).Vector());
    }
}

void ARuneHybridConvexActor::RightInput(const FInputActionValue& Value)
{
    if (HybridPlayer.IsValid())
    {
        MoveNavigation(Value, FRotationMatrix(FRotator(0, HybridPlayer->GetControlRotation().Yaw, 0)).GetUnitAxis(EAxis::Y));
    }
}

void ARuneHybridConvexActor::UpInput(const FInputActionValue& Value)
{
    MoveNavigation(Value, FVector::UpVector);
}

void ARuneHybridConvexActor::YawInput(const FInputActionValue& Value)
{
    if (HybridPlayer.IsValid() && !HybridPlayer->IsLookInputIgnored())
    {
        HybridPlayer->RotationInput.Yaw += Value.Get<float>() * 60 * GetWorld()->GetDeltaSeconds();
    }
}

void ARuneHybridConvexActor::PitchInput(const FInputActionValue& Value)
{
    if (HybridPlayer.IsValid() && !HybridPlayer->IsLookInputIgnored())
    {
        HybridPlayer->RotationInput.Pitch += Value.Get<float>() * 60 * GetWorld()->GetDeltaSeconds();
    }
}

void ARuneHybridConvexActor::UpdateAimFeedback()
{
    APlayerController* Player = HybridPlayer.Get();
    if (!IsValid(Player))
    {
        return;
    }
    FVector Origin;
    FRotator Rotation;
    Player->GetPlayerViewPoint(Origin, Rotation);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridFeedback), false);
    Query.AddIgnoredActor(Player->GetPawn());
    FHitResult Hit;
    const bool HitSomething = GetWorld()->LineTraceSingleByChannel(Hit, Origin,
        Origin + Rotation.Vector() * 2000, ECC_Visibility, Query);
    ARuneHybridConvexActor* Target = HitSomething ? Cast<ARuneHybridConvexActor>(Hit.GetActor()) : nullptr;
    const int32 Index = IsValid(Target) ? Target->Fragments.IndexOfByPredicate(
        [&Hit](const TObjectPtr<UDynamicMeshComponent>& Fragment) { return Fragment.Get() == Hit.GetComponent(); }) : INDEX_NONE;
    const FColor Color = Index != INDEX_NONE ? FColor::Green : FColor::Red;
    const FVector Center = Origin + Rotation.Vector() * 100;
    const FVector Right = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y) * .7;
    const FVector Up = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Z) * .7;
    DrawDebugLine(GetWorld(), Center - Right, Center + Right, Color, false, .12f, 1, .12f);
    DrawDebugLine(GetWorld(), Center - Up, Center + Up, Color, false, .12f, 1, .12f);
    const FString Status = Index != INDEX_NONE
        ? FString::Printf(TEXT("Aim: %s part=%d/%d region=%llu cells=%d material=%s\n"
            "Ready: native collision | mass=%.2fkg speed=%.1fcm/s spin=%.2frad/s T=%.2fK\nResistanceV1=%.3f | H gravity %.2fs | reservoir %.2fs T=%.2fK\n%s"),
            *Target->GetName(), Index, Target->Fragments.Num(), Target->GetSourceRegionId(Index),
            Target->GetCompositionCellCount(Index), *Target->GetSourceMaterial(Index).ToString(),
            Target->Fragments[Index]->GetMass(), Target->Fragments[Index]->GetPhysicsLinearVelocity().Size(),
            Target->Fragments[Index]->GetPhysicsAngularVelocityInRadians().Size(), Target->GetTemperatureK(Index),
            Target->GetResistanceFraction(Index), Target->GetGravityStatusRemaining(),
            Target->GetThermalExchangeRemaining(), Target->GetReservoirTemperatureK(), *Target->LastResult)
        : FString::Printf(TEXT("Aim: %s (no enrolled fragment; no redirection)"), HitSomething ? TEXT("blocked/static") : TEXT("miss"));
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(0x48594149, .2f, Color, Status);
    }
}

int32 ARuneHybridConvexActor::GetCompositionCellCount(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].Composition.Cells.Num() : 0;
}

double ARuneHybridConvexActor::GetCompositionVolumeCm3(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex)
        ? RuneHybridVoxelSource::VolumeCm3(SourceRegions[FragmentIndex].Composition) : 0;
}

bool ARuneHybridConvexActor::HeatFragment(int32 FragmentIndex, double HeatJ, FGuid OperationId)
{
    check(IsInGameThread());
    if (!OperationId.IsValid() || !SourceRegions.IsValidIndex(FragmentIndex)
        || !Fragments.IsValidIndex(FragmentIndex) || !IsValid(Fragments[FragmentIndex]))
    {
        LastResult = TEXT("HeatRefused:InvalidOperationOrSelection");
        return false;
    }
    if (AppliedHeatOperations.Contains(OperationId))
    {
        LastResult = TEXT("HeatRefused:DuplicateOperation");
        return false;
    }
    constexpr int32 MaxHeatOperations = 1024;
    if (AppliedHeatOperations.Num() >= MaxHeatOperations)
    {
        LastResult = TEXT("HeatRefused:OperationHistoryCapacity");
        return false;
    }
    FSourceRegion& Region = SourceRegions[FragmentIndex];
    RuneHybridMaterialModel::FThermalBody Thermal;
    Thermal.MassKg = Fragments[FragmentIndex]->GetMass();
    Thermal.SpecificHeatJPerKgK = Region.SpecificHeatJPerKgK;
    Thermal.TemperatureK = Region.TemperatureK;
    double Temperature;
    RuneHybridMaterialModel::EFailure Failure;
    if (!RuneHybridMaterialModel::ApplyHeat(Thermal, HeatJ, Temperature, Failure))
    {
        LastResult = TEXT("HeatRefused:InvalidEnergyOrThermalState");
        return false;
    }
    Region.TemperatureK = Temperature;
    AppliedHeatOperations.Add(OperationId);
    LastResult = FString::Printf(TEXT("HeatAccepted:Q=%.0fJ T=%.2fK c=%.0fJ/kgK material=%s resistanceV1=%.3f"),
        HeatJ, Temperature, Region.SpecificHeatJPerKgK, *Region.Material.ToString(), GetResistanceFraction(FragmentIndex));
    return true;
}

double ARuneHybridConvexActor::GetResistanceFraction(int32 FragmentIndex) const
{
    double Fraction = 0;
    RuneHybridMaterialModel::EFailure Failure;
    if (SourceRegions.IsValidIndex(FragmentIndex))
    {
        const FSourceRegion& Region = SourceRegions[FragmentIndex];
        RuneHybridMaterialModel::ResistanceFraction(Region.Resistance,Region.TemperatureK,Fraction,Failure);
    }
    return Fraction;
}

double ARuneHybridConvexActor::GetTemperatureK(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].TemperatureK : 0;
}

double ARuneHybridConvexActor::GetSpecificHeatJPerKgK(int32 FragmentIndex) const
{
    return SourceRegions.IsValidIndex(FragmentIndex) ? SourceRegions[FragmentIndex].SpecificHeatJPerKgK : 0;
}

bool ARuneHybridConvexActor::ExposeFragment(int32 FragmentIndex, FVector WorldPoint, FVector OutwardNormal,
    FVector ImpulseKgCmPerSecond, double DamageWorkJ, FGuid OperationId)
{
    check(IsInGameThread());
    if (!OperationId.IsValid() || !SourceRegions.IsValidIndex(FragmentIndex)
        || !Fragments.IsValidIndex(FragmentIndex) || !IsValid(Fragments[FragmentIndex])
        || !Fragments[FragmentIndex]->IsSimulatingPhysics() || WorldPoint.ContainsNaN()
        || ImpulseKgCmPerSecond.ContainsNaN() || OutwardNormal.ContainsNaN()
        || !OutwardNormal.Normalize() || !FMath::IsFinite(DamageWorkJ) || DamageWorkJ < 0)
    {
        LastResult = TEXT("ExposureRefused:InvalidOperationSelectionOrWork");
        return false;
    }
    if (AppliedExposureOperations.Contains(OperationId) || AppliedExposureOperations.Num() >= 1024)
    {
        LastResult = TEXT("ExposureRefused:DuplicateOrHistoryCapacity");
        return false;
    }
    const FSourceRegion& Region = SourceRegions[FragmentIndex];
    constexpr double MaxChipFraction = .2;
    constexpr double DepthInCells = .2;
    const FVector PlaneOrigin = WorldPoint-OutwardNormal*(Region.Composition.CellSizeCm*DepthInCells);
    const FTransform Transform = Fragments[FragmentIndex]->GetComponentTransform();
    RuneHybridVoxelSource::FPartition Split;
    RuneHybridVoxelSource::EFailure Failure;
    if (!RuneHybridVoxelSource::Partition(Region.Composition,
        FVector3d(Transform.InverseTransformPosition(PlaneOrigin)),
        FVector3d(Transform.InverseTransformVectorNoScale(OutwardNormal)),Split,Failure))
    {
        LastResult = TEXT("ExposureRefused:NoLocalCap");
        return false;
    }
    const double TotalVolume = RuneHybridVoxelSource::VolumeCm3(Region.Composition);
    const double CapVolume = RuneHybridVoxelSource::VolumeCm3(Split.Positive);
    if (CapVolume > TotalVolume*MaxChipFraction)
    {
        LastResult = TEXT("ExposureRefused:NonlocalCap");
        return false;
    }
    double ResistanceFraction;
    RuneHybridMaterialModel::EFailure ResistanceFailure;
    if (!RuneHybridMaterialModel::ResistanceFraction(Region.Resistance,Region.TemperatureK,
        ResistanceFraction,ResistanceFailure))
    { LastResult = TEXT("ExposureRefused:ThermalResistance"); return false; }
    const double RequiredWorkJ = CapVolume*Region.ChipWorkJPerCm3*ResistanceFraction;
    if (DamageWorkJ < RequiredWorkJ)
    {
        Fragments[FragmentIndex]->AddImpulseAtLocation(ImpulseKgCmPerSecond,WorldPoint);
        AppliedExposureOperations.Add(OperationId);
        LastResult = FString::Printf(TEXT("ExposureAccepted:MomentumOnly work=%.2fJ required=%.2fJ"),
            DamageWorkJ,RequiredWorkJ);
        return true;
    }
    const int32 PreviousCount = Fragments.Num();
    const double Mass = Fragments[FragmentIndex]->GetMass();
    if (!CutFragment(FragmentIndex,PlaneOrigin,OutwardNormal))
    {
        LastResult = TEXT("ExposureRefused:")+LastResult;
        return false;
    }
    const auto ApplyShare = [this,Mass,ImpulseKgCmPerSecond,WorldPoint](int32 Index)
    {
        UDynamicMeshComponent* Part = Fragments[Index];
        Part->AddImpulseAtLocation(ImpulseKgCmPerSecond*(Part->GetMass()/Mass),WorldPoint);
    };
    ApplyShare(FragmentIndex);
    for (int32 Index=PreviousCount; Index<Fragments.Num(); ++Index) { ApplyShare(Index); }
    AppliedExposureOperations.Add(OperationId);
    LastResult = FString::Printf(TEXT("ExposureAccepted:ShallowPlaneChip work=%.2fJ required=%.2fJ cap=%.4f"),
        DamageWorkJ,RequiredWorkJ,CapVolume/TotalVolume);
    return true;
}

bool ARuneHybridConvexActor::Aftershock(FVector WorldOrigin, double RadiusCm,
    double ImpulseKgCmPerSecond, double DamageWorkJ, FGuid OperationId)
{
    check(IsInGameThread());
    if (!OperationId.IsValid() || WorldOrigin.ContainsNaN() || !FMath::IsFinite(RadiusCm)
        || RadiusCm<=0 || !FMath::IsFinite(ImpulseKgCmPerSecond) || ImpulseKgCmPerSecond<0
        || !FMath::IsFinite(DamageWorkJ) || DamageWorkJ<0)
    {
        LastResult=TEXT("AftershockRefused:InvalidOperationOrExposure");
        return false;
    }
    if (AppliedAftershockOperations.Contains(OperationId) || AppliedAftershockOperations.Num()>=1024)
    {
        LastResult=TEXT("AftershockRefused:DuplicateOrHistoryCapacity");
        return false;
    }
    TArray<FHitResult> Hits;
    TArray<int32> Indices;
    Hits.Reserve(Fragments.Num()); Indices.Reserve(Fragments.Num());
    for (int32 I=0; I<Fragments.Num(); ++I)
    {
        UDynamicMeshComponent* Part=Fragments[I];
        if (!IsValid(Part) || !Part->IsSimulatingPhysics()) { continue; }
        FVector Closest;
        if (Part->GetClosestPointOnCollision(WorldOrigin,Closest)<=UE_SMALL_NUMBER) { continue; }
        const FVector TraceEnd=Closest+(Closest-WorldOrigin).GetSafeNormal();
        FHitResult Hit;
        if (Part->LineTraceComponent(Hit,WorldOrigin,TraceEnd,FCollisionQueryParams())
            && !Hit.bStartPenetrating && FVector::Dist(WorldOrigin,Hit.ImpactPoint)<RadiusCm)
        {
            Indices.Add(I); Hits.Add(Hit);
        }
    }
    if (Indices.IsEmpty())
    {
        LastResult=TEXT("AftershockRefused:NoAdmittedSurface");
        return false;
    }
    AppliedAftershockOperations.Add(OperationId);
    int32 Accepted=0,Chipped=0;
    FString Refusal=TEXT("None");
    for (int32 I=0; I<Indices.Num(); ++I)
    {
        const FHitResult& Hit=Hits[I];
        const FVector Offset=Hit.ImpactPoint-WorldOrigin;
        const double Falloff=1.-Offset.Size()/RadiusCm;
        if (ExposeFragment(Indices[I],Hit.ImpactPoint,Hit.ImpactNormal,
            Offset.GetSafeNormal()*(ImpulseKgCmPerSecond*Falloff),DamageWorkJ*Falloff,FGuid::NewGuid()))
        {
            ++Accepted;
            if (LastResult.StartsWith(TEXT("ExposureAccepted:ShallowPlaneChip"))) { ++Chipped; }
        }
        else { Refusal=LastResult; }
    }
    LastResult=FString::Printf(TEXT("Aftershock%s:Snapshot targets=%d accepted=%d chipped=%d refused=%d consumed=1 lastRefusal=%s"),
        Accepted ? TEXT("Accepted") : TEXT("Refused"),Indices.Num(),Accepted,Chipped,Indices.Num()-Accepted,*Refusal);
    return Accepted>0;
}


bool ARuneHybridConvexActor::ConfigureContactProfile(double Friction, double Restitution)
{
    check(IsInGameThread());
    if (!FMath::IsFinite(Friction) || !FMath::IsFinite(Restitution)
        || Friction < 0 || Friction > 1 || Restitution < 0 || Restitution > 1)
    {
        LastResult = TEXT("ContactProfileRefused:InvalidOrOutOfProfile");
        return false;
    }
    if (Fragments.IsEmpty())
    {
        LastResult = TEXT("ContactProfileRefused:NoFragments");
        return false;
    }
    for (UDynamicMeshComponent* Part : Fragments)
    {
        if (!IsValid(Part) || !Part->IsSimulatingPhysics() || !Part->BodyInstance.IsValidBodyInstance())
        {
            LastResult = TEXT("ContactProfileRefused:BodyNotReady");
            return false;
        }
    }
    UPhysicalMaterial* Profile = NewObject<UPhysicalMaterial>(this);
    Profile->RaiseMassToPower = 1.0f; // 0C: pure geometry x density, not 0.75 default
    Profile->Friction = Friction;
    Profile->StaticFriction = Friction;
    Profile->Restitution = Restitution;
    Profile->bOverrideFrictionCombineMode = true;
    Profile->FrictionCombineMode = EFrictionCombineMode::Min;
    Profile->bOverrideRestitutionCombineMode = true;
    Profile->RestitutionCombineMode = EFrictionCombineMode::Max;
    ContactMaterial = Profile;
    for (UDynamicMeshComponent* Part : Fragments)
    {
        Part->SetPhysMaterialOverride(Profile);
        Part->WakeAllRigidBodies();
    }
    LastResult = FString::Printf(TEXT("ContactProfileAccepted:friction=%.3f restitution=%.3f combine=Min/Max fragments=%d"),
        Friction, Restitution, Fragments.Num());
    return true;
}

bool ARuneHybridConvexActor::ConfigureMotionField(FVector Acceleration, double Drag)
{
    check(IsInGameThread());
    if (Acceleration.ContainsNaN() || Acceleration.SizeSquared()>FMath::Square(5000.0)
        || !FMath::IsFinite(Drag) || Drag<0 || Drag>20 || Fragments.IsEmpty())
    {
        LastResult = TEXT("MotionFieldRefused:InvalidOrOutOfProfile");
        return false;
    }
    for (UDynamicMeshComponent* Part : Fragments)
    {
        if (!IsValid(Part) || !Part->IsSimulatingPhysics() || !Part->BodyInstance.IsValidBodyInstance())
        {
            LastResult = TEXT("MotionFieldRefused:BodyNotReady");
            return false;
        }
    }
    ExtraAcceleration = Acceleration;
    FieldDrag = Drag;
    bMotionFieldConfigured = true;
    ApplyMotionFieldSettings();
    LastResult = FString::Printf(TEXT("MotionFieldAccepted:extra_cm_s2=%s drag_s=%.3f fragments=%d"),
        *ExtraAcceleration.ToString(),FieldDrag,Fragments.Num());
    return true;
}

void ARuneHybridConvexActor::ApplyMotionFieldSettings()
{
    if (!bMotionFieldConfigured) { return; }
    for (UDynamicMeshComponent* Part : Fragments)
    {
        Part->SetLinearDamping(static_cast<float>(FieldDrag));
    }
    SetActorTickEnabled(!ExtraAcceleration.IsZero() || GravityStatusRemaining>0 || ThermalExchangeRemaining>0 || IsGrabbing());
}

void ARuneHybridConvexActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (IsGrabbing() && GrabPlayer.IsValid())
    {
        FVector Origin;
        FRotator Rotation;
        GrabPlayer->GetPlayerViewPoint(Origin, Rotation);
        if (!SetGrabTarget(Origin + Rotation.Vector() * GrabDistanceCm)) { ReleaseGrab(); }
    }
    UpdateGrabTarget();
    const double ThermalSeconds=FMath::Min(ThermalExchangeRemaining,static_cast<double>(DeltaSeconds));
    if (ThermalSeconds>0)
    {
        if (AdvanceThermalReservoir(ThermalSeconds))
        {
            ThermalExchangeRemaining=FMath::Max(0.0,ThermalExchangeRemaining-ThermalSeconds);
            if (ThermalExchangeRemaining==0)
            {
                LastResult=FString::Printf(TEXT("ThermalReservoirComplete:T=%.6fK heat_to_body=%.6fJ"),
                    ThermalReservoir.TemperatureK,ReservoirHeatToBodyJ);
            }
        }
        else
        {
            ThermalExchangeRemaining=0;
            LastResult=TEXT("ThermalReservoirStopped:InvalidStateNoStepCommitted");
        }
    }
    const double ActiveSeconds = FMath::Min(GravityStatusRemaining,static_cast<double>(DeltaSeconds));
    const FVector StatusAcceleration = DeltaSeconds>0 ? GravityStatusDelta*(ActiveSeconds/DeltaSeconds) : FVector::ZeroVector;
    for (UDynamicMeshComponent* Part : Fragments)
    {
        if (IsValid(Part) && Part->IsSimulatingPhysics())
        {
            Part->AddForce(ExtraAcceleration+StatusAcceleration,NAME_None,true);
        }
    }
    GravityStatusRemaining=FMath::Max(0.0,GravityStatusRemaining-ActiveSeconds);
    if (GravityStatusRemaining==0)
    {
        GravityStatusDelta=FVector::ZeroVector;
        SetActorTickEnabled(!ExtraAcceleration.IsZero() || ThermalExchangeRemaining>0 || IsGrabbing());
    }
}
void ARuneHybridConvexActor::GravityInput() { RunInputCommand(TEXT("rune.Hybrid.Gravity")); }
void ARuneHybridConvexActor::MotionFieldInput() { RunInputCommand(TEXT("rune.Hybrid.MotionField")); }
void ARuneHybridConvexActor::ContactProfileInput() { RunInputCommand(TEXT("rune.Hybrid.Contact")); }

bool ARuneHybridConvexActor::GrabFragment(int32 Index, FVector Point)
{
    check(IsInGameThread());
    if (IsGrabbing() || !Fragments.IsValidIndex(Index) || !IsValid(Fragments[Index])
        || Point.ContainsNaN() || !Fragments[Index]->IsSimulatingPhysics()
        || !Fragments[Index]->BodyInstance.IsValidBodyInstance())
    {
        LastResult = TEXT("GrabRefused:SelectionOrAlreadyHeld");
        return false;
    }
    FVector Surface;
    const float Distance = Fragments[Index]->GetClosestPointOnCollision(Point, Surface);
    if (Distance < 0 || Distance > 5)
    {
        LastResult = TEXT("GrabRefused:NotCollisionSurface");
        return false;
    }
    if (!GrabHandle)
    {
        GrabHandle = NewObject<UPhysicsHandleComponent>(this);
        AddInstanceComponent(GrabHandle);
        GrabHandle->RegisterComponent();
        GrabHandle->AddTickPrerequisiteActor(this);
        GrabHandle->SetLinearStiffness(750);
        GrabHandle->SetLinearDamping(200);
    }
    RequestedGrabTarget = Point;
    GrabLocalPoint = Fragments[Index]->GetComponentTransform().InverseTransformPosition(Point);
    bGrabPreviousCCD = Fragments[Index]->BodyInstance.bUseCCD;
    Fragments[Index]->SetUseCCD(true);
    GrabHandle->GrabComponentAtLocation(Fragments[Index], NAME_None, Point);
    if (!IsGrabbing())
    {
        Fragments[Index]->SetUseCCD(bGrabPreviousCCD);
        LastResult = TEXT("GrabRefused:NativeConstraint");
        return false;
    }
    SetActorTickEnabled(true);
    LastResult = TEXT("GrabAccepted:NativeSpringFreeRotation");
    return true;
}

bool ARuneHybridConvexActor::IsGrabbing() const
{
    return GrabHandle && IsValid(GrabHandle->GetGrabbedComponent());
}

bool ARuneHybridConvexActor::SetGrabTarget(FVector Target)
{
    check(IsInGameThread());
    if (!IsGrabbing() || Target.ContainsNaN()
        || FVector::DistSquared(Target, GrabHandle->GetGrabbedComponent()->GetComponentLocation()) > FMath::Square(2000.0))
    {
        LastResult = TEXT("GrabTargetRefused:NotHeldOrOutOfReach");
        return false;
    }
    RequestedGrabTarget = Target;
    UpdateGrabTarget();
    return true;
}

void ARuneHybridConvexActor::ReleaseGrab()
{
    check(IsInGameThread());
    if (IsGrabbing()) { GrabHandle->GetGrabbedComponent()->SetUseCCD(bGrabPreviousCCD); }
    if (GrabHandle) { GrabHandle->ReleaseComponent(); }
    GrabPlayer.Reset();
    SetActorTickEnabled(!ExtraAcceleration.IsZero() || GravityStatusRemaining>0 || ThermalExchangeRemaining>0);
}

void ARuneHybridConvexActor::FollowGrabView(APlayerController* Player, float Distance)
{
    if (IsGrabbing() && IsValid(Player) && Player->GetWorld() == GetWorld()
        && FMath::IsFinite(Distance) && Distance >= 50 && Distance <= 2000)
    {
        GrabPlayer = Player;
        GrabDistanceCm = Distance;
    }
}
void ARuneHybridConvexActor::GrabInput() { RunInputCommand(TEXT("rune.Hybrid.Grab")); }

void ARuneHybridConvexActor::UpdateGrabTarget()
{
    if (!IsGrabbing()) { return; }
    UPrimitiveComponent* Held = GrabHandle->GetGrabbedComponent();
    const FVector Anchor = Held->GetComponentTransform().TransformPosition(GrabLocalPoint);
    const FVector Delta = RequestedGrabTarget - Anchor;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridGrabTarget), false);
    Query.AddIgnoredComponent(Held);
    if (GrabPlayer.IsValid()) { Query.AddIgnoredActor(GrabPlayer->GetPawn()); }
    FHitResult Hit;
    const FVector Extent = Held->Bounds.BoxExtent + FVector(1);
    const FVector Center = Held->Bounds.Origin;
    const bool Blocked = GetWorld()->SweepSingleByChannel(Hit, Center, Center + Delta,
        FQuat::Identity, ECC_PhysicsBody, FCollisionShape::MakeBox(Extent), Query);
    GrabHandle->SetTargetLocation(Blocked ? Anchor + Delta * FMath::Max(0.f, Hit.Time - .001f) : RequestedGrabTarget);
}

bool ARuneHybridConvexActor::ApplyGravityStatus(FVector Delta, double Duration)
{
    check(IsInGameThread());
    if (Delta.ContainsNaN() || Delta.SizeSquared()>FMath::Square(3000.0)
        || !FMath::IsFinite(Duration) || Duration<0 || Duration>60 || Fragments.IsEmpty())
    {
        LastResult=TEXT("GravityStatusRefused:InvalidOrOutOfProfile");
        return false;
    }
    for (UDynamicMeshComponent* Part : Fragments)
    {
        if (!IsValid(Part) || !Part->IsSimulatingPhysics() || !Part->BodyInstance.IsValidBodyInstance())
        {
            LastResult=TEXT("GravityStatusRefused:BodyNotReady");
            return false;
        }
    }
    GravityStatusRemaining=Duration;
    GravityStatusDelta=Duration>0 ? Delta : FVector::ZeroVector;
    SetActorTickEnabled(!ExtraAcceleration.IsZero() || Duration>0 || ThermalExchangeRemaining>0 || IsGrabbing());
    if (Duration>0 && !Delta.IsZero())
    {
        for (UDynamicMeshComponent* Part : Fragments) { Part->WakeAllRigidBodies(); }
    }
    LastResult=FString::Printf(TEXT("GravityStatusAccepted:delta_cm_s2=%s seconds=%.3f replacement_not_stack"),
        *GravityStatusDelta.ToString(),GravityStatusRemaining);
    return true;
}

bool ARuneHybridConvexActor::StartThermalReservoir(double MassKg, double SpecificHeat, double TemperatureK,
    double ConductanceWPerK, double DurationSeconds, FGuid OperationId)
{
    check(IsInGameThread());
    RuneHybridMaterialModel::FThermalBody Candidate{MassKg,SpecificHeat,TemperatureK};
    RuneHybridMaterialModel::FHeatExchange Probe;
    RuneHybridMaterialModel::EFailure Failure;
    if (!OperationId.IsValid() || AppliedReservoirOperations.Contains(OperationId)
        || AppliedReservoirOperations.Num()>=1024 || ThermalExchangeRemaining>0
        || !FMath::IsFinite(DurationSeconds) || DurationSeconds<=0 || DurationSeconds>60
        || !FMath::IsFinite(ConductanceWPerK) || ConductanceWPerK<=0 || ConductanceWPerK>1.e6
        || Fragments.IsEmpty() || Fragments.Num()!=SourceRegions.Num()
        || !RuneHybridMaterialModel::Exchange(Candidate,Candidate,ConductanceWPerK,DurationSeconds,Probe,Failure))
    {
        LastResult=TEXT("ThermalReservoirRefused:InvalidDuplicateActiveOrOutOfProfile");
        return false;
    }
    for (int32 I=0; I<Fragments.Num(); ++I)
    {
        if (!IsValid(Fragments[I]) || !Fragments[I]->BodyInstance.IsValidBodyInstance())
        {
            LastResult=TEXT("ThermalReservoirRefused:BodyNotReady");
            return false;
        }
        const RuneHybridMaterialModel::FThermalBody Body{Fragments[I]->GetMass(),
            SourceRegions[I].SpecificHeatJPerKgK,SourceRegions[I].TemperatureK};
        if (!RuneHybridMaterialModel::Exchange(Body,Candidate,ConductanceWPerK,DurationSeconds,Probe,Failure))
        {
            LastResult=TEXT("ThermalReservoirRefused:InvalidRegion");
            return false;
        }
    }
    ThermalReservoir=Candidate;
    ThermalConductance=ConductanceWPerK;
    ThermalExchangeRemaining=DurationSeconds;
    ReservoirHeatToBodyJ=0;
    AppliedReservoirOperations.Add(OperationId);
    SetActorTickEnabled(true);
    LastResult=FString::Printf(TEXT("ThermalReservoirAccepted:mass=%.3fkg c=%.3f T=%.3fK G=%.3fW/K seconds=%.3f explicit_new_source"),
        MassKg,SpecificHeat,TemperatureK,ConductanceWPerK,DurationSeconds);
    return true;
}

bool ARuneHybridConvexActor::AdvanceThermalReservoir(double Seconds)
{
    if (Seconds<=0 || !FMath::IsFinite(Seconds) || Fragments.IsEmpty() || Fragments.Num()!=SourceRegions.Num()) { return false; }
    double TotalCapacity=0;
    double WeightedTemperature=0;
    for (int32 I=0; I<Fragments.Num(); ++I)
    {
        if (!IsValid(Fragments[I]) || !Fragments[I]->BodyInstance.IsValidBodyInstance()) { return false; }
        const double Capacity=Fragments[I]->GetMass()*SourceRegions[I].SpecificHeatJPerKgK;
        if (!FMath::IsFinite(Capacity) || Capacity<=0 || !FMath::IsFinite(SourceRegions[I].TemperatureK)
            || SourceRegions[I].TemperatureK<0) { return false; }
        TotalCapacity+=Capacity;
        WeightedTemperature+=Capacity*SourceRegions[I].TemperatureK;
    }
    if (!FMath::IsFinite(TotalCapacity) || !FMath::IsFinite(WeightedTemperature) || TotalCapacity<=0) { return false; }
    const double Mean=WeightedTemperature/TotalCapacity;
    const RuneHybridMaterialModel::FThermalBody Aggregate{1,TotalCapacity,Mean};
    RuneHybridMaterialModel::FHeatExchange Exchange;
    RuneHybridMaterialModel::EFailure Failure;
    if (!RuneHybridMaterialModel::Exchange(Aggregate,ThermalReservoir,ThermalConductance,Seconds,Exchange,Failure)) { return false; }
    const double Decay=FMath::Exp(-ThermalConductance*Seconds/TotalCapacity);
    TArray<double,TInlineAllocator<32>> Temperatures;
    Temperatures.Reserve(SourceRegions.Num());
    for (const FSourceRegion& Region : SourceRegions)
    {
        const double Candidate=Exchange.TemperatureAK+(Region.TemperatureK-Mean)*Decay;
        if (!FMath::IsFinite(Candidate) || Candidate<0) { return false; }
        Temperatures.Add(Candidate);
    }
    const double Heat=ReservoirHeatToBodyJ-Exchange.HeatAToBJ;
    if (!FMath::IsFinite(Heat)) { return false; }
    for (int32 I=0; I<SourceRegions.Num(); ++I) { SourceRegions[I].TemperatureK=Temperatures[I]; }
    ThermalReservoir.TemperatureK=Exchange.TemperatureBK;
    ReservoirHeatToBodyJ=Heat;
    return true;
}
