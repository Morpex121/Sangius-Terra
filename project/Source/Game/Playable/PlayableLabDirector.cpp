#include "Playable/PlayableLabDirector.h"
#include "Combat/StatusEffectComponent.h"
#include "NPC/BasicNPC.h"
#include "Materials/MaterialContactReactions.h"
#include "Runes/HealthComponent.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Central/TerraR3.h"
#include "Data/MaterialVisualResolver.h"
#include "Materials/MaterialInterface.h"
#include "DrawDebugHelpers.h"

#include "Blueprint/UserWidget.h"
#include "Characters/PlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "World/GameTimeSubsystem.h"
#include "Components/InputComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Data/MaterialData.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Levels/MaterialLabFixture.h"
#include "Levels/MaterialLabHeatPad.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/Paths.h"
#include "Playable/PlayableLabHud.h"
#include "Playable/PlayableLabJournalSave.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/TerraFirebreak.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "UI/ChainBuilderWidget.h"
#include "World/ZoneStateSubsystem.h"
#include "World/TerraSystemLinks.h"
#include "World/SimLoadGovernor.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "World/TerraSystemsSave.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"

namespace
{
    const FLinearColor PlayableWarm(1.f, 0.86f, 0.55f, 1.f);
    const FLinearColor PlayableCool(0.60f, 0.82f, 1.f, 1.f);
    const FLinearColor PlayableGood(0.55f, 1.f, 0.65f, 1.f);
    const FLinearColor PlayableWarn(1.f, 0.55f, 0.35f, 1.f);

    // Lab service reset: retire the old body cleanly BEFORE spawning its
    // replacement so Chaos never sees old and new colliders overlapping in the
    // same physics frame (a respawned copper cube launched/fell through terrain
    // in PIE when the old collider was still active at the same transform).
    static void PlayableRetireActor(AActor* Actor)
    {
        if (!IsValid(Actor))
        {
            return;
        }
        if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
        {
            if (Root->IsSimulatingPhysics())
            {
                Root->SetSimulatePhysics(false);
            }
            Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
        Actor->Destroy();
    }
}

APlayableLabDirector::APlayableLabDirector()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("DirectorRoot"));
}

void APlayableLabDirector::SetupPlayableSlice(const FVector& InOriginCm, APawn* InPawn, AStTerrainLabGameMode* InGameMode)
{
    OriginCm = InOriginCm;
    UnbindContactObserver();
    MeasuredTime=-1.;
    MeasuredFrame=MAX_uint64;
    BoundPawn = InPawn;
    ContactTime=-1.;
    ContactBodies.Reset();
    if(auto* NewCharacter=Cast<ACharacter>(InPawn))
    {
        auto* Capsule=NewCharacter->GetCapsuleComponent();
        Capsule->OnComponentHit.AddUniqueDynamic(this,&APlayableLabDirector::ObserveCargoContact);
        const auto* Instance=Capsule->GetBodyInstance();
        if(NewCharacter->HasAuthority() && Instance && !Instance->bNotifyRigidBodyCollision &&
            FTerraWorldFrame::Get(GetWorld()))
        {
            Capsule->SetNotifyRigidBodyCollision(true);
            bEnabledHitEvents=true;
        }
    }
    LabGameMode = InGameMode;

    LoadZoneHeights();

    ObjectiveTitles = {
        TEXT("Training: leave the spawn spot"),
        TEXT("Training: open the rune picker"),
        TEXT("Training: queue a rune into the chain"),
        TEXT("Training: cast an accepted rune"),
        TEXT("Experiment: heat copper above its start T"),
        TEXT("Experiment: freeze basin water to solid"),
        TEXT("Experiment: slice the log into halves + chips"),
        TEXT("Experiment: move a block with a field rune"),
        TEXT("Explore: reach the lake shore"),
        TEXT("Housekeeping: save the journal (F5)")
    };
    ObjectiveExpected = {
        TEXT("Player leaves the spawn spot (>2.5 m horizontal)."),
        TEXT("Tab menu overlay is open with the rune picker."),
        TEXT("Chain tray shows at least one queued rune."),
        TEXT("Caster accepts a cast on a real target/effect (CAST OK)."),
        TEXT("A heat experiment near copper raises it >=5 K above its start T (or reaches Liquid at 1358 K)."),
        TEXT("A cold experiment on the basin makes water Solid with ice% >= 50%."),
        TEXT("Real SLICE cut retires the log, creates >=2 tagged products and closes the mass ledger."),
        TEXT("A field cast (Gebo/Raidho) moves a field block >=25 cm from its pre-cast position."),
        TEXT("Player reaches the lake shore south of spawn."),
        TEXT("Journal slot is written successfully; F6 reloads journal only.")
    };
    ObjectiveHints = {
        TEXT("WASD move, mouse look, Space jump."),
        TEXT("Press Tab; click a socket then a rune cell; Tab closes."),
        TEXT("Press 1-5 socket runes or click chain cells."),
        TEXT("Aim at a sample or surface and press Q; Backspace clears a bad chain."),
        TEXT("Cast a heat rune on the copper or the slab beside it; compare start -> now T."),
        TEXT("Cast a cold rune directly on the basin; watch phase and ice%."),
        TEXT("Cast a cut rune at the log body; aim slightly above the ground."),
        TEXT("Use gravity or motion at the field court; watch the blocks move."),
        TEXT("Follow the LAKE SHORE sign south (-Y); hold Shift to sprint."),
        TEXT("Press F5. F6 reloads journal only; it does not roll the world back.")
    };
    ObjectivesDone.Init(false, ObjectiveTitles.Num());

    BuildStations();
    InstallHud();

    if (InPawn)
    {
        if (URuneLoadoutComponent* Loadout = InPawn->FindComponentByClass<URuneLoadoutComponent>())
        {
            Loadout->OnChainChanged.AddUniqueDynamic(this, &APlayableLabDirector::OnChainChanged);
        }
        if (URuneCasterComponent* Caster = InPawn->FindComponentByClass<URuneCasterComponent>())
        {
            Caster->OnCastFeedback.AddUniqueDynamic(this, &APlayableLabDirector::HandleCastFeedback);
            Caster->OnCastRequested.AddUniqueDynamic(this, &APlayableLabDirector::HandleCastRequested);
        }
    }

    LoadJournal();
    RefreshPanels();
    UE_LOG(LogTemp, Display, TEXT("R3_BUILD %s catalog=%s"), *TerraR3::Identity(), ANSI_TO_TCHAR(TerraWaterCatalog::Revision));
    UE_LOG(LogTemp, Display, TEXT("PLAYABLE TerraLab director ready at %s (objectives=%d)"),
        *OriginCm.ToString(), ObjectiveTitles.Num());
}

void APlayableLabDirector::LoadZoneHeights()
{
    const FString WorldDir = FPaths::ProjectDir() / TEXT("docs/data/world");
    FString Error;
    ZoneStorage.Reset();
    bHeightsLoaded = StTerrain::LoadZoneHeightCtx(WorldDir, ZoneStorage, HeightCtx, Error);
    if (!bHeightsLoaded)
    {
        UE_LOG(LogTemp, Warning, TEXT("PlayableLab: zone heights unavailable (%s); using spawn Z fallback"), *Error);
    }
}

float APlayableLabDirector::GroundZ(float X, float Y) const
{
    if (bHeightsLoaded)
    {
        return static_cast<float>(StTerrain::ZoneHeightM(HeightCtx, X * 0.01, Y * 0.01) * 100.0);
    }
    return static_cast<float>(OriginCm.Z) - 200.f;
}

AActor* APlayableLabDirector::SpawnSign(const FString& Text, float X, float Y, const FLinearColor& Color)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return nullptr;
    }
    const float Z = GroundZ(X, Y);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Actor = World->SpawnActor<AActor>(FVector(X, Y, Z), FRotator::ZeroRotator, Params);
    if (!Actor)
    {
        return nullptr;
    }
    USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("SignRoot"));
    Actor->SetRootComponent(Root);
    Root->RegisterComponent();
    Actor->SetActorLocation(FVector(X, Y, Z));

    UStaticMeshComponent* Post = NewObject<UStaticMeshComponent>(Actor, TEXT("SignPost"));
    Post->SetupAttachment(Root);
    Post->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
    Post->SetRelativeLocation(FVector(0.f, 0.f, 75.f));
    Post->SetRelativeScale3D(FVector(0.07f, 0.07f, 1.5f));
    Post->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Post->SetMobility(EComponentMobility::Movable);
    Post->RegisterComponent();

    UTextRenderComponent* Label = NewObject<UTextRenderComponent>(Actor, TEXT("SignLabel"));
    Label->SetupAttachment(Root);
    Label->SetRelativeLocation(FVector(0.f, 0.f, 190.f));
    Label->SetText(FText::FromString(Text));
    Label->SetWorldSize(12.f);
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetVerticalAlignment(EVRTA_TextCenter);
    Label->SetTextRenderColor(Color.ToFColor(true));
    const FVector ToSpawn = FVector(OriginCm.X - X, OriginCm.Y - Y, 0.f).GetSafeNormal();
    if (!ToSpawn.IsNearlyZero())
    {
        Label->SetRelativeRotation(ToSpawn.Rotation());
    }
    Label->RegisterComponent();
    Actor->Tags.Add(TEXT("PlayableSign"));
    return Actor;
}

void APlayableLabDirector::BindExchangeIds()
{
    auto Bind=[](AActor* Actor,FName Id)
    {
        if(IsValid(Actor))
            if(auto* State=Actor->FindComponentByClass<UMaterialStateComponent>())
                State->ExchangeBodyId=Id;
    };
    Bind(WaterSample.Get(),TEXT("Station0"));
    Bind(CopperSample.Get(),TEXT("Station1"));
    for(int32 I=0;I<FieldProps.Num();++I)
        Bind(FieldProps[I].Get(),FName(*FString::Printf(TEXT("Station%d"),I+2)));
    Bind(GroundPlate.Get(),TEXT("StationGround"));
    Bind(LabPool.Get(),TEXT("WgsBasin"));
    Bind(LogSample.Get(),TEXT("Log0"));
    Bind(YardDeck.Get(),TEXT("Timber0"));
    Bind(YardNorth.Get(),TEXT("Timber1"));
    Bind(YardSouth.Get(),TEXT("Timber2"));
}

void APlayableLabDirector::BuildStations()
{
    SpawnWaterSample();
    SpawnCopperStation();
    SpawnSliceLog();
    SpawnFieldProps();
    SpawnGroveAndLakeSigns();
    // Forest and yard are required sections of every common world generation.
    if (FTerraWorldFrame::Get(GetWorld()) || FParse::Param(FCommandLine::Get(), TEXT("TerraBuildYard"))) SpawnBuildYard();
    BindExchangeIds();

    // Welcome / controls sign next to the spawn platform.
    SpawnSign(TEXT("TERRALAB - BALANCE STUDIES\nWASD move | Mouse look | Space jump\nTab rune menu | 1-5 queue | Q cast\nF5 save journal+zone | F6 load journal only | R lab reset sample"),
        OriginCm.X + 150.f, OriginCm.Y + 190.f, PlayableWarm);
}

bool APlayableLabDirector::CreateLabPool()
{
    auto* World=GetWorld();
    auto* Frame=FTerraWorldFrame::Get(World);
    if(!Frame || !Frame->Links) return false;
    const auto& Layout=Frame->Links->LabRoute;
    // The local terrain supplies the datum. These immutable surfaces are
    // recreated once from the pinned plan, with no second harvestable stock.
    auto* Block=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    auto* Rock=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if(!Block || !Rock) return false;
    for(const auto& Land:Layout.Landforms)
    {
        const double Base=GroundZ(float(Land.Center.X),float(Land.Center.Y));
        const double Height=Land.Disc?Land.Size.X:Land.RiseCm+10.;
        const double Z=Land.Disc?Base:Base+Land.RiseCm+.5-Height*.5;
        auto* Surface=NewObject<UStaticMeshComponent>(this,NAME_None,RF_Transient);
        Surface->ComponentTags.Add(TEXT("WgsLandform"));
        Surface->SetStaticMesh(Land.Disc?Rock:Block);
        Surface->SetWorldLocation(FVector(Land.Center,Z));
        Surface->SetWorldScale3D(FVector(Land.Size,Height)*.01);
        Surface->SetMaterial(0,UMaterialVisualResolver::Get().GetVisualMaterial(
            Land.Material.IsNone()?FName(TEXT("Granite")):Land.Material));
        Surface->SetCollisionProfileName(TEXT("BlockAll"));
        Surface->SetGenerateOverlapEvents(false);
        Surface->RegisterComponent();
    }
    if(Layout.PoolRadiusCm<=0.) return !IsValid(LabPool);
    if(IsValid(LabPool)) return true;
    const auto XY=Layout.PoolCm;
    const FVector Position(XY,GroundZ(float(XY.X),float(XY.Y))+.5*Layout.DepthCm);
    auto* Shape=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if(!Shape || Position.ContainsNaN()) return false;
    FActorSpawnParameters Params;
    Params.Owner=this;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Pool=World->SpawnActor<AActor>(Position,FRotator::ZeroRotator,Params);
    if(!Pool) return false;
    auto* BasinMesh=NewObject<UStaticMeshComponent>(Pool,TEXT("WgsWaterBasin"));
    Pool->SetRootComponent(BasinMesh);
    BasinMesh->SetStaticMesh(Shape);
    BasinMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    BasinMesh->SetCollisionResponseToAllChannels(ECR_Overlap);
    BasinMesh->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    BasinMesh->SetWorldLocation(Position);
    BasinMesh->SetWorldScale3D(FVector(Layout.PoolRadiusCm*.02,Layout.PoolRadiusCm*.02,Layout.DepthCm*.01));
    BasinMesh->RegisterComponent();
    const double M3=UE_DOUBLE_PI*FMath::Square(Layout.PoolRadiusCm)*Layout.DepthCm*1.e-6;
    if(!UMaterialLabFixture::AttachBody(Pool,TEXT("Water"),true,false,false,M3,float(Layout.PoolK)))
    {
        Pool->Destroy();
        return false;
    }
    Pool->Tags.AddUnique(TEXT("WgsWater"));
    Pool->Tags.AddUnique(TEXT("RuneWorldThermalTarget"));
    Pool->Tags.AddUnique(TEXT("RuneCatalogBody"));
    if(auto* View=Pool->FindComponentByClass<UMaterialStatePresentationComponent>())
        View->EnableWaterCastReaction();
    LabPool=Pool;
    BindExchangeIds();
    Frame->Links->LabWaterBody=Pool;
    return true;
}

