#include "Terrain/StTerrainLabGameMode.h"
#include "WMS/WmsDryPlan.h"
#include "World/TerraSystemLinks.h"
#include "CompGeom/ConvexHull3.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/TerraVisualContract.h"
#include "Components/PrimitiveComponent.h"
#include "HAL/IConsoleManager.h"
#include "Terrain/StTerrainStyleMeshAsset.h"
#include "Materials/MaterialInterface.h"
#include "Data/MaterialData.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Levels/MaterialLabFixture.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/SliceRouter.h"
#include "World/ZoneStateSubsystem.h"
#include "Levels/ZoneBodyRestore.h"
#include "WMS/WmsCopperRuntime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace TerraSaveVisual
{
    void Configure(UZoneStateSubsystem* Zones);
    void Start(UWorld* W, FName Zone);
}
#endif

// TERRALAB-VISUAL-2: decorative ground-cover quality profile (visual only).
static TAutoConsoleVariable<int32> TerraLabFoliageProfileCVar(
    TEXT("ST.TerraLab.FoliageProfile"), 1,
    TEXT("TerraLab decorative ground cover profile: 0=low, 1=base, 2=high (visual only, no collision)."),
    ECVF_Cheat);

namespace StTerrainLabTargets
{
    // A flat foot keeps the stone on the spawn terrace. Shear and taper
    // preserve convexity, so Chaos, the renderer and SLICE use the same hull.
    enum class EShape : uint8 { Crystal, Block, Slab };
    static AActor* SpawnMineral(UWorld& World, FVector Base, FName Id, float Radius, float Height,
        double FitCm=0., EShape Form=EShape::Crystal)
    {
        UMaterialData* Data = UMaterialLabFixture::FindDataById(Id);
        if (!Data) { return nullptr; }
        const FMaterialProfile Profile = Data->ToProfile();
        CompoundGeometry::FCompound Shape;
        auto& Part = Shape.Parts.AddDefaulted_GetRef();
        Part.MaterialId = Id;
        // Keep the original base plane, horizontal mass centre and volume.
        // Only XY is rescaled: a tall crystal must not grow through the floor.
        const auto Reference = CompoundGeometry::MakeFrustum(FVector::ZeroVector, FVector::UpVector,
            Radius, Radius * .64f, Height, 7);
        const double TargetVolume = .78 * SliceGeometry::Volume(Reference);
        const FVector RefCenter = SliceGeometry::Centroid(Reference);
        const FVector TargetXY(RefCenter.X + .24 * RefCenter.Z, .78 * RefCenter.Y, 0.);

        // Four irregular support rings. The shoulder and crown are offset
        // independently. Hull triangulation rejects buried support points.
        TArray<FVector> Points;
        auto Ring = [&](int32 N, double Z, double Rx, double Ry, double X, double Y,
                        double Angle, double Rise)
        {
            for (int32 I = 0; I < N; ++I)
            {
                const double A = Angle + (2. * UE_DOUBLE_PI * I / N)
                    + .11 * FMath::Sin(2.7 * I + Angle);
                const double R = 1. + .085 * FMath::Cos(3. * A + .8);
                const double Depth = Z + Rise * FMath::Sin(A + .4);
                Points.Emplace(Radius * (X + R * Rx * FMath::Cos(A)),
                    Radius * (Y + R * Ry * FMath::Sin(A)), Height * Depth);
            }
        };
        if (Form==EShape::Block)
        {
            // Broken block with a broad foot, heavy shoulder and slanted cap.
            Ring(7, 0., .87, .78, 0., 0., .35, 0.);
            Ring(8, .26, 1.02, .97, .04, -.03, .14, .12);
            Ring(6, .72, .82, .76, .12, .09, .53, .16);
            Ring(4, .94, .46, .38, .04, .20, .31, .06);
        }
        else if (Form==EShape::Slab)
        {
            // Long, bedded slab with a narrow ridge and a chipped low end.
            Ring(6, 0., .69, 1.03, .03, -.06, .12, 0.);
            Ring(7, .19, .78, 1.36, -.04, 0., .45, .08);
            Ring(5, .61, .65, .99, -.18, -.12, .28, .23);
            Ring(3, .93, .26, .56, -.27, -.33, .85, .065);
        }
        else
        {
            // Skewed five-sided crystal with short asymmetric bevels.
            Ring(5, 0., .66, .76, 0., 0., .1, 0.);
            Ring(6, .21, .94, .90, .07, .01, .38, .065);
            Ring(5, .76, .81, .77, .23, -.22, .21, .12);
            Ring(3, .93, .41, .34, .33, -.36, .12, .065);
        }
        UE::Geometry::FConvexHull3d Hull;
        if (!Hull.Solve(Points.Num(), [&](int32 I) { return Points[I]; })) { return nullptr; }
        auto& Poly = Part.Poly;
        TArray<int32> Remap;
        Remap.Init(INDEX_NONE, Points.Num());
        double Top = 0.;
        for (const auto& Tri : Hull.GetTriangles())
        {
            for (int32 K = 0; K < 3; ++K)
            {
                const int32 Index = Tri[K];
                if (Remap[Index] == INDEX_NONE)
                {
                    Remap[Index] = Poly.V.Add(Points[Index]);
                    Top = FMath::Max(Top, Points[Index].Z);
                }
                Poly.I.Add(Remap[Index]);
            }
            Poly.TriSlot.Add(0);
        }
        if (Top <= 0. || Poly.V.Num() > CompoundGeometry::MaxVerticesPerPart ||
            !SliceGeometry::IsWatertight(Poly)) { return nullptr; }
        for (FVector& P : Poly.V) { P.Z *= Height / Top; }
        double Volume = SliceGeometry::Volume(Poly);
        if (Volume < 0.)
        {
            for (int32 I = 0; I < Poly.I.Num(); I += 3) { Swap(Poly.I[I+1], Poly.I[I+2]); }
            Volume = -Volume;
        }
        if (Volume <= 0.) { return nullptr; }
        const double Scale = FMath::Sqrt(TargetVolume / Volume);
        const FVector Centroid = SliceGeometry::Centroid(Poly);
        for (FVector& P : Poly.V)
        {
            P.X = (P.X - Centroid.X) * Scale;
            P.Y = (P.Y - Centroid.Y) * Scale;
            P += Base + TargetXY;
        }
        if (FitCm>0.)
        {
            FBox Box(ForceInit);
            for (const FVector& V : Poly.V) Box+=V;
            const double Width=FMath::Max(Box.GetSize().X,Box.GetSize().Y);
            if(!(Width>0.) || !(Profile.Density_kgm3>0.f) || !FMath::IsFinite(Profile.Density_kgm3) ||
                Profile.Phase!=EMaterialPhase::Solid || Profile.MaterialName!=Id) return nullptr;
            const FVector Pivot(Box.GetCenter().X,Box.GetCenter().Y,Box.Min.Z);
            for (FVector& V : Poly.V) V=Base+(V-Pivot)*(FitCm/Width);
            if (!(SliceGeometry::Volume(Poly)>0.)) return nullptr;
        }
        auto& Field = Shape.Fields.AddDefaulted_GetRef();
        Field.Origin = Base;
        Field.Axis = FVector::UpVector;
        Field.Family=Data->SliceFamily();
        auto& Entry = Field.Entries.AddDefaulted_GetRef();
        Entry.CatalogId = Id;
        Entry.Fraction = 1.f;
        Entry.Rho = Profile.Density_kgm3;
        Entry.Cp = Profile.HeatCapacity_JkgK;
        Entry.L = Profile.LatentHeatFusion_JPerKg;
        AActor* Body = MaterialLabSliceBody::SpawnCompoundPiece(&World, Shape, 0.);
        if (!Body) { return nullptr; }
        Body->Tags.Remove(TEXT("MaterialLabSlicePiece"));
        Body->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
        Body->Tags.Add(Id);
        const FVector Origin = Body->GetActorLocation();
        for (FVector& P : Part.Poly.V) { P -= Origin; }
        Field.Origin -= Origin;
        SliceRouter::RegisterCompound(Body, Shape);
        return Body;
    }
}