void APlayableLabDirector::SpawnWaterSample()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const float X = OriginCm.X - 260.f;
    const float Y = OriginCm.Y - 260.f;
    const FVector Loc(X, Y, GroundZ(X, Y) + 18.f);
    WaterAnchorCm = Loc;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* A = World->SpawnActor<AActor>(Loc, FRotator::ZeroRotator, Params);
    if (!A)
    {
        return;
    }
    UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(A, TEXT("WaterBasinMesh"));
    A->SetRootComponent(Mesh);
    Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Mesh->RegisterComponent();
    Mesh->SetWorldScale3D(FVector(3.0f, 3.0f, 0.36f));
    A->SetActorLocation(Loc);

    if (!UMaterialLabFixture::AttachBody(A, FName(TEXT("Water")), true, false, true))
    {
        A->Destroy();
        WaterSample = nullptr;
        return;
    }
    if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(A->GetRootComponent()))
    {
        Root->SetSimulatePhysics(false);
        Root->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Root->SetCollisionResponseToAllChannels(ECR_Overlap);
        Root->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    }
    A->Tags.Add(TEXT("PlayableSample"));
    A->Tags.Add(TEXT("PlayableWater"));
    A->Tags.Add(TEXT("RuneWorldThermalTarget"));
    A->Tags.Add(TEXT("RuneCatalogBody"));
    WaterSample = A;
    WaterBaselineT = 293.15f;
    if (const UMaterialStateComponent* State = A->FindComponentByClass<UMaterialStateComponent>())
    {
        WaterBaselineT = State->Profile.Temperature_K;
    }
    bWaterTouchedByExperiment = false;
    ThermalCycleState = EPlayableThermalCycle::Idle;
    bThermalCycleHeatCast = false;
    ThermalCycleFreezeT = 0.f;
    ThermalCycleThawT = 0.f;
    bPreCastWaterFrozen = false;
    PreCastWaterT = 0.f;
    UE_LOG(LogTemp, Display, TEXT("PLAYABLE water basin spawned at %s"), *Loc.ToString());
}

void APlayableLabDirector::SpawnCopperStation()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const float Px = OriginCm.X - 280.f;
    const float Py = OriginCm.Y + 220.f;
    const float Ground = GroundZ(Px, Py);

    if (!HeatPad)
    {
        FActorSpawnParameters PadParams;
        PadParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        HeatPad = World->SpawnActor<AMaterialLabHeatPad>(FVector(Px, Py, Ground + 2.f), FRotator::ZeroRotator, PadParams);
        if (HeatPad)
        {
            HeatPad->PadTemperatureK = 1450.f;
            HeatPad->HeatJPerSec = 0.f; // dormant until the player casts Fehu on it
            // The pad visual is authored at 20x20x3 m; scale it to a 160x160x4 cm slab.
            HeatPad->SetActorScale3D(FVector(0.08f, 0.08f, 0.0133f));
            if (UStaticMeshComponent* PadMesh = HeatPad->FindComponentByClass<UStaticMeshComponent>())
            {
                if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Basalt.MI_ST_Basalt")))
                {
                    PadMesh->SetMaterial(0, Mat);
                }
            }
            HeatPad->Tags.Add(TEXT("PlayableHeatPad"));
        }
    }

    // The existing heat pad is a non-colliding visual. Give its central
    // electrode a real Chaos contact surface and an independent heat capacity.
    if(FTerraWorldFrame::Get(World) && !IsValid(GroundPlate))
    {
        const FVector Center(Px,Py,Ground+2.5);
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if(auto* Plate=World->SpawnActor<AActor>(Center,FRotator::ZeroRotator,Spawn))
        {
            auto* Surface=NewObject<UStaticMeshComponent>(Plate,TEXT("GroundContact"));
            Plate->SetRootComponent(Surface);
            Surface->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            Surface->SetCollisionProfileName(TEXT("BlockAllDynamic"));
            Surface->RegisterComponent();
            Surface->SetWorldScale3D(FVector(.72,.72,.05));
            Plate->SetActorLocation(Center);
            if(Surface->GetStaticMesh() && UMaterialLabFixture::AttachBody(Plate,TEXT("Iron"),true))
            {
                Surface->SetSimulatePhysics(false);
                Surface->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
                Surface->SetNotifyRigidBodyCollision(true);
                Plate->Tags.Add(TEXT("TerraGroundElectrode"));
                Plate->Tags.Add(TEXT("Indestructible"));
                Plate->Tags.Add(TEXT("RuneCatalogBody"));
                GroundPlate=Plate;
            }
            else Plate->Destroy();
        }
    }

    const FVector Loc(Px, Py, Ground + (IsValid(GroundPlate)?20.5f:15.f));
    CopperAnchorCm = Loc;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* A = World->SpawnActor<AActor>(Loc, FRotator(0.f, 12.f, 0.f), Params);
    if (!A)
    {
        return;
    }
    UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(A, TEXT("CopperSampleMesh"));
    A->SetRootComponent(Mesh);
    Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Mesh->RegisterComponent();
    Mesh->SetWorldScale3D(FVector(0.30f, 0.30f, 0.30f));
    A->SetActorLocation(Loc);

    UMaterialLabFixture::AttachBody(A, FName(TEXT("Copper")), true);
    A->Tags.Add(TEXT("PlayableSample"));
    A->Tags.Add(TEXT("PlayableCopper"));
    if(IsValid(GroundPlate)) Mesh->SetNotifyRigidBodyCollision(true);
    A->Tags.Add(TEXT("RuneWorldThermalTarget"));
    A->Tags.Add(TEXT("RuneCatalogBody"));
    CopperSample = A;
    CopperBaselineT = 293.15f;
    if (const UMaterialStateComponent* State = A->FindComponentByClass<UMaterialStateComponent>())
    {
        CopperBaselineT = State->Profile.Temperature_K;
    }
    bCopperTouchedByExperiment = false;
    UE_LOG(LogTemp, Display, TEXT("PLAYABLE copper slab sample spawned at %s (pad=%s)"),
        *Loc.ToString(), HeatPad ? TEXT("ok") : TEXT("null"));
}

void APlayableLabDirector::SpawnSliceLog()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const FName WoodId = UMaterialLabFixture::FirstWoodId();
    UMaterialData* WoodData = UMaterialLabFixture::FindDataById(WoodId);
    if (!WoodData)
    {
        UE_LOG(LogTemp, Warning, TEXT("PLAYABLE slice log skipped: no wood catalog row"));
        return;
    }
    const float X = OriginCm.X + 130.f;
    const float Y = OriginCm.Y + 430.f;
    const float Ground = GroundZ(X, Y);
    const FVector Base(X - 105.f, Y, Ground + 26.f);
    LogAnchorCm = FVector(X, Y, Ground + 26.f);

    CompoundGeometry::FCompound Shape;
    auto& Part = Shape.Parts.AddDefaulted_GetRef();
    Part.MaterialId = WoodId;
    Part.Poly = CompoundGeometry::MakeFrustum(Base, FVector(1.f, 0.f, 0.f), 24.f, 21.f, 210.f, 12);
    if (!SliceGeometry::IsWatertight(Part.Poly))
    {
        UE_LOG(LogTemp, Warning, TEXT("PLAYABLE slice log skipped: frustum not watertight"));
        return;
    }
    double Volume = SliceGeometry::Volume(Part.Poly);
    if (Volume < 0.)
    {
        for (int32 I = 0; I < Part.Poly.I.Num(); I += 3)
        {
            Swap(Part.Poly.I[I + 1], Part.Poly.I[I + 2]);
        }
        Volume = -Volume;
    }
    if (Volume <= 0.)
    {
        return;
    }
    const FMaterialProfile WoodProf = WoodData->ToProfile();
    auto& Field = Shape.Fields.AddDefaulted_GetRef();
    Field.Origin = FBox(Part.Poly.V).GetCenter();
    Field.Axis = FVector::UpVector;
    Field.Family = FName(TEXT("Wood"));
    Field.ScaleCm = 10.f;
    auto& Entry = Field.Entries.AddDefaulted_GetRef();
    Entry.CatalogId = WoodId;
    Entry.Fraction = 1.f;
    Entry.Rho = WoodProf.Density_kgm3;
    Entry.Cp = WoodProf.HeatCapacity_JkgK;
    Entry.L = WoodProf.LatentHeatFusion_JPerKg;

    AActor* Body = MaterialLabSliceBody::SpawnCompoundPiece(World, Shape, 0.0);
    if (!Body)
    {
        UE_LOG(LogTemp, Warning, TEXT("PLAYABLE slice log spawn failed"));
        return;
    }
    const FVector Origin = Body->GetActorLocation();
    for (FVector& P : Part.Poly.V)
    {
        P -= Origin;
    }
    Field.Origin -= Origin;
    SliceRouter::RegisterCompound(Body, Shape);
    // The log is a lab sample resting on sloped terrain: modest damping keeps
    // it near its station (without damping it slowly rolled ~2 m downhill over
    // a 15-minute session and left the signpost/aim line). Cut pieces inherit
    // their own separate physics bodies and are not affected.
    if (UPrimitiveComponent* BodyRoot = Cast<UPrimitiveComponent>(Body->GetRootComponent()))
    {
        BodyRoot->SetLinearDamping(2.0f);
        BodyRoot->SetAngularDamping(6.0f);
    }
    Body->Tags.Remove(TEXT("MaterialLabSlicePiece"));
    Body->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
    Body->Tags.Add(TEXT("PlayableSample"));
    Body->Tags.Add(TEXT("PlayableSliceLog"));
    Body->Tags.Add(TEXT("RuneCatalogBody"));
    Body->Tags.Add(TEXT("RuneWorldThermalTarget"));
    Body->Tags.Add(TEXT("SliceConserveVolume"));
    LogSample = Body;
    bLogSliceLedgerValid = false;
    UE_LOG(LogTemp, Display, TEXT("PLAYABLE slice log spawned at %s wood=%s"), *LogAnchorCm.ToString(), *WoodId.ToString());
}

AActor* APlayableLabDirector::SpawnFieldPropAt(int32 Index)
{
    UWorld* World = GetWorld();
    if (!World || Index < 0 || Index >= 3)
    {
        return nullptr;
    }
    const FVector2D Offsets[3] = {
        FVector2D(270.f, -470.f),
        FVector2D(330.f, -520.f),
        FVector2D(200.f, -545.f)
    };
    const float X = OriginCm.X + Offsets[Index].X;
    const float Y = OriginCm.Y + Offsets[Index].Y;
    const FVector Loc(X, Y, GroundZ(X, Y) + 16.f);
    MaterialLab::FMaterialLabFixtureDesc Desc;
    Desc.MaterialId = UMaterialLabFixture::FirstWoodId();
    Desc.Shape = MaterialLab::EFixtureShape::Cube;
    Desc.SizeCm = 28.f;
    Desc.Location = Loc;
    Desc.Seed = 100 + Index;
    AActor* A = UMaterialLabFixture::SpawnBody(World, Desc);
    if (A)
    {
        A->SetActorLocation(Loc);
        A->Tags.Add(TEXT("PlayableSample"));
        A->Tags.Add(TEXT("PlayableFieldProp"));
        A->Tags.Add(FName(*FString::Printf(TEXT("PlayableField%d"), Index)));
        A->Tags.Add(TEXT("RuneWorldThermalTarget"));
        A->Tags.Add(TEXT("RuneCatalogBody"));
    }
    return A;
}

void APlayableLabDirector::SpawnFieldProps()
{
    FieldProps.Reset();
    FieldPropAnchors.Reset();
    const FVector2D Offsets[3] = {
        FVector2D(270.f, -470.f),
        FVector2D(330.f, -520.f),
        FVector2D(200.f, -545.f)
    };
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const float X = OriginCm.X + Offsets[Index].X;
        const float Y = OriginCm.Y + Offsets[Index].Y;
        FieldPropAnchors.Add(FVector(X, Y, GroundZ(X, Y) + 16.f));
        FieldProps.Add(SpawnFieldPropAt(Index));
    }
    UE_LOG(LogTemp, Display, TEXT("PLAYABLE field props spawned: %d"), FieldProps.Num());
}

void APlayableLabDirector::SpawnGroveAndLakeSigns()
{
    SpawnSign(TEXT("WATER BASIN\nCast Isa (slot 2) to freeze it\nWatch phase and solid % on the left"),
        OriginCm.X - 70.f, OriginCm.Y - 300.f, PlayableCool);
    SpawnSign(TEXT("THERMAL SLAB\nCast Fehu (slot 1) on the copper\nor the slab to heat it\nCopper melts at 1358 K"),
        OriginCm.X - 70.f, OriginCm.Y + 270.f, PlayableWarm);
    SpawnSign(TEXT("SLICE LOG\nCast Claw (slot 4)\nto cut the wooden log\nHalves can be cut again"),
        OriginCm.X + 130.f, OriginCm.Y + 345.f, FLinearColor(0.95f, 0.82f, 0.62f, 1.f));
    SpawnSign(TEXT("FIELD COURT\nGebo (slot 5): gravity well\nRaidho (slot 3): push\nFehu / Isa: heat / cold aura"),
        OriginCm.X + 125.f, OriginCm.Y - 440.f, FLinearColor(0.78f, 0.85f, 1.f, 1.f));
    SpawnSign(TEXT("GROVE SAMPLES ->\nCopper, Granite, Basalt, Acacia\nCast Claw to slice, Fehu / Isa to heat / cool"),
        OriginCm.X + 240.f, OriginCm.Y + 20.f, FLinearColor(0.86f, 0.92f, 0.72f, 1.f));
    SpawnSign(TEXT("LAKE SHORE\nAbout 190 m south (-Y)\nIsa / Fehu work on the lake water"),
        OriginCm.X + 110.f, OriginCm.Y - 950.f, PlayableCool);
}

void APlayableLabDirector::InstallHud()
{
    if (bHudInstalled || !GetWorld())
    {
        return;
    }
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || !PC->IsLocalController())
    {
        return;
    }
    Hud = CreateWidget<UPlayableLabHud>(PC, UPlayableLabHud::StaticClass());
    if (Hud)
    {
        Hud->AddToViewport(10);
        bHudInstalled = true;
    }
}

static USaveGame* TerraReadGuide(UWorld* World)
{
    if (auto* Frame=FTerraWorldFrame::Get(World)) return Frame->Read(FTerraWorldFrame::Journal);
    return UGameplayStatics::LoadGameFromSlot(UPlayableLabJournalSave::SlotName(),0);
}

void APlayableLabDirector::LoadJournal()
{
    if (UPlayableLabJournalSave* Save = Cast<UPlayableLabJournalSave>(
        TerraReadGuide(GetWorld())))
    {
        bSuppressCompleteLog = true;
        for (const int32 Step : Save->CompletedSteps)
        {
            if (ObjectivesDone.IsValidIndex(Step))
            {
                ObjectivesDone[Step] = true;
            }
        }
        bSuppressCompleteLog = false;
        Journal = Save->JournalLines;
        PlaySeconds = FMath::Max(PlaySeconds, Save->PlaySeconds);
        AppendJournal(FString::Printf(TEXT("Journal loaded: %d/%d objectives, %d log lines"),
            GetCompletedObjectiveCount(), ObjectiveTitles.Num(), Journal.Num()));
        SetFeedback(FTerraWorldFrame::Get(GetWorld()) ? TEXT("Журнал загружен из снимка мира.") :
            TEXT("Saved journal HISTORY loaded (guide marks + log only). Live world bodies are FRESH for this session; marks do not prove restored matter."), PlayableGood);
    }
    else
    {
        SetFeedback(TEXT("Welcome to TerraLab. Follow the guide on the left; try casting Fehu, Isa, Claw, Raidho or Gebo."),
            FLinearColor(0.94f, 0.96f, 1.f, 1.f));
    }
}

bool APlayableLabDirector::FrameScene(UTerraSystemsSave& S,bool Loading)
{
    auto* W=GetWorld();
    TActorIterator<AStTerrainLakeVolume> Lake(W);
    auto* Player=W->GetFirstPlayerController();
    APawn* Pawn=Player?Player->GetPawn():nullptr;
    if(!Lake || !Pawn || !HeatPad || FieldProps.Num()!=3 || HeldWood.IsValid()) return false;
    auto* Effects=Pawn->FindComponentByClass<UStatusEffectComponent>();
    if(!Effects || (!Loading && !Effects->FramePlayer(S,false))) return false;
    auto* Calendar=W->GetSubsystem<UGameTimeSubsystem>();
    if(!Calendar || !(Loading?UGameTimeSubsystem::ValidCalendar(S):Calendar->CaptureCalendar(S))) return false;
    auto* Frame=FTerraWorldFrame::Get(W);
    if(!Frame || !Frame->Links) return false;
    if(!RegionTerrain.IsValid())
    {
        TActorIterator<AStTerrainWorld> Site(W);
        if(!Site) return false;
        RegionTerrain=*Site;
    }
    if(Loading)
    {
        if(!Frame->Links->RestoreRegions(S,RegionTerrain.Get()))
            { UE_LOG(LogTemp,Error,TEXT("WORLD restore rejected region snapshot")); return false; }
    }
    else Frame->Links->SaveRegions(S);
    if(Loading)
    {
        if(S.Wells.Num()>256) return false;
        for(const auto& Well:S.Wells) if(!Well.Valid()) return false;
        for(TActorIterator<AGravityWellActor> It(W);It;++It) return false;
    }
    else
    {
        S.Wells.Reset();
        for(TActorIterator<AGravityWellActor> It(W);It;++It)
            if(S.Wells.Num()>=256 || !It->CaptureWell(S.Wells.AddDefaulted_GetRef())) return false;
    }
    AActor* Samples[]={WaterSample.Get(),CopperSample.Get(),FieldProps[0].Get(),FieldProps[1].Get(),FieldProps[2].Get()};
    if(Loading && (S.Samples.Num()!=5 || S.PlayerCm.ContainsNaN() || S.View.ContainsNaN() ||
        !FMath::IsFinite(S.HeatJPerSec) || S.HeatJPerSec<0 || S.LogPieces.Num()>512)) return false;
    for(int32 I=0;I<5;++I)
    {
        const FName Key(*FString::Printf(TEXT("Station%d"),I));
        if(!IsValid(Samples[I]) || Samples[I]->IsHidden()) return false;
        if(!Loading)
        {
            auto& R=S.Samples.AddDefaulted_GetRef();
            if(!ZoneBodyPersistence::SnapshotBody(Samples[I],Key,R,true) || !ZoneBodyRestore::Validate(R)) return false;
        }
        else if(S.Samples[I].BodyId!=Key || !ZoneBodyRestore::ApplyStation(Samples[I],S.Samples[I])) return false;
    }
    const auto& Route=Frame->Links->LabRoute;
    if(!Loading)
    {
        S.LabSceneVersion=1;
        S.LabPoolCarryJ=LabPoolCarryJ;
        S.LabPoolContacts=PendingPoolContacts;
        for(const auto& Pair:PoolContacts)
        {
            const auto* Body=Pair.Key.Get();
            if(!IsValid(Body) || Body->IsHidden()) continue;
            const auto Id=ZoneBodyPersistence::ExchangeId(Body);
            if(Id.IsNone()) continue;
            if(S.LabPoolContacts.Contains(Id)) return false;
            S.LabPoolContacts.Add(Id,Pair.Value);
        }
    }
    if(!FMath::IsFinite(S.LabPoolCarryJ)) return false;
    for(const auto& Pair:S.LabPoolContacts)
        if(Pair.Key.IsNone() || Pair.Value.X<0. || Pair.Value.ContainsNaN()) return false;
    if(!IsValid(LabPool) && (!S.LabPoolContacts.IsEmpty() || S.LabPoolCarryJ!=0.)) return false;
    if(Loading)
    {
        LabPoolCarryJ=S.LabPoolCarryJ;
        PendingPoolContacts=S.LabPoolContacts;
    }
    if(S.LabSceneVersion<0 || S.LabSceneVersion>1) return false;
    if(Route.PoolRadiusCm>0.)
    {
        if(!IsValid(LabPool)) return false;
        const FName PoolId(TEXT("WgsBasin"));
        if(!Loading)
        {
            if(!ZoneBodyPersistence::SnapshotBody(LabPool,PoolId,S.LabPool,true) ||
                !ZoneBodyRestore::Validate(S.LabPool)) return false;
        }
        else if(S.LabSceneVersion==1)
        {
            const auto* Water=LabPool->FindComponentByClass<UMaterialStateComponent>();
            if(!Water || S.LabPool.BodyId!=PoolId || S.LabPool.MaterialId!=TEXT("Water") ||
                S.LabPool.MassKg!=Water->GetMassKg() ||
                !S.LabPool.WorldXf.GetLocation().Equals(LabPool->GetActorLocation(),.1) ||
                !ZoneBodyRestore::ApplyStation(LabPool,S.LabPool)) return false;
        }
        else if(!S.LabPool.BodyId.IsNone()) return false;
    }
    else if(!S.LabPool.BodyId.IsNone()) return false;
    if(!IsValid(GroundPlate)) return false;
    const FName ElectrodeId(TEXT("StationGround"));
    if(!Loading)
    {
        if(!ZoneBodyPersistence::SnapshotBody(GroundPlate,ElectrodeId,S.GroundPlate,true) ||
           !ZoneBodyRestore::Validate(S.GroundPlate)) return false;
    }
    else if(!S.GroundPlate.BodyId.IsNone())
    {
        if(S.GroundPlate.BodyId!=ElectrodeId || S.GroundPlate.MaterialId!=TEXT("Iron") ||
            !S.GroundPlate.WorldXf.Equals(GroundPlate->GetActorTransform(),.01) ||
            !ZoneBodyRestore::ApplyStation(GroundPlate,S.GroundPlate)) return false;
    }
    else
    {
        // Legacy worlds had no electrode. Lift only a sample intersecting the
        // new top face, retaining its velocity and horizontal placement.
        const FBox Pad=GroundPlate->GetComponentsBoundingBox(true);
        const FBox Cu=CopperSample->GetComponentsBoundingBox(true);
        if(Pad.Intersect(Cu) && Cu.Min.Z<Pad.Max.Z && Cu.GetCenter().Z>Pad.GetCenter().Z)
            CopperSample->AddActorWorldOffset(FVector(0.,0.,Pad.Max.Z-Cu.Min.Z+.1),false,nullptr,ETeleportType::TeleportPhysics);
    }
    if(!Lake->FrameLake(S,Loading))
        { UE_LOG(LogTemp,Error,TEXT("WORLD lake snapshot rejected loading=%d"),Loading); return false; }
    if(!Loading)
    {
        S.PlayerCm=Pawn->GetActorLocation();
        S.View=Player->GetControlRotation();
        S.HeatJPerSec=HeatPad->HeatJPerSec;
        auto Record=[&S](AActor* A,EZoneBodyRole PieceRole)
        {
            if(S.LogPieces.Num()>=512) return false;
            // The order of actor enumeration changes after recuts and reloads.
            const FName Key=ZoneBodyPersistence::ExchangeId(A);
            if(Key.IsNone()) return false;
            auto& R=S.LogPieces.AddDefaulted_GetRef();
            if(!ZoneBodyPersistence::SnapshotBody(A,Key,R)) return false;
            R.Role=PieceRole;
            return ZoneBodyRestore::Validate(R);
        };
        if(IsValid(LogSample) && !LogSample->IsHidden())
            return Record(LogSample,EZoneBodyRole::Source);
        CollectLogLineage();
        for(AActor* A:LogLineagePieces)
            if(IsValid(A) && !A->IsHidden() && !Record(A,A->ActorHasTag(TEXT("SliceKerfChip"))?
                EZoneBodyRole::Chip:EZoneBodyRole::Side)) return false;
        return true;
    }
    if(S.LogPieces.Num()==1 && S.LogPieces[0].Role==EZoneBodyRole::Source)
    {
        if(!ZoneBodyRestore::ApplyStation(LogSample,S.LogPieces[0])) return false;
    }
    else
    {
        TArray<AActor*> Spawned;
        for(const auto& R:S.LogPieces)
        {
            auto* A=ZoneBodyRestore::SpawnLogPiece(W,R);
            if(!A)
            {
                for(AActor* B:Spawned) B->Destroy();
                return false;
            }
            A->Tags.AddUnique(TEXT("PlayableLogPiece"));
            Spawned.Add(A);
        }
        PlayableRetireActor(LogSample);
        LogSample=nullptr;
        for(AActor* A:Spawned) LogLineagePieces.Add(A);
    }
    TArray<AGravityWellActor*> SpawnedWells;
    for(const auto& Well:S.Wells)
    {
        auto* A=AGravityWellActor::SpawnWell(W,Well.CenterCm,Well.RadiusCm,Well.BaseMu,Well.LifeS,Well.Effect,Well.Kind);
        if(!A)
        {
            for(auto* Previous:SpawnedWells) Previous->Destroy();
            return false;
        }
        SpawnedWells.Add(A);
    }
    HeatPad->HeatJPerSec=S.HeatJPerSec;
    if(!Pawn->TeleportTo(S.PlayerCm,FRotator(0,S.View.Yaw,0),false,false))
        { UE_LOG(LogTemp,Warning,TEXT("WORLD player spawn obstructed, kept safe spawn")); }
    else Player->SetControlRotation(S.View);
    if(!Calendar->RestoreCalendar(S) || !Effects->FramePlayer(S,true)) return false;
    if(!S.SoilChanges.IsEmpty())
    {
        const auto* Registry=W->GetSubsystem<UMaterialContactReactions>();
        if(!Registry) return false;
        for(const auto& Material:Registry->Materials()) Frame->Links->RestoreSoil(Material.Get());
    }
    return true;
}

bool APlayableLabDirector::SaveJournalForPlayer()
{
    return SaveJournal();
}

bool APlayableLabDirector::LoadJournalForPlayer()
{
    return LoadJournalFromSlot();
}

bool APlayableLabDirector::RequestWorldSnapshot()
{
    return SaveJournal(true);
}