#if WITH_DEV_AUTOMATION_TESTS
AActor* TerraSyncSpawnTT5(UWorld& World, FVector Base)
{
    return StTerrainLabTargets::SpawnMineral(World,Base,TEXT("Copper"),37.f,50.f);
}
#endif

void AStTerrainLabGameMode::ActivateSpawnGrove(const FVector& PlayerLocation)
{
    if (bGroveActivated || !bRescueHeightLoaded || PlayerLocation.SizeSquared2D() > FMath::Square(1500.0))
    {
        return;
    }
    UWorld* WmsWorld = GetWorld();
    UZoneStateSubsystem* ZonesPre = WmsWorld ? WmsWorld->GetSubsystem<UZoneStateSubsystem>() : nullptr;
    const FName ZonePre = ZonesPre ? ZonesPre->ResolveZoneId() : NAME_None;
    UWmsCopperRuntimeSubsystem* Wms = UWmsCopperRuntimeSubsystem::Get(WmsWorld);
    bool bWmsZone = false;
    bool bWmsHadSnapshot = false;
    if (Wms && UWmsCopperRuntimeSubsystem::IsWmsEnabledByConfig() && !ZonePre.IsNone())
    {
        Wms->Poll(WmsWorld);
        if (Wms->IsActivationFailed())
        {
            UE_LOG(LogTemp, Error, TEXT("WMS-01C grove blocked: %s"), *Wms->GetLastError());
            return;
        }
        if (!Wms->IsActivationReady())
        {
            if (!Wms->IsActivationPending() && !Wms->IsWmsActiveForWorld(WmsWorld, ZonePre))
            {
                Wms->BeginActivation(WmsWorld, ZonePre, UWmsCopperRuntimeSubsystem::ConfiguredRootDir(), UWmsCopperRuntimeSubsystem::ConfiguredWorldId());
            }
            return; // async activation; retried on next tick
        }
        bWmsZone = Wms->IsWmsActiveForWorld(WmsWorld, ZonePre);
        bWmsHadSnapshot = Wms->HadDiskSnapshotOnActivation();
    }
    const auto* Plan=bWmsZone ? WmsDry::Find(TCHAR_TO_UTF8(*Wms->BoundWorldId())) : nullptr;
    if (FTerraWorldFrame::Get(WmsWorld))
    {
        if (!FTerraSystemLinks::Bind(WmsWorld))
        {
            UE_LOG(LogTemp,Error,TEXT("WORLD_LINK WGS/SPF input contract unavailable"));
            bGroveActivated=true;
            return;
        }
        Plan=&WmsDry::PlayPlan();
    }
    bGroveActivated = true;
    auto* Zones = GetWorld()->GetSubsystem<UZoneStateSubsystem>();
#if WITH_DEV_AUTOMATION_TESTS
    TerraSaveVisual::Configure(Zones);
#endif
    const FName ZoneId = Zones ? Zones->ResolveZoneId() : NAME_None;
    if (!ZoneId.IsNone() && !bWmsZone)
    {
        if (FTerraWorldFrame::Get(GetWorld())) Zones->bPersistStoneTargets = true;
        const auto Status = Zones->RestoreZoneEx(ZoneId);
        if (Status != UZoneStateSubsystem::EZoneLoadStatus::Loaded &&
            Status != UZoneStateSubsystem::EZoneLoadStatus::Missing)
        {
            UE_LOG(LogTemp, Warning, TEXT("AM02 grove blocked, slot %s status=%d"), *ZoneId.ToString(), int32(Status));
            return;
        }
    }
    // One small persistent set per world. Never respawn a burnt or cut source.
    struct FTarget { double X, Y; float Height, Radius; const TCHAR* Material; const TCHAR* StableId; double SideCm=0.; StTerrainLabTargets::EShape Form=StTerrainLabTargets::EShape::Crystal; };
    // Persist authored identity independently of array order and material changes.
    TArray<FTarget> Targets = {
        {620,-290,535,0,TEXT("Acacia"),TEXT("TT0_Acacia")},
        {1030,340,670,0,TEXT("Acacia"),TEXT("TT1_Acacia")},
        {1170,-610,445,0,TEXT("Acacia"),TEXT("TT2_Acacia")},
        {485,175,95,78,TEXT("Granite"),TEXT("TT3_Granite"),0.,StTerrainLabTargets::EShape::Block},
        {590,295,55,53,TEXT("Basalt"),TEXT("TT4_Basalt"),0.,StTerrainLabTargets::EShape::Slab},
        {365,-45,50,37,TEXT("Copper"),TEXT("TT5_Copper")}
    };
    if(Plan)
    {
        auto* RootTarget=Targets.FindByPredicate([](const FTarget& Item){return FName(Item.StableId)==TEXT("TT5_Copper");});
        if(!RootTarget) return;
        auto& Copper=*RootTarget;
        Copper.X=Plan->Xmm/10.;
        Copper.Y=Plan->Ymm/10.;
        Copper.SideCm=Plan->SideMm/10.;
    }
    const int32 Authored=Targets.Num();
    const WmsDry::FLabRoute* Route=nullptr;
    if(auto* Frame=FTerraWorldFrame::Get(WmsWorld); Frame && Frame->Links && !bWmsZone)
    {
        Route=&Frame->Links->LabRoute;
        for(const auto& Resource:Frame->Links->Resources)
            Targets.Add(FTarget{Resource.Xcm,Resource.Ycm,50.f,37.f,*Resource.Material,*Resource.Id,Resource.SideCm});
    }
    // GEN-2n ground cover: visual-only ISM in deterministic PATCHES of mixed
    // size and density (FRandomStream(1337) + the pure zone height, no global
    // state: two starts place identical instances). No hanging or sunk clumps:
    // the local slope across the footprint is measured and steep spots are
    // skipped. Clear corridors keep the lake approach and the aim line from the
    // spawn to every named target free. No physics, no tick, budget unchanged.
    FRandomStream Stream(1337);
    struct FPlant { const TCHAR* Name; int32 Count; float Height; float FootCm; float Width; const TCHAR* Material; int32 Variant; };
    const FPlant Plants[] = {
        {TEXT("SM_Fol_Grass_Clump_2"), 260, 26.f, 24.f, 2.30f, TEXT("MI_ST_GroveGrass"), 0},
        {TEXT("SM_Fol_Flower_Clump_1"), 56, 32.f, 26.f, 2.00f, TEXT("MI_ST_GroveFlower"), 1},
        {TEXT("SM_Fol_Bush_1"), 20, 76.f, 40.f, 3.20f, TEXT("MI_ST_GroveBush"), 2}
    };
    struct FStTerrainLabLane { FVector2D Start, End; };
    const FStTerrainLabLane Lanes[] = {
        {FVector2D(0., 0.), FVector2D(0., -26000.)}, // spawn -> lake approach
        {FVector2D(0., 0.), FVector2D(Targets[0].X, Targets[0].Y)},
        {FVector2D(0., 0.), FVector2D(Targets[1].X, Targets[1].Y)},
        {FVector2D(0., 0.), FVector2D(Targets[2].X, Targets[2].Y)},
        {FVector2D(0., 0.), FVector2D(Targets[3].X, Targets[3].Y)},
        {FVector2D(0., 0.), FVector2D(Targets[4].X, Targets[4].Y)},
        {FVector2D(0., 0.), FVector2D(Targets[5].X, Targets[5].Y)}
    };
    const auto StTerrainLabInLane = [&Lanes,&Targets,Authored,Route](const FVector2D& P, double HalfWidth)
    {
        if(Route && Route->Reserved(P,HalfWidth)) return true;
        // Keep additional WGS footprints clear without carving a corridor
        // through the whole grove for every resource in a large plan.
        for(int32 I=Authored;I<Targets.Num();++I)
        {
            const auto& T=Targets[I];
            const double R=HalfWidth+T.SideCm*.7071067811865476;
            if(FMath::Square(P.X-T.X)+FMath::Square(P.Y-T.Y)<R*R) return true;
        }
        for (const FStTerrainLabLane& Lane : Lanes)
        {
            const FVector2D AB = Lane.End - Lane.Start;
            const FVector2D AP = P - Lane.Start;
            const double Length2=AB.SizeSquared();
            const double T=Length2>0.?FMath::Clamp(FVector2D::DotProduct(AP,AB)/Length2,0.,1.):0.;
            if ((AP - AB * T).Size() < HalfWidth) { return true; }
        }
        return false;
    };
    // Patches: mixed radius (size) and weight (density). An instance picks its
    // patch by weight, so heavier patches hold more clumps.
    struct FStTerrainLabPatch { FVector2D Center; double Radius; double Weight; };
    FStTerrainLabPatch Patches[7];
    double WeightSum = 0.;
    for (FStTerrainLabPatch& Patch : Patches)
    {
        Patch.Center = FVector2D(Stream.FRandRange(400.f, 1140.f), Stream.FRandRange(-700.f, 700.f));
        Patch.Radius = Stream.FRandRange(90.f, 270.f);
        Patch.Weight = Stream.FRandRange(.5f, 1.5f);
        WeightSum += Patch.Weight;
    }
    // TERRALAB-VISUAL-1: ground cover uses the procedural low-poly grass mesh
    // shared with the world scatter and the two-sided cel foliage family; the
    // original StyleHex cards remain only as a no-render fallback.
    const int32 FoliageProfile = FMath::Clamp(TerraLabFoliageProfileCVar.GetValueOnGameThread(), 0, 2);
    static const float FoliageProfileScale[3] = {0.6f, 1.0f, 1.35f};
    const float DensityScale = FoliageProfileScale[FoliageProfile];
    for (const FPlant& Plant : Plants)
    {
        UStaticMesh* StyleGrass = StTerrain::StTerrainStyleGetOrBuildGrassVariant(Plant.Variant);
        const FString Path = FString::Printf(
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/%s.%s"),
            Plant.Name, Plant.Name);
        const bool bStyle = StyleGrass != nullptr && StyleGrass->GetBoundingBox().GetSize().Z > 0.;
        UStaticMesh* Asset = bStyle ? StyleGrass : LoadObject<UStaticMesh>(nullptr, *Path);
        UMaterialInterface* FoliageMat = nullptr;
        if (bStyle)
        {
            const FString MatPath = FString::Printf(
                TEXT("/Game/SangiusTerra/Materials/Visuals/%s.%s"), Plant.Material, Plant.Material);
            FoliageMat = LoadObject<UMaterialInterface>(nullptr, *MatPath);
        }
        if (!Asset || Asset->GetBoundingBox().GetSize().Z <= 0.) { continue; }
        auto* Batch = NewObject<UInstancedStaticMeshComponent>(TerrainWorld.Get());
        Batch->ComponentTags.Add(TEXT("TerraGroveCover"));
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetCastShadow(false);
        Batch->SetStaticMesh(Asset);
        if (FoliageMat) { Batch->SetMaterial(0, FoliageMat); }
        Batch->SetCullDistances(2800, 4000);
        Batch->RegisterComponent();
        TArray<FTransform> Instances;
        int32 Placed = 0;
        const int32 PlantCount = FMath::Max(1, FMath::RoundToInt(Plant.Count * DensityScale));
        for (int32 I=0; I<PlantCount; ++I)
        {
            // Weighted patch pick: deterministic, denser patches get more clumps.
            double Pick = Stream.FRandRange(0.f, WeightSum);
            const FStTerrainLabPatch* Patch = &Patches[0];
            for (const FStTerrainLabPatch& Candidate : Patches)
            {
                Pick -= Candidate.Weight;
                if (Pick <= 0.) { Patch = &Candidate; break; }
            }
            const double Angle = Stream.FRandRange(0.f, 2.f * PI);
            const double Rad = Patch->Radius * FMath::Sqrt(Stream.FRand());
            const FVector2D P = Patch->Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Rad;
            if (P.X < 320. || P.X > 1190. || FMath::Abs(P.Y) > 765.) { continue; } // outside the grove band
            if (StTerrainLabInLane(P, 110.)) { continue; } // lake approach + aim lines
            const double Scale = Plant.Height * Stream.FRandRange(.6f,1.3f) / Asset->GetBoundingBox().GetSize().Z;
            // Slope guard across the footprint: a clump that would hang over one
            // edge or bury the other is skipped, never tilted or clamped.
            const double Zc = StTerrain::ZoneHeightM(RescueHeightCtx, P.X/100., P.Y/100.) * 100.;
            const double Zx = StTerrain::ZoneHeightM(RescueHeightCtx, (P.X+Plant.FootCm)/100., P.Y/100.) * 100.;
            const double Zy = StTerrain::ZoneHeightM(RescueHeightCtx, P.X/100., (P.Y+Plant.FootCm)/100.) * 100.;
            const double Zm = StTerrain::ZoneHeightM(RescueHeightCtx, (P.X-Plant.FootCm)/100., P.Y/100.) * 100.;
            const double Zn = StTerrain::ZoneHeightM(RescueHeightCtx, P.X/100., (P.Y-Plant.FootCm)/100.) * 100.;
            const double Drop = FMath::Max(FMath::Max(Zc, Zx), FMath::Max(FMath::Max(Zy, Zm), Zn))
                - FMath::Min(FMath::Min(Zc, Zx), FMath::Min(FMath::Min(Zy, Zm), Zn));
            if (Drop > 0.3 * Plant.FootCm + 1.) { continue; } // steep spot: skip the clump
            Instances.Emplace(FRotator(0., Stream.FRandRange(0.f,360.f), 0.),
                FVector(P.X, P.Y, Zc - Asset->GetBoundingBox().Min.Z * Scale), bStyle ? FVector(Scale * Plant.Width, Scale * Plant.Width, Scale) : FVector(Scale));
            ++Placed;
        }
        Batch->AddInstances(Instances, false, true, false);
        UE_LOG(LogTemp, Log, TEXT("TerraGrove %s placed %d of %d in %d patches"),
            Plant.Name, Placed, PlantCount, 7);
    }
    auto* TreeFrame=FTerraWorldFrame::Get(WmsWorld);
    // Use exactly the same resource positions as the ground-cover pass.
    for (const FTarget& T : Targets)
    {
        const FString TreeOrigin=(TreeFrame && T.Radius==0.f) ?
            FTerraWorldFrame::LabTreeOrigin(T.StableId):FString();
        if(!TreeOrigin.IsEmpty() && TreeFrame->LabTreeOrigins.Contains(TreeOrigin)) continue;
        if (!ZoneId.IsNone() && Zones->IsBodyDestroyed(ZoneId,FName(T.StableId))) continue;
        if (bWmsZone && bWmsHadSnapshot && FName(T.Material) == FName(TEXT("Copper"))) continue; // restored solely from disk envelope
        const double Xcm=T.X,Ycm=T.Y;
        const double Ground = StTerrain::ZoneHeightM(RescueHeightCtx, Xcm/100., Ycm/100.) * 100.;
        const FVector Base(Xcm,Ycm,Ground);
        const FName Id(T.Material);
        AActor* Body = T.Radius == 0.f
            ? MaterialLabSliceBody::SpawnProceduralTree(GetWorld(), Base, T.Height, Id, Id)
            : StTerrainLabTargets::SpawnMineral(*GetWorld(), Base, Id, T.Radius, T.Height, T.SideCm,T.Form);
        if (Body)
        {
            if (!ZoneId.IsNone()) Body->Tags.Add(FName(*FString::Printf(TEXT("ZBID:%s"), T.StableId)));
            if(!TreeOrigin.IsEmpty())
            {
                TreeFrame->LabTreeOrigins.Add(TreeOrigin);
                Body->Tags.AddUnique(FName(*TreeOrigin));
                Body->Tags.AddUnique(TEXT("ForestBody"));
                Body->Tags.AddUnique(TEXT("SliceConserveVolume"));
                Body->Tags.AddUnique(FName(*(FString(TEXT("ForestId:"))+T.StableId)));
            }
            const bool StoneMode = Zones && Zones->HasStoneTargets(ZoneId) && T.Radius > 0.f;
            if (!ZoneId.IsNone() && (Id == TEXT("Copper") || StoneMode)) Body->Tags.AddUnique(TEXT("SliceConserveVolume"));
            // Resolve the legacy uninitialized-energy sentinel at the final TT5
            // mass before the first snapshot, just as the restore path does.
            if (!TreeOrigin.IsEmpty() || StoneMode || (bWmsZone && !bWmsHadSnapshot && Id == TEXT("Copper")))
            {
                if (auto* InitialState=Body->FindComponentByClass<UMaterialStateComponent>())
                {
                    if (InitialState->Profile.InternalEnergy_J==0.f && InitialState->Profile.Temperature_K>0.f)
                        InitialState->ApplyHeatEnergy(0.f);
                }
            }
            Body->Tags.Add(TEXT("TerraTarget"));
            // Fehu and Isa opt in through the existing bounded world pass.
            Body->Tags.AddUnique(TEXT("RuneWorldThermalTarget"));
            Body->Tags.AddUnique(TEXT("RuneCatalogBody"));
            // TERRALAB-VISUAL-2: render-only selective outline stencil; no physics/collision change.
            TerraVisual::TerraVisualApplyOutlineStencil(Cast<UPrimitiveComponent>(Body->GetRootComponent()), true);
            for (auto* Part : Body->GetComponents())
                if (Part && Part->ComponentHasTag(TEXT("TreeCanopyOverlay")))
                    TerraVisual::TerraVisualApplyOutlineStencil(Cast<UPrimitiveComponent>(Part),true);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("TerraTarget spawn failed: %s (%s)"), T.Material,T.StableId);
            // Never acknowledge a partial activation as a writable world.
            if(TreeFrame) return;
        }
    }
    if (bWmsZone && Wms)
    {
        if (!Wms->ApplyActivationRestore(GetWorld()))
        {
            UE_LOG(LogTemp, Error, TEXT("WMS-01C unable to restore complete zone %s: %s"), *ZoneId.ToString(), *Wms->GetLastError());
            return;
        }
        if (!bWmsHadSnapshot && Zones) Zones->MarkSnapshotApplied(ZoneId);
    }
    else if (!ZoneId.IsNone() && !ZoneBodyRestore::ApplySavedBodies(GetWorld(), ZoneId))
    {
        UE_LOG(LogTemp, Error, TEXT("AM02 unable to restore complete zone %s"), *ZoneId.ToString());
        return;
    }
#if WITH_DEV_AUTOMATION_TESTS
    TerraSaveVisual::Start(GetWorld(), ZoneId);
#endif
}