bool APlayableLabDirector::SaveJournal(bool bBackground)
{
    const double CaptureStarted=FPlatformTime::Seconds();
    UPlayableLabJournalSave* Save = NewObject<UPlayableLabJournalSave>(this);
    if (!Save)
    {
        SetFeedback(TEXT("SAVE FAILED: could not create save object"), PlayableWarn);
        return false;
    }
    Save->SchemaVersion = 1;
    Save->PlaySeconds = PlaySeconds;
    Save->JournalLines = Journal;
    for (int32 Index = 0; Index < ObjectivesDone.Num(); ++Index)
    {
        // Step 9 ("Save your progress") is being completed by this very save;
        // write it into the snapshot so a reload keeps it checked.
        if (ObjectivesDone[Index] || Index == 9)
        {
            Save->CompletedSteps.Add(Index);
        }
    }
    if (auto* Frame=FTerraWorldFrame::Get(GetWorld()))
    {
        auto* Zones=GetWorld()->GetSubsystem<UZoneStateSubsystem>();
        const FName Id=Zones->ResolveZoneId();
        TActorIterator<AStTerrainWorld> Terrain(GetWorld());
        bool Ok=false;
        if(Frame->Saving())
        {
            SetFeedback(TEXT("Предыдущая запись мира ещё не завершена."),PlayableWarn);
            return false;
        }
        if (Terrain && Frame->bReadyForSave && Zones->IsSnapshotApplied(Id) && Frame->Begin())
        {
            double Mark=CaptureStarted;
            auto Measured=[&](const TCHAR* Label,bool Done)
            {
                const double Now=FPlatformTime::Seconds();
                UE_LOG(LogTemp,Display,TEXT("CE1_STAGE %s %.3f"),Label,(Now-Mark)*1000.);
                Mark=Now;
                return Done;
            };
            Ok=Measured(TEXT("journal"),Frame->Put(FTerraWorldFrame::Journal,Save)) &&
                Measured(TEXT("forest"),Terrain->SaveForest()) && Measured(TEXT("yard"),SaveYard()) &&
                Measured(TEXT("zone"),Zones->SaveZone(Id));
            auto* Systems=NewObject<UTerraSystemsSave>(this);
            if(!Ok) { UE_LOG(LogTemp,Warning,TEXT("WORLD_SAVE failed zone/forest/yard/journal")); }
            else if(!(Ok=Measured(TEXT("scene"),FrameScene(*Systems,false)))) { UE_LOG(LogTemp,Warning,TEXT("WORLD_SAVE failed scene")); }
            else if(!(Ok=Measured(TEXT("seal"),FTerraSystemLinks::Seal(GetWorld(),*Systems,bBackground)))) { UE_LOG(LogTemp,Warning,TEXT("WORLD_SAVE failed systems")); }
            else Ok=bBackground ? Frame->Saving() : Frame->Commit();
            if (!Ok) Frame->Cancel();
            UE_LOG(LogTemp,Display,TEXT("CE1_CAPTURE async=%d accepted=%d game_ms=%.3f"),bBackground,Ok,
                (FPlatformTime::Seconds()-CaptureStarted)*1000.);
        }
        if (Ok && bBackground)
        {
            SetFeedback(TEXT("Идёт запись снимка мира…"),PlayableGood);
        }
        else if (Ok)
        {
            Zones->WorldFrameCommitted(Id);
            CompleteObjective(9);
            SetFeedback(FString::Printf(TEXT("Мир сохранён. Версия %lld. Зона, лес, настил и журнал."),Frame->Revision()),PlayableGood);
        }
        else SetFeedback(TEXT("Мир не сохранён. Проверьте зону и целостность настила."),PlayableWarn);
        RefreshPanels();
        return Ok;
    }
    const bool bSaved = UGameplayStatics::SaveGameToSlot(Save, UPlayableLabJournalSave::SlotName(), 0);
    bool bZoneIdResolved = false;
    bool bZoneSaved = false;
    if (UWorld* World = GetWorld())
    {
        if (UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>())
        {
            const FName ZoneId = Zones->ResolveZoneId();
            if (!ZoneId.IsNone())
            {
                bZoneIdResolved = true;
                bZoneSaved = Zones->SaveZone(ZoneId);
            }
        }
    }
    if (bSaved && bZoneSaved)
    {
        CompleteObjective(9);
        AppendJournal(TEXT("JOURNAL SAVED; existing zone slot TT5_Copper WRITTEN. Playable samples session-only; no world rollback."));
        SetFeedback(TEXT("SAVED: journal written + existing zone slot written (TT5_Copper only). Playable samples session-only; world NOT rolled back. F6 reloads journal only."), PlayableGood);
    }
    else if (bSaved)
    {
        CompleteObjective(9);
        const TCHAR* ZoneStateText = bZoneIdResolved
            ? TEXT("SaveZone returned false (no live TT5_Copper snapshot or write refused)")
            : TEXT("no zone id for this world");
        AppendJournal(FString::Printf(TEXT("JOURNAL SAVED; existing zone slot NOT WRITTEN (%s). Playable samples session-only."), ZoneStateText));
        SetFeedback(FString::Printf(TEXT("PARTIAL SAVE: journal WRITTEN, but existing zone slot NOT written (%s). TT5_Copper state was NOT saved; world NOT rolled back."), ZoneStateText), PlayableWarn);
    }
    else
    {
        AppendJournal(FString::Printf(TEXT("JOURNAL SAVE FAILED (SaveGameToSlot false); existing zone slot %s"),
            bZoneSaved ? TEXT("was written separately") : TEXT("not written")));
        SetFeedback(FString::Printf(TEXT("SAVE FAILED: journal slot NOT written. Existing zone slot: %s. World NOT rolled back."),
            bZoneSaved ? TEXT("written separately") : TEXT("not written")), PlayableWarn);
    }
    RefreshPanels();
    return bSaved;
}

void APlayableLabDirector::ToggleLabPause()
{
    if(GetNetMode()!=NM_Standalone) return;
    bCE1Step=false;
    UGameplayStatics::SetGamePaused(GetWorld(),!UGameplayStatics::IsGamePaused(GetWorld()));
    RefreshPanels();
}

void APlayableLabDirector::StepLabFrame()
{
    if(GetNetMode()!=NM_Standalone || !UGameplayStatics::IsGamePaused(GetWorld())) return;
    if(UGameplayStatics::SetGamePaused(GetWorld(),false))
    {
        bCE1Step=true;
        CE1StepFrame=GFrameCounter;
    }
}

void APlayableLabDirector::ToggleLabMetrics()
{
    bCE1Metrics=!bCE1Metrics;
    RefreshPanels();
}

void APlayableLabDirector::CycleLabIndex()
{
    if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("Terra.ARS.CellCollect")))
        C->Set(C->GetInt()>=2 ? -1 : C->GetInt()+1,ECVF_SetByConsole);
    bCE1Metrics=true;
    RefreshPanels();
}

void APlayableLabDirector::CycleLabDebt()
{
    if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("Terra.Water.DebtBudget")))
        C->Set(C->GetInt()>=1 ? -1 : C->GetInt()+1,ECVF_SetByConsole);
    bCE1Metrics=true;
    RefreshPanels();
}

void APlayableLabDirector::ReloadLabWorld()
{
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(!Frame || !Frame->CanSimulate() || Frame->Saving() || Frame->Revision()<1 || GetNetMode()!=NM_Standalone)
    {
        SetFeedback(TEXT("Нужен готовый снимок мира. Дождитесь завершения записи F5."),PlayableWarn);
        return;
    }
    const double Now=FPlatformTime::Seconds();
    if(Now>CE1ConfirmUntil || CE1RestoreRevision!=Frame->Revision())
    {
        CE1ConfirmUntil=Now+4.;
        CE1RestoreRevision=Frame->Revision();
        SetFeedback(FString::Printf(TEXT("Вернуть мир к версии %lld? Потеряются несохранённые изменения. Повторите Insert за 4 с."),CE1RestoreRevision),PlayableWarn);
        RefreshPanels();
        return;
    }
    FTerraWorldFrame Disk;
    CE1ConfirmUntil=0.;
    if(!Disk.Open(FPaths::ProjectSavedDir()/TEXT("SaveGames/TerraLab_World_v2")) || Disk.Revision()!=CE1RestoreRevision)
    {
        SetFeedback(TEXT("Снимок изменился или повреждён. Возврат отменён."),PlayableWarn);
        return;
    }
    UGameplayStatics::OpenLevel(GetWorld(),FName(TEXT("/Game/SangiusTerra/L_TerraLab")));
}

void APlayableLabDirector::OnSavePressed()
{
    SaveJournal(FParse::Param(FCommandLine::Get(),TEXT("TerraAsyncSave")));
}

bool APlayableLabDirector::LoadJournalFromSlot()
{
    if(const auto* Frame=FTerraWorldFrame::Get(GetWorld()); Frame && Frame->Saving())
    {
        SetFeedback(TEXT("Дождитесь завершения записи мира."),PlayableWarn);
        return false;
    }
    UPlayableLabJournalSave* Save = Cast<UPlayableLabJournalSave>(
        TerraReadGuide(GetWorld()));
    if (!Save)
    {
        SetFeedback(TEXT("No saved journal found. Press F5 to save. (F6 only reloads the journal, never world bodies.)"), PlayableWarn);
        RefreshPanels();
        return false;
    }
    // F6 loads the saved journal/guide snapshot: clear current marks first so
    // the loaded state is the saved one. State-derived objectives are re-checked
    // on the next poll against the (unchanged) world.
    ObjectivesDone.Init(false, ObjectivesDone.Num());
    bSuppressCompleteLog = true;
    for (const int32 Step : Save->CompletedSteps)
    {
        if (ObjectivesDone.IsValidIndex(Step))
        {
            ObjectivesDone[Step] = true;
        }
    }
    bSuppressCompleteLog = false;
    Journal = Save->JournalLines;
    AppendJournal(TEXT("Journal/guide HISTORY reloaded from save slot (F6); current live world bodies unchanged and NOT rolled back"));
    SetFeedback(TEXT("Journal HISTORY loaded from save slot. Guide marks are historical only; live world bodies were NOT rolled back."), PlayableGood);
    RefreshPanels();
    return true;
}

void APlayableLabDirector::OnLoadPressed()
{
    LoadJournalFromSlot();
}

void APlayableLabDirector::ActivateHeatPad()
{
    if (!HeatPad)
    {
        return;
    }
    if (HeatPad->HeatJPerSec > 0.f)
    {
        return;
    }
    HeatPad->PadTemperatureK = 1450.f;
    HeatPad->HeatJPerSec = 1.2e7f;
    if (CopperSample)
    {
        HeatPad->AddBody(CopperSample);
    }
    AppendJournal(TEXT("Heat slab ignited by Fehu (1450 K, persistent heating of the copper sample)"));
    SetFeedback(TEXT("Heat slab ACTIVE: the copper sample is being heated toward melting."), PlayableWarm);
}

FVector APlayableLabDirector::StationAnchor(int32 StationIndex) const
{
    switch (StationIndex)
    {
    case 0: return WaterAnchorCm;
    case 1: return CopperAnchorCm;
    case 2: return LogAnchorCm;
    default:
        return FieldPropAnchors.IsValidIndex(StationIndex - 3)
            ? FieldPropAnchors[StationIndex - 3] : FVector::ZeroVector;
    }
}

void APlayableLabDirector::CollectLogLineage()
{
    // Transfer marks descendants at spawn, including impacts outside the cast callback.
    UWorld* World=GetWorld();
    if(!World) return;
    LogLineagePieces.Reset();
    for(TActorIterator<AActor> It(World); It; ++It)
        if(IsValid(*It) && It->ActorHasTag(TEXT("PlayableLogPiece")))
            LogLineagePieces.Add(*It);
}

int32 APlayableLabDirector::DestroyLogLineage()
{
    CollectLogLineage();
    int32 Removed = 0;
    for (AActor* Piece : LogLineagePieces)
    {
        if (IsValid(Piece))
        {
            PlayableRetireActor(Piece);
            ++Removed;
        }
    }
    LogLineagePieces.Reset();
    return Removed;
}

void APlayableLabDirector::RespawnStation(int32 StationIndex)
{
    if (!GetWorld() || StationIndex < 0 || StationIndex > 5)
    {
        return;
    }
    FString Label;
    bool bFieldActive = false;
    for (TActorIterator<AGravityWellActor> It(GetWorld()); It; ++It)
    {
        if (IsValid(*It))
        {
            bFieldActive = true;
            break;
        }
    }

    if (StationIndex == 0)
    {
        if (IsValid(WaterSample))
        {
            PlayableRetireActor(WaterSample);
        }
        WaterSample = nullptr;
        SpawnWaterSample();
        Label = TEXT("Water basin recreated at station (previous body removed)");
    }
    else if (StationIndex == 1)
    {
        if (HeatPad)
        {
            HeatPad->HeatJPerSec = 0.f;
        }
        if (IsValid(CopperSample))
        {
            PlayableRetireActor(CopperSample);
        }
        CopperSample = nullptr;
        SpawnCopperStation();
        Label = TEXT("Copper sample recreated at station (heat slab dormant again)");
    }
    else if (StationIndex == 2)
    {
        const int32 PiecesRemoved = DestroyLogLineage();
        if(auto* LogFrame=FTerraWorldFrame::Get(GetWorld()); LogFrame && LogFrame->Links)
            LogFrame->Links->WoodFines.RemoveAll([](const FZoneBodyRecord& Row)
                { return Row.ParentId==TEXT("Log"); });
        const bool bHadSource = IsValid(LogSample);
        if (bHadSource)
        {
            PlayableRetireActor(LogSample);
        }
        LogSample = nullptr;
        SpawnSliceLog();
        Label = FString::Printf(TEXT("Wood log recreated at station (%d cut pieces/chips removed, source %s)"),
            PiecesRemoved, bHadSource ? TEXT("removed") : TEXT("was missing"));
    }
    else
    {
        const int32 Index = StationIndex - 3;
        if (!FieldPropAnchors.IsValidIndex(Index))
        {
            SetFeedback(TEXT("LAB RESET refused: field station not initialized."), PlayableWarn);
            RefreshPanels();
            return;
        }
        if (FieldProps.IsValidIndex(Index) && IsValid(FieldProps[Index]))
        {
            PlayableRetireActor(FieldProps[Index]);
        }
        if (!FieldProps.IsValidIndex(Index))
        {
            FieldProps.SetNum(Index + 1);
        }
        FieldProps[Index] = SpawnFieldPropAt(Index);
        bFieldCastCandidate = false;
        FieldCastBaseline.Reset();
        Label = FString::Printf(TEXT("Field block %d recreated at its anchor"), Index + 1);
    }

    BindExchangeIds();
    FString FieldNote;
    if (bFieldActive)
    {
        FieldNote = TEXT(" Active gravity field present: the recreated sample may still be affected by physics.");
    }
    AppendJournal(FString::Printf(TEXT("LAB RESET (service, non-conservative matter recreation): %s.%s Guide/journal history kept."),
        *Label, *FieldNote));
    SetFeedback(FString::Printf(TEXT("LAB RESET (service, not a physics rollback): %s.%s Guide/journal history kept."),
        *Label, *FieldNote), FieldNote.IsEmpty() ? PlayableGood : PlayableWarm);
    RefreshPanels();
}

void APlayableLabDirector::RespawnSample(AActor* Sample)
{
    if (!IsValid(Sample))
    {
        return;
    }
    int32 Station = -1;
    if (Sample == WaterSample || Sample->ActorHasTag(TEXT("PlayableWater")))
    {
        Station = 0;
    }
    else if (Sample == CopperSample || Sample->ActorHasTag(TEXT("PlayableCopper")))
    {
        Station = 1;
    }
    else if (Sample == LogSample || Sample->ActorHasTag(TEXT("PlayableSliceLog")) || Sample->ActorHasTag(TEXT("PlayableLogPiece")))
    {
        Station = 2;
    }
    else if (Sample->ActorHasTag(TEXT("PlayableFieldProp")))
    {
        for (int32 Index = 0; Index < FieldProps.Num(); ++Index)
        {
            if (FieldProps[Index] == Sample)
            {
                Station = 3 + Index;
                break;
            }
        }
    }
    if (Station >= 0)
    {
        RespawnStation(Station);
    }
}

void APlayableLabDirector::OnResetSamplePressed()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    APawn* Pawn = BoundPawn.Get();
    APlayerController* PC = World->GetFirstPlayerController();
    int32 Station = -1;
    if (PC && Pawn)
    {
        FVector CamLoc;
        FRotator CamRot;
        PC->GetPlayerViewPoint(CamLoc, CamRot);
        FHitResult Hit;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(PlayableReset), false, Pawn);
        if (World->SweepSingleByChannel(Hit, CamLoc, CamLoc + CamRot.Vector() * 1500.f,
            FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(45.f), Params)
            && Hit.GetActor())
        {
            AActor* Aimed = Hit.GetActor();
            if (Aimed->ActorHasTag(TEXT("PlayableWater")))
            {
                Station = 0;
            }
            else if (Aimed->ActorHasTag(TEXT("PlayableCopper")))
            {
                Station = 1;
            }
            else if (Aimed->ActorHasTag(TEXT("PlayableSliceLog")) || Aimed->ActorHasTag(TEXT("PlayableLogPiece")))
            {
                Station = 2;
            }
            else if (Aimed->ActorHasTag(TEXT("PlayableFieldProp")))
            {
                for (int32 Index = 0; Index < FieldProps.Num(); ++Index)
                {
                    if (FieldProps[Index] == Aimed)
                    {
                        Station = 3 + Index;
                        break;
                    }
                }
            }
        }
        if (Station < 0)
        {
            // Select by STATION ANCHOR (not current actor location) so a sample
            // flung away by a gravity well, cut, or externally missing can be reset.
            const FVector PawnLoc = Pawn->GetActorLocation();
            float BestSq = FMath::Square(900.f);
            for (int32 Candidate = 0; Candidate < 6; ++Candidate)
            {
                if (Candidate >= 3 && !FieldPropAnchors.IsValidIndex(Candidate - 3))
                {
                    continue;
                }
                const FVector Anchor = StationAnchor(Candidate);
                const float DistSq = FVector::DistSquared(Anchor, PawnLoc);
                if (DistSq < BestSq)
                {
                    BestSq = DistSq;
                    Station = Candidate;
                }
            }
        }
    }
    if (Station < 0)
    {
        SetFeedback(TEXT("R LAB RESET: aim at a lab sample or stand within 9 m of a station (service reset, not a physics rollback)."), PlayableWarn);
        RefreshPanels();
        return;
    }
    RespawnStation(Station);
}

void APlayableLabDirector::OnChainChanged()
{
    if (APawn* Pawn = BoundPawn.Get())
    {
        if (URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>())
        {
            if (Loadout->GetPendingChain().Num() > 0)
            {
                CompleteObjective(2);
                RefreshPanels();
            }
        }
    }
}

void APlayableLabDirector::HandleCastRequested()
{
    PreCastFieldPositions.Reset();
    bPreCastWaterFrozen = false;
    PreCastWaterT = 0.f;
    UWorld* World = GetWorld();
    if (World)
    {
        for (int32 Index = 0; Index < FieldProps.Num(); ++Index)
        {
            const FVector Pos = IsValid(FieldProps[Index]) ? FieldProps[Index]->GetActorLocation()
                : (FieldPropAnchors.IsValidIndex(Index) ? FieldPropAnchors[Index] : FVector::ZeroVector);
            PreCastFieldPositions.Add(Pos);
        }
    }
    if (WaterSample)
    {
        if (const UMaterialStateComponent* State = WaterSample->FindComponentByClass<UMaterialStateComponent>())
        {
            bPreCastWaterFrozen = IsWaterFrozenState(State);
            PreCastWaterT = State->Profile.Temperature_K;
        }
    }
}

void APlayableLabDirector::HandleCastFeedback(bool bAccepted, ERuneId LeadRune, int32 ChainLength,
    AActor* HitActor, FString Reason, FVector HitPosition)
{
    const UEnum* RuneEnum = StaticEnum<ERuneId>();
    const FString RuneName = RuneEnum ? RuneEnum->GetNameStringByValue(static_cast<int64>(LeadRune)) : TEXT("?");
    if (bAccepted)
    {
        FString TargetName = TEXT("world");
        if (HitActor)
        {
            if (const UMaterialStateComponent* State = HitActor->FindComponentByClass<UMaterialStateComponent>())
            {
                TargetName = State->Profile.MaterialName.ToString();
            }
            else
            {
                TargetName = HitActor->GetName();
            }
        }
        FString StateInfo = DescribeMaterial(HitActor);
        if (const auto* Lake = Cast<AStTerrainLakeVolume>(HitActor))
        {
            if (FParse::Param(FCommandLine::Get(), TEXT("TerraFord")) && (LeadRune == ERuneId::Isa || LeadRune == ERuneId::Fehu))
                StateInfo = FString::Printf(TEXT("Лёд • %.0f кг на озере"), Lake->GetLocalIceMassKg());
        }
        const FString Suffix = StateInfo.IsEmpty() ? FString() : FString::Printf(TEXT(" [%s]"), *StateInfo);
        SetFeedback(FString::Printf(TEXT("Принято • %s ×%d → %s%s"), *RuneName, ChainLength, *TargetName, *Suffix), PlayableGood);
        AppendJournal(FString::Printf(TEXT("cast %s x%d -> %s%s"), *RuneName, ChainLength, *TargetName, *Suffix));
        CompleteObjective(3);
        if(HasAuthority() && (LeadRune==ERuneId::Fehu || LeadRune==ERuneId::Isa))
        {
            if(auto* Land=Cast<AStTerrainWorld>(HitActor))
                if(Land->Firebreak && Land->Firebreak->ApplyHit(HitPosition,LeadRune==ERuneId::Fehu))
                    SetFeedback(TEXT("Просека • температура ствола изменена"),PlayableGood);
        }

        const FVector WaterPos = IsValid(WaterSample) ? WaterSample->GetActorLocation() : WaterAnchorCm;
        const FVector CopperPos = IsValid(CopperSample) ? CopperSample->GetActorLocation() : CopperAnchorCm;
        if((LeadRune==ERuneId::Fehu || LeadRune==ERuneId::Isa) && IsValid(HitActor) && HasAuthority())
        {
            auto* ActiveWorld=FTerraWorldFrame::Get(GetWorld());
            if(ActiveWorld && ActiveWorld->bReadyForSave && !ActiveWorld->Writing() && ActiveWorld->Links &&
               ActiveWorld->Links->SwitchLabHeat(HitPosition,LeadRune==ERuneId::Fehu))
                SetFeedback(LeadRune==ERuneId::Fehu?TEXT("Термостанция WGS включена"):TEXT("Термостанция WGS выключена"),PlayableGood);
        }
        const bool bWaterNear = FVector::Dist2D(HitPosition, WaterPos) <= 550.f;
        const bool bCopperNear = FVector::Dist2D(HitPosition, CopperPos) <= 550.f;

        if (LeadRune == ERuneId::Fehu)
        {
            if (HitActor == CopperSample || bCopperNear)
            {
                bCopperTouchedByExperiment = true;
            }
            const bool bNearSlab = HeatPad && FVector::Dist2D(HitPosition, CopperAnchorCm) < 220.f;
            if (HitActor == CopperSample || bNearSlab)
            {
                ActivateHeatPad();
            }
        }
        if (LeadRune == ERuneId::Isa && (HitActor == WaterSample || bWaterNear))
        {
            bWaterTouchedByExperiment = true;
        }
        if ((LeadRune == ERuneId::Gebo || LeadRune == ERuneId::Raidho) && PreCastFieldPositions.Num() == FieldProps.Num())
        {
            FieldCastBaseline = PreCastFieldPositions;
            bFieldCastCandidate = true;
        }
        if (LeadRune == ERuneId::Fehu && bPreCastWaterFrozen && (HitActor == WaterSample || bWaterNear))
        {
            if (ThermalCycleState == EPlayableThermalCycle::Idle)
            {
                ThermalCycleState = EPlayableThermalCycle::Frozen;
                ThermalCycleFreezeT = PreCastWaterT;
            }
            if (ThermalCycleState == EPlayableThermalCycle::Frozen)
            {
                bThermalCycleHeatCast = true;
                AppendJournal(FString::Printf(TEXT("COMBINED (optional) thermal cycle: heat cast while water frozen (pre T=%.1f K)"), PreCastWaterT));
            }
        }
        const bool bPlayableLogCut = LeadRune == ERuneId::Claw && HitActor
            && (HitActor == LogSample || HitActor->ActorHasTag(TEXT("PlayableSliceLog"))
                || HitActor->ActorHasTag(TEXT("PlayableLogPiece")));
        if (bPlayableLogCut)
        {
            CollectLogLineage();
            ValidateAndStoreLogLedger();
            AppendJournal(FString::Printf(TEXT("SLICE ledger: source %.3f kg -> pieces %.3f kg, kerf %.3f kg, chips %d, closure=%s"),
                LastLogSliceSrcKg, LastLogSlicePiecesKg, LastLogSliceKerfKg, LastLogSliceChips,
                bLogSliceLedgerValid ? TEXT("ok") : TEXT("FAIL")));
        }
    }
    else
    {
        if (Reason.IsEmpty())
        {
            Reason = TEXT("No effect");
        }
        FString Hint;
        if (Reason.Contains(TEXT("No target")))
        {
            Hint = TEXT(" | Tip: aim at a station sample or a surface, then cast again.");
        }
        else if (Reason.Contains(TEXT("No effect")))
        {
            Hint = TEXT(" | Tip: that target did not react; try another sample or rune chain (Backspace clears).");
        }
        else if (Reason.Contains(TEXT("exceeds")))
        {
            Hint = TEXT(" | Tip: Backspace clears the chain; build a shorter chain.");
        }
        else if (Reason.Contains(TEXT("Invalid chain")) || Reason.Contains(TEXT("magnitude")) || Reason.Contains(TEXT("Empty")))
        {
            Hint = TEXT(" | Tip: queue at least one valid rune (1-5) or press Backspace to clear.");
        }
        else if (Reason.Contains(TEXT("Resonance")))
        {
            Hint = TEXT(" | Tip: wait a moment for resonance to recover, then cast again.");
        }
        SetFeedback(FString::Printf(TEXT("Отклонено • %s%s"), *Reason, *Hint), PlayableWarn);
        AppendJournal(FString::Printf(TEXT("cast %s FAILED: %s"), *RuneName, *Reason));
    }
    PreCastFieldPositions.Reset();
    bPreCastWaterFrozen = false;
    PreCastWaterT = 0.f;
    RefreshPanels();
}

FString APlayableLabDirector::DescribeMaterial(const AActor* Actor) const
{
    if (!Actor)
    {
        return FString();
    }
    const UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>();
    if (!State)
    {
        return FString();
    }
    const UEnum* PhaseEnum = StaticEnum<EMaterialPhase>();
    const FString PhaseName = PhaseEnum ? PhaseEnum->GetNameStringByValue(static_cast<int64>(State->GetPhase())) : TEXT("?");
    FString Out = FString::Printf(TEXT("%s T=%.0fK %s"), *State->Profile.MaterialName.ToString(),
        State->Profile.Temperature_K, *PhaseName);
    if (State->Profile.bIsFreezable)
    {
        Out += FString::Printf(TEXT(" ice=%.0f%%"), State->Profile.SolidFraction * 100.f);
    }
    return Out;
}

void APlayableLabDirector::AppendJournal(const FString& Line)
{
    const FString Stamped = FString::Printf(TEXT("t=%6.1fs  %s"), PlaySeconds, *Line);
    Journal.Add(Stamped);
    while (Journal.Num() > 80)
    {
        Journal.RemoveAt(0);
    }
}

void APlayableLabDirector::SetFeedback(const FString& Text, const FLinearColor& Color)
{
    FeedbackText = Text;
    FeedbackColor = Color;
}

void APlayableLabDirector::CompleteObjective(int32 Index)
{
    if (!ObjectivesDone.IsValidIndex(Index) || ObjectivesDone[Index])
    {
        return;
    }
    ObjectivesDone[Index] = true;
    if (!bSuppressCompleteLog && ObjectiveTitles.IsValidIndex(Index))
    {
        AppendJournal(FString::Printf(TEXT("OBJECTIVE COMPLETE: %s"), *ObjectiveTitles[Index]));
    }
}

bool APlayableLabDirector::IsObjectiveDone(int32 Index) const
{
    return ObjectivesDone.IsValidIndex(Index) && ObjectivesDone[Index];
}

int32 APlayableLabDirector::GetCompletedObjectiveCount() const
{
    int32 Count = 0;
    for (const bool bDone : ObjectivesDone)
    {
        if (bDone)
        {
            ++Count;
        }
    }
    return Count;
}

FString APlayableLabDirector::GetJournalText() const
{
    return FString::Join(Journal, TEXT("\n"));
}

bool APlayableLabDirector::IsWaterFrozenState(const UMaterialStateComponent* State) const
{
    return State && ((State->Profile.SolidFraction <= 0.55f && State->Profile.Temperature_K < 290.f)
        || (State->GetPhase() == EMaterialPhase::Solid && State->Profile.Temperature_K < 286.f));
}

bool APlayableLabDirector::ValidateAndStoreLogLedger()
{
    MaterialLabSliceBody::FSliceCutLedger Ledger;
    if (!SliceRouter::GetLastCutLedger(Ledger))
    {
        bLogSliceLedgerValid = false;
        return false;
    }
    LastLogSliceSrcKg = Ledger.MSrcKg;
    LastLogSlicePiecesKg = Ledger.MPiecesKg;
    LastLogSliceKerfKg = Ledger.MKerfKg;
    LastLogSliceChips = Ledger.ChipCount;
    bHasLastLogSliceResult = Ledger.MSrcKg > 0.0;
    const double Sum = LastLogSlicePiecesKg + LastLogSliceKerfKg;
    bLogSliceLedgerValid = LastLogSliceSrcKg > 0.0 && LastLogSlicePiecesKg > 0.0
        && LastLogSliceKerfKg >= 0.0
        && FMath::Abs(Sum - LastLogSliceSrcKg) <= 1.0e-4 * FMath::Abs(LastLogSliceSrcKg);
    return bLogSliceLedgerValid;
}

void APlayableLabDirector::EvaluateObjectives()
{
    APawn* Pawn = BoundPawn.Get();
    if (Pawn)
    {
        if (FVector::Dist2D(Pawn->GetActorLocation(), OriginCm) > 250.f)
        {
            CompleteObjective(0);
        }
        if (APlayerCharacter* Character = Cast<APlayerCharacter>(Pawn))
        {
            if (UChainBuilderWidget* Menu = Character->GetChainBuilderWidget())
            {
                if (Menu->IsMenuOpen())
                {
                    CompleteObjective(1);
                }
            }
        }
        if (URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>())
        {
            if (Loadout->GetPendingChain().Num() > 0)
            {
                CompleteObjective(2);
            }
        }
    }
    // Causality: heat only counts after a Fehu cast actually touched copper or
    // its 500 cm world-thermal area; ambient drift alone never completes it.
    if (CopperSample && bCopperTouchedByExperiment)
    {
        if (const UMaterialStateComponent* State = CopperSample->FindComponentByClass<UMaterialStateComponent>())
        {
            const float DeltaT = State->Profile.Temperature_K - CopperBaselineT;
            if (DeltaT >= 5.f || State->GetPhase() == EMaterialPhase::Liquid
                || (State->Profile.SolidFraction < 0.999f && DeltaT > 0.f))
            {
                CompleteObjective(4);
            }
        }
    }
    // Causality: cold only counts after an Isa cast touched the basin or its
    // 500 cm world-thermal area.
    if (WaterSample)
    {
        if (const UMaterialStateComponent* State = WaterSample->FindComponentByClass<UMaterialStateComponent>())
        {
            const bool bFrozen = IsWaterFrozenState(State);
            if (bWaterTouchedByExperiment && bFrozen)
            {
                CompleteObjective(5);
                if (ThermalCycleState == EPlayableThermalCycle::Idle && !bThermalCycleHeatCast)
                {
                    ThermalCycleState = EPlayableThermalCycle::Frozen;
                    ThermalCycleFreezeT = State->Profile.Temperature_K;
                    AppendJournal(FString::Printf(TEXT("COMBINED (optional) thermal cycle step 1: water FROZEN at %.1f K; now cast a heat rune near the basin while it is still frozen"), ThermalCycleFreezeT));
                }
            }
            if (ThermalCycleState == EPlayableThermalCycle::Frozen && bThermalCycleHeatCast
                && !bFrozen && State->GetPhase() == EMaterialPhase::Liquid)
            {
                ThermalCycleState = EPlayableThermalCycle::Complete;
                ThermalCycleThawT = State->Profile.Temperature_K;
                AppendJournal(FString::Printf(TEXT("COMBINED COMPLETE (optional) thermal cycle: %.1f K Solid ice -> %.1f K Liquid via real area thermal pass"), ThermalCycleFreezeT, ThermalCycleThawT));
            }
        }
    }
    // Slice objective requires the real SliceRouter outcome: retired source,
    // >=2 tagged lineage products, and a closing mass ledger (not just hidden).
    if (LogSample && LogSample->IsHidden())
    {
        if (!bLogSliceLedgerValid)
        {
            ValidateAndStoreLogLedger();
        }
        if (bLogSliceLedgerValid && GetLogLineageCount() >= 2)
        {
            CompleteObjective(6);
        }
    }
    // Field objective: a live well alone is NOT enough; a field block must move
    // >=25 cm from its position at the time of an accepted Gebo/Raidho cast.
    bool bFieldEffect = false;
    if (bFieldCastCandidate && FieldCastBaseline.Num() == FieldProps.Num())
    {
        for (int32 Index = 0; Index < FieldProps.Num(); ++Index)
        {
            if (IsValid(FieldProps[Index]) && FieldCastBaseline.IsValidIndex(Index)
                && FVector::DistSquared(FieldProps[Index]->GetActorLocation(), FieldCastBaseline[Index]) > FMath::Square(25.f))
            {
                bFieldEffect = true;
                break;
            }
        }
    }
    if (bFieldEffect)
    {
        CompleteObjective(7);
    }
    if (Pawn)
    {
        FVector LakeCenter(0.f, -26000.f, 0.f);
        if (LabGameMode.IsValid())
        {
            if (const AStTerrainLakeVolume* Lake = LabGameMode->GetLakeVolume())
            {
                LakeCenter = Lake->GetActorLocation();
            }
        }
        if (FVector::Dist2D(Pawn->GetActorLocation(), LakeCenter) < 8000.f)
        {
            CompleteObjective(8);
        }
    }
}

void APlayableLabDirector::RunObjectivePoll()
{
    EvaluateObjectives();
    RefreshPanels();
}

FString APlayableLabDirector::BuildObjectivesText() const
{
    FString Out = FString::Printf(TEXT("GUIDE / JOURNAL HISTORY [%d/%d] (saved marks are history, NOT proof of live matter)\n"),
        GetCompletedObjectiveCount(), ObjectiveTitles.Num());
    for (int32 Index = 0; Index < ObjectiveTitles.Num(); ++Index)
    {
        Out += FString::Printf(TEXT("%s %d. %s\n"),
            ObjectivesDone.IsValidIndex(Index) && ObjectivesDone[Index] ? TEXT("[x]") : TEXT("[ ]"),
            Index + 1, *ObjectiveTitles[Index]);
    }
    return Out;
}

FString APlayableLabDirector::BuildTelemetryText() const
{
    auto* F=bCE1Metrics?FTerraWorldFrame::Get(GetWorld()):nullptr;
    if(F && F->Links)
    {
        auto* Gov=GetWorld()->GetSubsystem<USimLoadGovernorSubsystem>();
        auto* Water=URuneShallowWaterSubsystem::Get(GetWorld());
        auto Mode=[](const TCHAR* Name)
        {
            auto* C=IConsoleManager::Get().FindConsoleVariable(Name);
            return C?C->GetInt():-1;
        };
        return FString::Printf(TEXT("МИР %lld  %s  %s\n%s\nSimLoad %d  p95 %.1f ms  SPH долг %.1f ms\nПривод %.1f J  работа %.1f J\nARS %d  бюджет %d  (-1 запуск)\nNum1 / Num2 режимы  PgUp панель\nPause пауза  PgDn кадр  Insert возврат"),
            F->Revision(),F->Saving()?TEXT("запись"):TEXT(""),UGameplayStatics::IsGamePaused(GetWorld())?TEXT("пауза"):TEXT(""),
            *F->Links->RegionText(),Gov?Gov->GetLevel():-1,Gov?Gov->GetP95Ms():0.f,
            Water?Water->SphCore().LiquidBacklogS()*1000. : 0.,F->Links->LabDrive.Heat,F->Links->LabDrive.Work,
            Mode(TEXT("Terra.ARS.CellCollect")),Mode(TEXT("Terra.Water.DebtBudget")));
    }
    FString Out = TEXT("СОСТОЯНИЕ ОБРАЗЦОВ  •  F6 читает только журнал\n");
    const auto PhaseNameOf = [](const UMaterialStateComponent* State)
    {
        const UEnum* PhaseEnum = StaticEnum<EMaterialPhase>();
        return PhaseEnum ? PhaseEnum->GetNameStringByValue(static_cast<int64>(State->GetPhase())) : FString(TEXT("?"));
    };
    if (IsValid(WaterSample))
    {
        if (const UMaterialStateComponent* S = WaterSample->FindComponentByClass<UMaterialStateComponent>())
        {
            Out += FString::Printf(TEXT("Вода %.1f → %.1f K (%+.1f K) %s • лёд %.0f%%\n"),
                WaterBaselineT, S->Profile.Temperature_K, S->Profile.Temperature_K - WaterBaselineT,
                S->GetPhase()==EMaterialPhase::Solid ? TEXT("ЛЁД") :
                S->GetPhase()==EMaterialPhase::Liquid ? TEXT("ЖИДКОСТЬ") :
                S->GetPhase()==EMaterialPhase::Gas ? TEXT("ГАЗ (профиль)") : TEXT("ДРУГОЕ"),
                S->Profile.SolidFraction * 100.f);
            Out += FString::Printf(TEXT("Энергия %.1f Дж  •  масса %.2f кг\n"), S->Profile.InternalEnergy_J, S->GetMassKg());
        }
    }
    else
    {
        Out += TEXT("Water: missing\n");
    }
    if (IsValid(CopperSample))
    {
        if (const UMaterialStateComponent* S = CopperSample->FindComponentByClass<UMaterialStateComponent>())
        {
            Out += FString::Printf(TEXT("Copper: start %.1f K -> now %.1f K (delta %+.1f K) %s mass=%.2f kg\n"),
                CopperBaselineT, S->Profile.Temperature_K, S->Profile.Temperature_K - CopperBaselineT,
                *PhaseNameOf(S), S->GetMassKg());
        }
    }
    else
    {
        Out += TEXT("Copper: missing\n");
    }
    const bool bLogRetired = LogSample && LogSample->IsHidden();
    if (IsValid(LogSample) && !bLogRetired)
    {
        if (const auto* Wood = LogSample->FindComponentByClass<UMaterialStateComponent>())
        {
            Out += FString::Printf(TEXT("Бревно  %.0f K  •  %s\n"), Wood->Profile.Temperature_K,
                Wood->bIsBurning ? TEXT("ГОРИТ") : TEXT("нет огня"));
        }
    }
    if (bHasLastLogSliceResult)
    {
        Out += FString::Printf(TEXT("Log: %s | last SLICE: %.3f kg -> %.3f kg pieces + %.3f kg kerf, %d chips (%s)\n"),
            bLogRetired ? TEXT("retired") : TEXT("intact"),
            LastLogSliceSrcKg, LastLogSlicePiecesKg, LastLogSliceKerfKg, LastLogSliceChips,
            bLogSliceLedgerValid ? TEXT("closure ok") : TEXT("closure pending/FAIL"));
    }
    else
    {
        Out += FString::Printf(TEXT("Log: %s | last SLICE: none\n"), bLogRetired ? TEXT("retired") : TEXT("intact"));
    }
    Out += FString::Printf(TEXT("Heat slab: %s\n"),
        HeatPad && HeatPad->HeatJPerSec > 0.f ? TEXT("ACTIVE 1450 K") : TEXT("dormant"));
    Out += FString::Printf(TEXT("Combo (optional thermal cycle): %s\n"), *GetCombinedExperimentText());
    return Out;
}

FString APlayableLabDirector::GetTelemetryText() const
{
    return BuildTelemetryText();
}

FString APlayableLabDirector::GetCombinedExperimentText() const
{
    switch (ThermalCycleState)
    {
    case EPlayableThermalCycle::Frozen:
        return FString::Printf(TEXT("FROZEN at %.1f K - cast a heat rune near the basin while frozen"), ThermalCycleFreezeT);
    case EPlayableThermalCycle::Complete:
        return FString::Printf(TEXT("COMPLETE %.1f K Solid -> %.1f K Liquid; R water reset to repeat"), ThermalCycleFreezeT, ThermalCycleThawT);
    case EPlayableThermalCycle::Idle:
    default:
        return TEXT("ready - freeze fresh water (Isa), then cast a heat rune near the basin while it is frozen");
    }
}

FString APlayableLabDirector::BuildJournalText() const
{
    FString Out = TEXT("EXPERIMENT JOURNAL (history, newest last)\n");
    if (Journal.Num() == 0)
    {
        Out += TEXT("No experiments logged yet.");
        return Out;
    }
    const int32 First = FMath::Max(0, Journal.Num() - 6);
    for (int32 Index = First; Index < Journal.Num(); ++Index)
    {
        Out += Journal[Index];
        if (Index + 1 < Journal.Num())
        {
            Out += TEXT("\n");
        }
    }
    return Out;
}

int32 APlayableLabDirector::GetLogLineageCount() const
{
    int32 Count = 0;
    for (const AActor* Piece : LogLineagePieces)
    {
        if (IsValid(Piece))
        {
            ++Count;
        }
    }
    return Count;
}

FString APlayableLabDirector::GetNextHintText() const
{
    int32 Next = -1;
    for (int32 Index = 0; Index < ObjectivesDone.Num(); ++Index)
    {
        if (!ObjectivesDone[Index])
        {
            Next = Index;
            break;
        }
    }
    if (Next < 0)
    {
        return TEXT("NEXT (any order): guide complete (history). Continue free research: repeat a station with R and watch LIVE TELEMETRY / optional combo.");
    }
    const FString Expected = ObjectiveExpected.IsValidIndex(Next) ? ObjectiveExpected[Next] : FString();
    const FString Hint = ObjectiveHints.IsValidIndex(Next) ? ObjectiveHints[Next] : FString();
    return FString::Printf(TEXT("NEXT (any order): %s\nExpected: %s\nTry: %s"),
        *ObjectiveTitles[Next], *Expected, *Hint);
}

void APlayableLabDirector::SetGuideHudDiagnosticsVisible(bool bVisible)
{
    bHudDiagnosticsVisible = bVisible;
    if (Hud)
    {
        Hud->SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    }
    if (bVisible)
    {
        RefreshPanels();
    }
}

FString APlayableLabDirector::BuildStatusText() const
{
    if(RegionTerrain.IsValid() && RegionTerrain->Firebreak)
        return RegionTerrain->Firebreak->StatusText()+FString::Printf(
            TEXT("\n%.0f с    •    F5 сохранить мир    •    F6 журнал %d/%d"),PlaySeconds,GetCompletedObjectiveCount(),ObjectiveTitles.Num());
    return TerraR3::Identity() + FString::Printf(TEXT("\n%.0f с  •  журнал %d/%d  •  F5 запись  F6 история  R сброс"),
        PlaySeconds, GetCompletedObjectiveCount(), ObjectiveTitles.Num());
}

void APlayableLabDirector::BlendWorkshopLots() { ProcessWorkshopLots(false); }
void APlayableLabDirector::SortWorkshopLots() { ProcessWorkshopLots(true); }

void APlayableLabDirector::CastWorkshopLot()
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    auto* Player=BoundPawn.Get();
    if(!F || !F->bReadyForSave || F->Writing() || !F->Links || !Player ||
        !Player->HasAuthority() || !Player->IsPlayerControlled() || LastCargoFrame==GFrameCounter) return;
    LastCargoFrame=GFrameCounter;
    F->Links->bAssembled=WorkshopConnected();
    SetFeedback(F->Links->CastSelected(Player->GetActorLocation(),Player),PlayableWarm);
}

void APlayableLabDirector::ProcessWorkshopLots(bool Sorting)
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    auto* Player=BoundPawn.Get();
    if(!F || !F->bReadyForSave || F->Writing() || !F->Links || !Player ||
        !Player->HasAuthority() || !Player->IsPlayerControlled() || LastCargoFrame==GFrameCounter) return;
    LastCargoFrame=GFrameCounter;
    F->Links->bAssembled=WorkshopConnected();
    const FVector Pos=Player->GetActorLocation();
    SetFeedback(Sorting?F->Links->SortSelected(Pos,Player):F->Links->BlendSelected(Pos,Player),PlayableWarm);
}

void APlayableLabDirector::TransferWorkshopLot()
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    auto* Player=BoundPawn.Get();
    if(!F || !F->bReadyForSave || F->Writing() || !F->Links || !Player ||
       !Player->HasAuthority() || !Player->IsPlayerControlled() || LastCargoFrame==GFrameCounter) return;
    LastCargoFrame=GFrameCounter;
    const FString CargoFeedback=F->Links->TransferLot(Player->GetActorLocation());
    F->Links->SyncCarrier(Player);
    SetFeedback(CargoFeedback,PlayableWarm);
}

// F11 contact.py: inelastic normal proposal, including carried mass.
// CharacterMovement and Chaos remain the only writers of physical impulses.
void APlayableLabDirector::UnbindContactObserver()
{
    if(auto* OldCharacter=Cast<ACharacter>(BoundPawn.Get()))
    {
        auto* Capsule=OldCharacter->GetCapsuleComponent();
        Capsule->OnComponentHit.RemoveDynamic(this,&APlayableLabDirector::ObserveCargoContact);
        if(bEnabledHitEvents) Capsule->SetNotifyRigidBodyCollision(false);
    }
    bEnabledHitEvents=false;
}

void APlayableLabDirector::EndPlay(const EEndPlayReason::Type Reason)
{
    UnbindContactObserver();
    if(IsValid(LabPool) && Reason==EEndPlayReason::Destroyed) LabPool->Destroy();
    Super::EndPlay(Reason);
}

void APlayableLabDirector::ObserveCargoContact(UPrimitiveComponent* SelfComponent,AActor* OtherActor,
    UPrimitiveComponent* OtherComponent,FVector NormalImpulse,const FHitResult& Hit)
{
    auto* Character=Cast<ACharacter>(BoundPawn.Get());
    if(!Character || !Character->HasAuthority() || SelfComponent!=Character->GetCapsuleComponent() ||
        !IsValid(OtherComponent) || OtherActor==Character || OtherComponent==HeldWood.Get() ||
        !OtherComponent->IsSimulatingPhysics(Hit.BoneName)) return;
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(!Frame || !Frame->bReadyForSave || Frame->Writing() || !Frame->Links) return;
    const auto* Movement=Character->GetCharacterMovement();
    if(!Movement || Hit.ImpactPoint.ContainsNaN() || Hit.ImpactNormal.ContainsNaN()) return;
    const double ObservedNs=NormalImpulse.Size()*.01;
    if(ObservedNs>0. && FMath::IsFinite(ObservedNs))
    {
        MeasuredNs=MeasuredFrame==GFrameCounter?FMath::Max(MeasuredNs,ObservedNs):ObservedNs;
        MeasuredFrame=GFrameCounter;
        MeasuredTime=GetWorld()->GetTimeSeconds();
        return;
    }
    const double A=Movement->Mass,B=OtherComponent->GetMass();
    if(!(A>0. && B>0.) || !FMath::IsFinite(A+B)) return;
    const FVector Velocity=OtherComponent->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint,Hit.BoneName);
    const double Closing=FVector::DotProduct(Velocity-Movement->Velocity,Hit.ImpactNormal.GetSafeNormal())*.01;
    if(!(Closing>0.)) return;
    const double YawTerm=Frame->Links->CarrierYawInverseMass(Hit.ImpactPoint,Hit.ImpactNormal.GetSafeNormal());
    const double Proposed=Closing/(1./A+1./B+YawTerm);
    if(!(Proposed>0.) || !FMath::IsFinite(Proposed)) return;
    if(ContactFrame!=GFrameCounter)
    {
        ContactFrame=GFrameCounter;
        ContactBodies.Reset();
        ContactNs=0.;
    }
    const TWeakObjectPtr<UPrimitiveComponent> Target(OtherComponent);
    if(ContactBodies.Contains(Target)) return;
    ContactBodies.Add(Target);
    ContactNs=FMath::Max(ContactNs,Proposed);
    ContactTime=GetWorld()->GetTimeSeconds();
}

void APlayableLabDirector::InspectRegion()
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    if(F && F->bReadyForSave && F->Links)
    {
        FString Report=F->Links->BrowseWarehouse(BoundPawn.Get());
        if(BoundPawn.IsValid() && YardDeck.IsValid() && F->Links->HasWorkshopSite())
        {
            const auto& Shift=F->Links->Workshop;
            const FVector At=(Shift.HaulStage==1 || Shift.HaulStage==2)?Shift.WorkerCm:YardDeck->GetActorLocation();
            const FString Line=ABasicNPC::WorkshopDialogue(BoundPawn->GetActorLocation(),At,Shift);
            if(!Line.IsEmpty()) Report+=TEXT("\nМастерская • ")+Line;
        }
        if(const auto* Clock=GetWorld()->GetSubsystem<UGameTimeSubsystem>())
            Report+=FString::Printf(TEXT(" • сутки %d • %s"),Clock->DayIndex+1,Clock->IsDay()?TEXT("день"):TEXT("ночь"));
        if(F->Links->bAssembled)
            Report+=FString::Printf(TEXT("\nНа столе %.3f кг • нагрузка %.1f Н • напряжение %.1f%% от предела"),
                F->Links->DeckLoadKg,F->Links->DeckLoadN,100.*F->Links->DeckUtilization);
        if(F->Links->DeflectionMm>=0.)
            Report+=FString::Printf(TEXT(" • FEM от груза %.3g мм • %.3g кПа"),
                F->Links->DeflectionMm,.001*F->Links->DeckTensionPa);
        if(F->Links->DeckTidePa>0.)
            Report+=FString::Printf(TEXT(" • приливное растяжение %.3g кПа"),.001*F->Links->DeckTidePa);
        if(HeldWood.IsValid() && GripSampleS>=0.)
        {
            Report+=FString::Printf(TEXT("\nЗахват • тяга %.1f Н"),GripTensionN);
            if(GripExtension>=0.) Report+=FString::Printf(TEXT(" • растяжение %.2f%%"),100.*GripExtension);
            else Report+=TEXT(" • вне диапазона модели");
        }
        const double MeasuredAge=GetWorld()->GetTimeSeconds()-MeasuredTime;
        if(MeasuredTime>=0. && MeasuredAge>=0. && MeasuredAge<=10.)
            Report+=FString::Printf(TEXT("\nChaos • нормальный импульс %.2f Н·с • %.1f с назад"),MeasuredNs,MeasuredAge);
        const double Age=GetWorld()->GetTimeSeconds()-ContactTime;
        const double PushAge=GetWorld()->GetTimeSeconds()-F->Links->LastPushS;
        if(F->Links->LastPushS>=ContactTime && F->Links->LastPushS>=0. && PushAge>=0. && PushAge<=10.)
            Report+=FString::Printf(TEXT("\nТолчок • %.2f Н·с • потери модели %.2f Дж • %.1f с назад"),
                F->Links->LastPushNs,F->Links->LastPushLossJ,PushAge);
        else if(ContactTime>MeasuredTime && ContactTime>=0. && Age>=0. && Age<=10.)
            Report+=FString::Printf(TEXT("\nКонтакт • оценка %.2f Н·с • %.1f с назад"),ContactNs,Age);
        SetFeedback(Report,PlayableWarm);
    }
}

void APlayableLabDirector::ToggleWorkshop()
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    if(!F || !F->bReadyForSave || !F->Links) return;
    auto& L=*F->Links;
    L.Workshop.Enabled=!L.Workshop.Enabled;
    L.bWorkshopFault=!L.AdvanceWorkshop(0.,WorkshopConnected(),false);
    SetFeedback(L.WorkshopText(),PlayableWarm);
}

void APlayableLabDirector::InspectCraft()
{
    auto* F=FTerraWorldFrame::Get(GetWorld());
    if(!F || !F->Links) return;
    const auto& History=F->Links->Cuts;
    if(History.IsEmpty())
    {
        SetFeedback(TEXT("Крафт • Разрежьте заготовку руной Claw. J покажет состав партии, M откроет склад."),PlayableWarm);
        return;
    }
    const int32 Index=History.Num()-1-(CraftOffset%History.Num());
    CraftOffset=(CraftOffset+1)%History.Num();
    const auto& C=History[Index];
    const auto& Station=F->Links->Workshop;
    const double Packed=Index<Station.Cursor?C.DustKg:Index==Station.Cursor?Station.PackedKg:0.;
    const FString Solid=C.SolidFraction<0?TEXT("—"):FString::Printf(TEXT("%.1f%%"),100.*C.SolidFraction);
    SetFeedback(FString::Printf(TEXT("Крафт %d/%d • %s • %.1f K • %.4f кг • тв. %s\nДетали %.4f кг • стружка %d шт. %.4f кг • пыль %.6f кг (фасовано %.3f) • ΔE %.3g Дж"),
        Index+1,History.Num(),*C.Stock.ToString(),C.TemperatureK,C.InputKg,*Solid,C.RetainedKg,C.Chips,C.ChipKg,C.DustKg,Packed,
        C.InputJ-C.OutputJ-C.DustJ)+F->Links->LotText(Index),PlayableWarm);
}

FString APlayableLabDirector::BuildControlsText() const
{
    const auto* Grid=GetWorld()?GetWorld()->GetSubsystem<UEMNetworkSubsystem>():nullptr;
    const FString Pulse=Grid?Grid->RecentPulseText():FString();
    if(auto* F=FTerraWorldFrame::Get(GetWorld()))
        return FString::Printf(TEXT("Мир %lld • %s • F5/F7 запись • F6 журнал • J крафт • K рабочий • , вручную • M склад • точка смесь • H груз\nWASD движение  |  G взять  |  T повернуть  |  Tab руны  |  Q применить  |  Ansuz + Fehu молния\n%s"),
            F->Revision(),F->Links?*F->Links->RegionText():TEXT("…"),F->bReadyForSave && F->Links ? (!Pulse.IsEmpty()?*Pulse:*((F->Links->Workshop.Enabled || F->Links->bManual || F->Links->Workshop.CastIndex!=INDEX_NONE)?F->Links->WorkshopText():F->Links->Status)) : TEXT("Ожидание восстановления мира"));
    return TEXT("УПРАВЛЕНИЕ  •  Искры над целью означают нагрев от огня\nWASD ходьба | Мышь обзор | Space прыжок | V рывок | Shift дважды ускорение\nTab руны | 1-5 собрать цепочку | Q применить | Backspace очистить | Y автоочистка\nF5 SAVE: journal + existing zone slot (best effort; journal success != zone success; NOT world rollback)\nF6 LOAD: journal history only (world bodies unchanged) | R LAB RESET: service, recreates one sample, removes its cut pieces, non-conservative\nPlayable samples are session-only; existing zone persistence scope: TT5_Copper only\nSockets default: 1 Fehu fire | 2 Isa ice | 3 Raidho motion | 4 Claw cut | 5 Gebo gravity");
}

void APlayableLabDirector::RefreshPanels()
{
    if (!Hud || !bHudDiagnosticsVisible)
    {
        return;
    }
    Hud->SetPanels(BuildObjectivesText(), BuildTelemetryText(), GetNextHintText(), BuildJournalText(),
        FeedbackText, FeedbackColor, BuildStatusText(), BuildControlsText());
}

void APlayableLabDirector::EnsurePawnBindings()
{
    if (bKeysBound)
    {
        return;
    }
    APawn* Pawn = BoundPawn.Get();
    if (!Pawn)
    {
        return;
    }
    UInputComponent* IC = Pawn->InputComponent;
    if (!IC)
    {
        return;
    }
    IC->BindKey(EKeys::F5, IE_Pressed, this, &APlayableLabDirector::OnSavePressed);
    IC->BindKey(EKeys::F6, IE_Pressed, this, &APlayableLabDirector::OnLoadPressed);
    IC->BindKey(EKeys::R, IE_Pressed, this, &APlayableLabDirector::OnResetSamplePressed);
    IC->BindKey(EKeys::G, IE_Pressed, this, &APlayableLabDirector::ToggleWoodGrip);
    if(FTerraWorldFrame::Get(GetWorld()))
    {
        IC->BindKey(EKeys::Pause,IE_Pressed,this,&APlayableLabDirector::ToggleLabPause).bExecuteWhenPaused=true;
        IC->BindKey(EKeys::PageDown,IE_Pressed,this,&APlayableLabDirector::StepLabFrame).bExecuteWhenPaused=true;
        IC->BindKey(EKeys::PageUp,IE_Pressed,this,&APlayableLabDirector::ToggleLabMetrics).bExecuteWhenPaused=true;
        IC->BindKey(EKeys::NumPadOne,IE_Pressed,this,&APlayableLabDirector::CycleLabIndex);
        IC->BindKey(EKeys::NumPadTwo,IE_Pressed,this,&APlayableLabDirector::CycleLabDebt);
        IC->BindKey(EKeys::Insert,IE_Pressed,this,&APlayableLabDirector::ReloadLabWorld);
        IC->BindKey(EKeys::J, IE_Pressed, this, &APlayableLabDirector::InspectCraft);
        IC->BindKey(EKeys::M, IE_Pressed, this, &APlayableLabDirector::InspectRegion);
        IC->BindKey(EKeys::Period, IE_Pressed, this, &APlayableLabDirector::BlendWorkshopLots);
        IC->BindKey(EKeys::Slash, IE_Pressed, this, &APlayableLabDirector::SortWorkshopLots);
        IC->BindKey(EKeys::RightBracket, IE_Pressed, this, &APlayableLabDirector::CastWorkshopLot);
        IC->BindKey(EKeys::H, IE_Pressed, this, &APlayableLabDirector::TransferWorkshopLot);
        IC->BindKey(EKeys::K, IE_Pressed, this, &APlayableLabDirector::ToggleWorkshop);
    }
    IC->BindKey(EKeys::T, IE_Pressed, this, &APlayableLabDirector::RotateWoodGrip);
    if ((FTerraWorldFrame::Get(GetWorld()) || FParse::Param(FCommandLine::Get(), TEXT("TerraForestRestore"))) &&
        !FParse::Param(FCommandLine::Get(), TEXT("TerraSupportLab")))
        IC->BindKey(EKeys::F7, IE_Pressed, this, &APlayableLabDirector::SaveForestForPlayer);
    bKeysBound = true;
}

#if WITH_DEV_AUTOMATION_TESTS
void APlayableLabDirector::DebugCaptureLogPiecesForTest()
{
    CollectLogLineage();
}

void APlayableLabDirector::DebugCastFeedbackForTest(bool bAccepted, ERuneId LeadRune, AActor* HitActor, FVector HitPosition)
{
    HandleCastFeedback(bAccepted, LeadRune, 1, HitActor,
        bAccepted ? FString(TEXT("cast accepted")) : FString(TEXT("No effect")), HitPosition);
}

void APlayableLabDirector::DebugResetObjectivesForTest()
{
    ObjectivesDone.Init(false, ObjectiveTitles.Num());
    Journal.Reset();
}
#endif

void APlayableLabDirector::AdvanceWorldBatch(float DeltaSeconds)
{
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(!Frame || !Frame->CanSimulate()) return;
    UpdateYardJoints();
    const bool Built=WorkshopConnected();
    const auto* Observer=GetWorld()->GetFirstPlayerController();
    APawn* Viewer=Observer?Observer->GetPawn():nullptr;
    if(Viewer)
    {
        const float LocalS=DeltaSeconds*Viewer->CustomTimeDilation;
        if(FMath::IsFinite(LocalS) && LocalS>0.f)
        {
            if(auto* Health=Viewer->FindComponentByClass<UHealthComponent>()) Health->TickStagger(LocalS);
            if(auto* Effects=Viewer->FindComponentByClass<UStatusEffectComponent>()) Effects->AdvanceEffects(LocalS);
        }
    }
    Frame->Links->SyncCarrier(Viewer);
    const bool Far=Built && Viewer && FVector::DistSquared(Viewer->GetActorLocation(),YardDeck->GetActorLocation())>FMath::Square(5000.);
    if(!RegionTerrain.IsValid())
    {
        TActorIterator<AStTerrainWorld> Site(GetWorld());
        if(Site) RegionTerrain=*Site;
    }
    if(Viewer && YardDeck.IsValid())
        Frame->Links->TrackRegions(RegionTerrain.Get(),Viewer->GetActorLocation(),YardDeck->GetActorLocation(),DeltaSeconds);
    Frame->Links->WorkshopActor=YardDeck.Get();
    AdvanceLabPool(DeltaSeconds);
    Frame->Links->BindBasin(WaterSample.Get());
    Frame->Links->Tick(GetWorld(),DeltaSeconds,Built,Far);
    const bool Hand=Built && Viewer && YardDeck.IsValid() && Observer->IsInputKeyDown(EKeys::Comma) &&
        FVector::DistSquared(Viewer->GetActorLocation(),YardDeck->GetActorLocation())<=FMath::Square(250.);
    Frame->Links->ManualWorkshop(DeltaSeconds,Hand,Viewer);
    if(Hand && Frame->Links->Workshop.CastIndex!=INDEX_NONE && Viewer->HasAuthority())
    {
        const FString Result=Frame->Links->WorkMold(DeltaSeconds,Viewer->GetActorLocation(),Viewer);
        if(!Result.IsEmpty()) SetFeedback(Result,PlayableWarm);
    }
}

void APlayableLabDirector::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(bCE1Step && GFrameCounter>CE1StepFrame && DeltaSeconds>0.f)
    {
        bCE1Step=false;
        UGameplayStatics::SetGamePaused(GetWorld(),true);
        RefreshPanels();
    }
    if(auto* Frame=FTerraWorldFrame::Get(GetWorld()))
    {
        auto* Zones=GetWorld()->GetSubsystem<UZoneStateSubsystem>();
        if(Frame->Saving())
        {
            const auto Result=Frame->PollCommit();
            // The scene may have advanced. Do not mark new edits clean or discard
            // live geometry using the older snapshot's revision.
            if(Result==FTerraWorldFrame::ECommit::Published)
            {
                CompleteObjective(9);
                SetFeedback(FString::Printf(TEXT("Снимок мира сохранён. Версия %lld."),Frame->Revision()),PlayableGood);
                RefreshPanels();
            }
            else if(Result==FTerraWorldFrame::ECommit::Failed)
            {
                SetFeedback(TEXT("Ошибка записи. Сохранена предыдущая версия."),PlayableWarn);
                RefreshPanels();
            }
        }
        if(Frame->Links && Zones->IsSnapshotApplied(Zones->ResolveZoneId()))
        {
            if(!bFrameAttempted)
            {
                bFrameAttempted=true;
                auto* S=Cast<UTerraSystemsSave>(Frame->Read(FTerraWorldFrame::Systems));
                TActorIterator<AStTerrainWorld> Terrain(GetWorld());
                const bool ForestReady=Terrain && Terrain->IsForestReady();
                const bool YardReady=!bYardLoadFailed && YardDeck.IsValid() && YardNorth.IsValid() && YardSouth.IsValid();
                const bool JournalReady=!Frame->Revision() || Cast<UPlayableLabJournalSave>(Frame->Read(FTerraWorldFrame::Journal))!=nullptr;
                Frame->bReadyForSave=Frame->Valid() && Frame->LakeBatch.IsBound() && ForestReady && YardReady && JournalReady &&
                    CreateLabPool() && (!Frame->Revision() || (S && FrameScene(*S,true)));
                if(!Frame->bReadyForSave)
                {
                    UE_LOG(LogTemp,Error,TEXT("WORLD restore rejected revision=%lld forest=%d yard=%d journal=%d systems=%d lake=%d"),
                        Frame->Revision(),ForestReady,YardReady,JournalReady,S!=nullptr,Frame->LakeBatch.IsBound());
                    SetFeedback(TEXT("Мир загружен не полностью. Запись заблокирована."),PlayableWarn);
                }
            }
            if(Frame->CanSimulate() && !Frame->SceneBatch.IsBoundToObject(this))
            {
                Frame->Links->BindBasin(WaterSample.Get());
                Frame->SceneBatch.BindUObject(this,&APlayableLabDirector::AdvanceWorldBatch);
            }
        }
    }
    EnsurePawnBindings();
    UpdateWoodGrip(DeltaSeconds);
    if(!FTerraWorldFrame::Get(GetWorld()))
    UpdateYardJoints();
    if (YardDeck.IsValid()) TraceBuildYard();
    PlaySeconds += DeltaSeconds;
#if WITH_DEV_AUTOMATION_TESTS
    static const bool bTraceGebo = FParse::Param(FCommandLine::Get(), TEXT("TerraGeboProbe"));
    if (bTraceGebo)
    {
        for (int32 I=0; I<FieldProps.Num(); ++I)
        {
            AActor* Prop = FieldProps[I].Get();
            auto* P = IsValid(Prop) ? Cast<UPrimitiveComponent>(Prop->GetRootComponent()) : nullptr;
            if (!P) continue;
            const FVector X=P->GetComponentLocation();
            UE_LOG(LogTemp, Display, TEXT("GEBO_TRACK frame=%llu prop=%d x=%.4f y=%.4f z=%.4f vz=%.3f ccd=%d hidden=%d sim=%d"),
                uint64(GFrameCounter), I, X.X,X.Y,X.Z,P->GetPhysicsLinearVelocity().Z,
                int32(P->BodyInstance.bUseCCD),int32(Prop->IsHidden()),int32(P->IsSimulatingPhysics()));
        }
    }
#endif
    if (IsValid(WaterSample))
    {
        if (const auto* Basin=WaterSample->FindComponentByClass<UMaterialStateComponent>())
        {
            const bool Ice=Basin->GetPhase()==EMaterialPhase::Solid;
            const bool Gas=Basin->GetPhase()==EMaterialPhase::Gas;
            const FColor Hue=Ice ? FColor(80,240,255) : Gas ? FColor(255,172,80) : FColor(54,130,240);
            const FVector Top=WaterSample->GetActorLocation()+FVector(0,0,19);
            DrawDebugBox(GetWorld(),Top,FVector(149,149,.4),Hue,false,0.f,0,1.8f);
            if (Ice)
            {
                for (int32 I=-2; I<=2; ++I)
                {
                    const double D=I*50.;
                    DrawDebugLine(GetWorld(),Top+FVector(-149,D,0),Top+FVector(149,D,0),Hue,false,0.f,0,1.f);
                    DrawDebugLine(GetWorld(),Top+FVector(D,-149,0),Top+FVector(D,149,0),Hue,false,0.f,0,1.f);
                }
            }
        }
    }
    PollAccumulator += DeltaSeconds;
    if (PollAccumulator >= 0.25f)
    {
        PollAccumulator = 0.f;
        EvaluateObjectives();
        RefreshPanels();
    }
}
