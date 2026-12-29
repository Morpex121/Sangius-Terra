#include "PolygonGameMode.h"

#include "TestRoomGameMode.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Data/MaterialData.h"
#include "Data/MaterialVisualResolver.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LevelStreamingDynamic.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Landscape.h"
#include "World/LandscapeAuthorHelper.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneCosmicPresentationComponent.h"
#include "Runes/RuneActiveBodyBudget.h"

namespace
{
    // Feature 10 helpers, Polygon* prefix (unity-blob: names are not isolated).
    // Minimal duplication of the PlayRoom spawn/wire idiom — PlayRoomGameMode.cpp
    // is sensitive (its gates pin the current geometry) and stays untouched.

    const TCHAR* PolygonMaterialPath = TEXT("/Game/SangiusTerra/Data/Materials");

    UStaticMesh* PolygonCubeMesh()
    {
        static UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        return Mesh;
    }

    // World-Z lift kept at 0: the Water Height MI override (LandscapeAuthorHelper)
    // is the primary lowland fix; no geometry shift needed.
    constexpr float PolygonWorldZOffset = 0.f;

    AActor* PolygonSpawnRootedActor(UWorld* World, const FVector& Location)
    {
        if (!World)
        {
            return nullptr;
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location + FVector(0, 0, PolygonWorldZOffset), FRotator::ZeroRotator, Params);
        if (!Actor)
        {
            return nullptr;
        }
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location + FVector(0, 0, PolygonWorldZOffset));
        return Actor;
    }

    AActor* PolygonSpawnBox(UWorld* World, const FVector& Center, const FVector& Size)
    {
        AActor* Actor = PolygonSpawnRootedActor(World, Center);
        UStaticMesh* Cube = PolygonCubeMesh();
        if (!Actor || !Cube)
        {
            return nullptr;
        }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetWorldScale3D(Size / 100.0f);
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Center + FVector(0, 0, PolygonWorldZOffset));
        return Actor;
    }

    // Data-driven visual (feature 11 resolver) with the playroom class-material
    // fallback, so a cube never shows the untextured engine default.
    void PolygonApplyVisual(AActor* Actor, UMaterialData* Data, EMaterialType Type)
    {
        if (!Actor)
        {
            return;
        }
        UStaticMeshComponent* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
        if (!Mesh)
        {
            return;
        }
        UMaterialInterface* Visual = Data
            ? UMaterialVisualResolver::Get().GetVisualMaterialForData(Data) : nullptr;
        if (!Visual)
        {
            const TCHAR* Path = nullptr;
            switch (Type)
            {
            case EMaterialType::Wood:
                Path = TEXT("/Game/Materials_TreeBark/Materials/Instances/MI_TreeBark_01.MI_TreeBark_01"); break;
            case EMaterialType::Metal:
                Path = TEXT("/Game/MetalMat/Materials/MI_MetallMat_Inst1.MI_MetallMat_Inst1"); break;
            case EMaterialType::Water:
                Path = TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake"); break;
            case EMaterialType::Stone:
                Path = TEXT("/Game/FreePack-RocksStylized/Materials/M_RocksStylized.M_RocksStylized"); break;
            // LOG-48 fix5: solid props whose type had no fallback showed the gray
            // engine Default Material checker. Give them our earthy/stone MIs so
            // no cube prop reads as untextured. Air stays material-less (volume).
            case EMaterialType::Soil:
            case EMaterialType::Fiber:
            case EMaterialType::Food:
                Path = TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_DirtGrassy01.MI_DirtGrassy01"); break;
            case EMaterialType::Flesh:
            case EMaterialType::Crystal:
                Path = TEXT("/Game/FreePack-RocksStylized/Materials/M_RocksStylized.M_RocksStylized"); break;
            default:
                break;
            }
            if (Path)
            {
                Visual = Cast<UMaterialInterface>(StaticLoadObject(
                    UMaterialInterface::StaticClass(), nullptr, Path));
            }
        }
        if (Visual)
        {
            Mesh->SetMaterial(0, Visual);
        }
    }

    // Live material state + presentation + cosmic + rune physics (playroom idiom).
    void PolygonWirePhysics(AActor* Actor, const FMaterialProfile& Profile, float MassKg,
                            bool bSimulate, EMaterialType Type)
    {
        if (!Actor)
        {
            return;
        }
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = Profile;
        if (MassKg > 0.f)
        {
            Material->MassKg = MassKg;
        }
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
        Actor->AddInstanceComponent(Presentation);
        Presentation->RegisterComponent();
        URuneCosmicPresentationComponent* Cosmic = NewObject<URuneCosmicPresentationComponent>(Actor);
        Actor->AddInstanceComponent(Cosmic);
        Cosmic->RegisterComponent();
        URunePhysicsComponent::AddToActor(Actor, Type, 0.5f);
        if (bSimulate)
        {
            if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
            {
                Prim->SetSimulatePhysics(true);
                if (UWorld* W = Actor->GetWorld())
                {
                    if (UGameInstance* GI = W->GetGameInstance())
                    {
                        if (URuneActiveBodyBudget* Budget = GI->GetSubsystem<URuneActiveBodyBudget>())
                        {
                            Budget->TryActivate(Prim);
                        }
                    }
                }
                // Feature 17: simulating bodies float/sink by density in tagged
                // water volumes (Archimedes). Non-simulating props never need it.
                URuneBuoyancyComponent::AddToActor(Actor);
            }
        }
    }

    void PolygonSetMaterialOverride(UStaticMeshComponent* MeshComp, const TCHAR* MaterialPath)
    {
        if (!MeshComp || !MaterialPath)
        {
            return;
        }
        if (UMaterialInterface* Mat = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr, MaterialPath)))
        {
            MeshComp->SetMaterial(0, Mat);
        }
    }

    // Feature 21 render culling for small far props (scatter/bushes): beyond the
    // cull distance they stop drawing; collision/interaction is unaffected.
    void PolygonSetPropCullDistance(AActor* Actor, float CullDistanceUU)
    {
        if (Actor)
        {
            if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
            {
                Prim->SetCullDistance(CullDistanceUU);
            }
        }
    }

    // Feature 21: floor-wide scatter avoids zone cores (dense placements there
    // already), the water footprints and the player spawn area.
    bool PolygonScatterBlocked(const FVector& P)
    {
        const FVector ForestC = APolygonGameMode::GetZoneCenter(EPolygonZone::Forest);
        const FVector GroundC = APolygonGameMode::GetZoneCenter(EPolygonZone::Ground);
        const FVector WaterC = APolygonGameMode::GetZoneCenter(EPolygonZone::Water);
        const FVector MountainC = APolygonGameMode::GetZoneCenter(EPolygonZone::Mountain);
        const FVector LavaC = APolygonGameMode::GetZoneCenter(EPolygonZone::Lava);
        const FVector PropsC = APolygonGameMode::GetZoneCenter(EPolygonZone::Props);
        if ((P - ForestC).Size2D() < 24000.f || (P - GroundC).Size2D() < 24000.f ||
            (P - MountainC).Size2D() < 18000.f || (P - LavaC).Size2D() < 12500.f ||
            (P - PropsC).Size2D() < 9000.f || P.Size2D() < 8000.f)
        {
            return true;
        }
        // Lake + river footprints (mirror the water block geometry).
        if (FMath::Abs(P.X - WaterC.X) < 12000.f && FMath::Abs(P.Y - WaterC.Y) < 9500.f)
        {
            return true;
        }
        if (FMath::Abs(P.X - (WaterC.X - 30000.f)) < 22000.f && FMath::Abs(P.Y - WaterC.Y) < 3500.f)
        {
            return true;
        }
        return false;
    }

    // Feature 21: DENSE continuous grass carpet via HISM (hierarchical ISM:
    // cluster-tree LOD + distance culling). ~300 uu (3 m) spacing over the whole
    // 2 km floor -> hundreds of thousands of instances in four quadrant actors;
    // SetCullDistances(15000, 30000) fades/culls far grass so only the near
    // 150-300 m renders (render-LOD half of the CANON §13 simulation levels).
    // RESEARCH NOTE: ISM/HISM instances cannot carry per-instance
    // UMaterialStateComponent/physics, so the carpet is visual-only: fire spread
    // is carried by the bounded flammable Prop_Grass subset spawned among it
    // (grid spacing < FireSpreadRadiusCm = 3000 uu in MaterialContactReactions.cpp,
    // so ignition chains across the subset). Instances cost no physics bodies.
    struct FPolygonCarpetExclusion
    {
        FVector2D Center;
        FVector2D Half;
    };

    AActor* PolygonGrassCarpet(UWorld* World, const FVector& Center, float HalfX, float HalfY,
                               float Spacing, int32 Seed,
                               const TArray<FPolygonCarpetExclusion>& Exclusions)
    {
        if (!World || Spacing <= 0.f || HalfX <= 0.f || HalfY <= 0.f)
        {
            return nullptr;
        }
        // Playtest "трава плоская со столбиками": StyleHex clumps are flat cards.
        // Advanced_Auto_Material 3D grass blades read as real grass; the green
        // CarpetGrassMat override below avoids the Nanite-gray MI_Adv_* issue.
        const TCHAR* PolygonCarpetGrass[] = {
            TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_Thin_B7_Low_Poly.SM_Grass_Thin_B7_Low_Poly"),
            TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_Thin_B7_Short.SM_Grass_Thin_B7_Short"),
            TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_Clump_A.SM_Grass_Clump_A"),
            TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_A_Low.SM_Grass_A_Low")};
        AActor* Actor = PolygonSpawnRootedActor(World, Center);
        if (!Actor)
        {
            return nullptr;
        }
        UHierarchicalInstancedStaticMeshComponent* PolygonCarpetComps[UE_ARRAY_COUNT(PolygonCarpetGrass)] = {};
        int32 PolygonCarpetCompCount = 0;
        // LOG-48 fix 3 (2026-11-28): keep each grass mesh's EMBEDDED foliage material.
        // The former MI_GrassPlain01 ground override lacked bUsedWithNanite, so the
        // Nanite blades fell back to the gray Default Material ("текстуры пропали").
        // The embedded masters (MM_Adv_Grass_Simple_Wind[_Demo], MM_adv_tri_tint_grass_v1)
        // now carry bUsedWithNanite=true (saved), so the 3D blades render their own grass.
        for (const TCHAR* MeshPath : PolygonCarpetGrass)
        {
            UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, MeshPath));
            if (!Mesh)
            {
                continue;
            }
            UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(Actor);
            HISM->SetStaticMesh(Mesh);
            HISM->SetMobility(EComponentMobility::Movable);
            HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            HISM->SetCastShadow(false); // dense carpet: the shadow pass is the big cost
            HISM->AttachToComponent(Actor->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
            Actor->AddInstanceComponent(HISM);
            HISM->RegisterComponent();
            // Distance culling: fade from 150 m, fully culled beyond 300 m.
            HISM->SetCullDistances(15000, 30000);
            PolygonCarpetComps[PolygonCarpetCompCount++] = HISM;
        }
        if (PolygonCarpetCompCount == 0)
        {
            Actor->Destroy();
            return nullptr;
        }
        // Jittered grid: non-stop coverage, no clump islands. Transforms are
        // batched per component and added with ONE AddInstances call each (one
        // cluster-tree build per component, not a rebuild per instance).
        FRandomStream PolygonCarpetStream(Seed);
        const int32 NX = FMath::Max(1, FMath::RoundToInt(HalfX * 2.f / Spacing));
        const int32 NY = FMath::Max(1, FMath::RoundToInt(HalfY * 2.f / Spacing));
        TArray<FTransform> PolygonCarpetBatch[UE_ARRAY_COUNT(PolygonCarpetGrass)];
        for (int32 I = 0; I < PolygonCarpetCompCount; ++I)
        {
            PolygonCarpetBatch[I].Reserve(NX * NY / PolygonCarpetCompCount + 1);
        }
        for (int32 IX = 0; IX < NX; ++IX)
        {
            for (int32 IY = 0; IY < NY; ++IY)
            {
                const float X = -HalfX + (IX + 0.5f) * (HalfX * 2.f / NX)
                    + PolygonCarpetStream.FRandRange(-Spacing * 0.3f, Spacing * 0.3f);
                const float Y = -HalfY + (IY + 0.5f) * (HalfY * 2.f / NY)
                    + PolygonCarpetStream.FRandRange(-Spacing * 0.3f, Spacing * 0.3f);
                // Keep water/lava/mountain footprints clear of grass.
                const FVector2D PolygonWorldXY(Center.X + X, Center.Y + Y);
                bool bPolygonExcluded = false;
                for (const FPolygonCarpetExclusion& Exclusion : Exclusions)
                {
                    if (FMath::Abs(PolygonWorldXY.X - Exclusion.Center.X) <= Exclusion.Half.X &&
                        FMath::Abs(PolygonWorldXY.Y - Exclusion.Center.Y) <= Exclusion.Half.Y)
                    {
                        bPolygonExcluded = true;
                        break;
                    }
                }
                if (bPolygonExcluded)
                {
                    continue;
                }
                const FTransform Instance(
                    FRotator(0.f, PolygonCarpetStream.FRandRange(0.f, 360.f), 0.f),
                    FVector(X, Y, 0.f),
                    FVector(PolygonCarpetStream.FRandRange(2.2f, 4.2f)));
                PolygonCarpetBatch[(IX + IY) % PolygonCarpetCompCount].Add(Instance);
            }
        }
        for (int32 I = 0; I < PolygonCarpetCompCount; ++I)
        {
            PolygonCarpetComps[I]->PreAllocateInstancesMemory(PolygonCarpetBatch[I].Num());
            PolygonCarpetComps[I]->AddInstances(PolygonCarpetBatch[I], false, false, false);
            PolygonCarpetComps[I]->BuildTreeIfOutdated(false, false);
        }
        return Actor;
    }

    // Feature 17: a water surface becomes a gameplay water volume — tagged for
    // buoyancy, overlap-only for physics bodies (so they enter the water instead
    // of resting on the surface), but still blocking Visibility/Camera so casts
    // can target it. The cast->water reaction (splash/steam/freeze) is enabled on
    // its presentation component.
    void PolygonWireWaterVolume(AActor* WaterActor)
    {
        if (!WaterActor)
        {
            return;
        }
        WaterActor->Tags.Add(URuneBuoyancyComponent::WaterVolumeTag);
        if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(WaterActor->GetRootComponent()))
        {
            Prim->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Prim->SetCollisionResponseToAllChannels(ECR_Overlap);
            Prim->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            Prim->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
        }
        if (UMaterialStatePresentationComponent* Presentation =
            WaterActor->FindComponentByClass<UMaterialStatePresentationComponent>())
        {
            Presentation->EnableWaterCastReaction();
        }
    }

    // Feature 17: Advanced_Auto_Material single-layer water. The river gets
    // directional flow, the lake gentle omnidirectional waves. RESEARCH NOTE:
    // MM_Adv_MM_Water_Single_Layer scrolls wave normals via Panner/Rotator
    // (WindSpeedVector vector, Flow Angle / SpeedX / SpeedY scalars) and has NO
    // flow-map texture input — a true per-pixel flow map would require editing
    // the pack master shader (out of scope). Directional panner control is the
    // feasible approximation; every parameter is existence-checked and a missing
    // one is skipped, never faked. M_Lake remains the fallback if the master is
    // absent.
    UMaterialInterface* PolygonMakeWaterVisual(bool bRiver)
    {
        UMaterialInterface* Master = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr,
            TEXT("/Game/Advanced_Auto_Material/Material_Water/MM_Adv_MM_Water_Single_Layer.MM_Adv_MM_Water_Single_Layer")));
        if (!Master)
        {
            return Cast<UMaterialInterface>(StaticLoadObject(
                UMaterialInterface::StaticClass(), nullptr,
                TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake")));
        }
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, GetTransientPackage());
        if (!MID)
        {
            return Master;
        }
        int32 Applied = 0;
        float ScalarValue = 0.f;
        FLinearColor VectorValue = FLinearColor::Black;
        if (MID->GetScalarParameterValue(FName(TEXT("Flow Angle")), ScalarValue))
        {
            // River flows along its strip (+X); lake waves drift diagonally.
            MID->SetScalarParameterValue(FName(TEXT("Flow Angle")), bRiver ? 0.f : 45.f);
            ++Applied;
        }
        if (MID->GetVectorParameterValue(FName(TEXT("WindSpeedVector")), VectorValue))
        {
            MID->SetVectorParameterValue(FName(TEXT("WindSpeedVector")),
                bRiver ? FLinearColor(30.f, 0.f, 0.f, 0.f) : FLinearColor(6.f, 6.f, 0.f, 0.f));
            ++Applied;
        }
        if (MID->GetScalarParameterValue(FName(TEXT("SpeedX")), ScalarValue))
        {
            MID->SetScalarParameterValue(FName(TEXT("SpeedX")), bRiver ? 20.f : 4.f);
            ++Applied;
        }
        if (MID->GetScalarParameterValue(FName(TEXT("SpeedY")), ScalarValue))
        {
            MID->SetScalarParameterValue(FName(TEXT("SpeedY")), bRiver ? 0.f : 4.f);
            ++Applied;
        }
        UE_LOG(LogTemp, Display, TEXT("PolygonMakeWaterVisual: %s, %d directional flow parameters applied"),
            bRiver ? TEXT("river") : TEXT("lake"), Applied);
        return MID;
    }

    // Imported-mesh prop; missing asset -> cube fallback with a class visual so
    // the prop (and its tags) still exists. Profile strictly from UMaterialData.
    AActor* PolygonMeshProp(UWorld* World, const TCHAR* MeshPath, const FVector& Center, float Scale,
                            UMaterialData* Data, EMaterialType Type, float MassKg, bool bSimulate,
                            const TCHAR* Tag, const TCHAR* MaterialPath = nullptr, float YawDegrees = 0.f)
    {
        if (!World || !Data)
        {
            return nullptr;
        }
        UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, MeshPath));
        const bool bCubeFallback = (Mesh == nullptr);
        if (!Mesh)
        {
            Mesh = PolygonCubeMesh();
        }
        AActor* Actor = PolygonSpawnRootedActor(World, Center);
        if (!Actor || !Mesh)
        {
            return nullptr;
        }
        UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(MeshComp);
        MeshComp->SetStaticMesh(Mesh);
        PolygonSetMaterialOverride(MeshComp, MaterialPath);
        MeshComp->SetWorldScale3D(FVector(Scale));
        MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
        if (!bSimulate)
        {
            if (UBodySetup* BodySetup = MeshComp->GetBodySetup())
            {
                BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
            }
        }
        MeshComp->RegisterComponent();
        if (!MaterialPath && bCubeFallback)
        {
            PolygonApplyVisual(Actor, Data, Type);
        }
        Actor->SetActorLocation(Center + FVector(0, 0, PolygonWorldZOffset));
        if (YawDegrees != 0.f)
        {
            Actor->SetActorRotation(FRotator(0.f, YawDegrees, 0.f));
        }
        PolygonWirePhysics(Actor, Data->ToProfile(), MassKg, bSimulate, Type);
        Actor->Tags.Add(FName(Tag));
        return Actor;
    }

    // Canonical cube prop (ground patches, water surfaces, bars, vessels, ice).
    AActor* PolygonBoxProp(UWorld* World, const FVector& Center, const FVector& Size,
                           UMaterialData* Data, EMaterialType Type, float MassKg, bool bSimulate,
                           const TCHAR* Tag, const TCHAR* MaterialPath = nullptr, bool bFrozen = false)
    {
        if (!World || !Data)
        {
            return nullptr;
        }
        AActor* Actor = PolygonSpawnBox(World, Center, Size);
        if (!Actor)
        {
            return nullptr;
        }
        FMaterialProfile Profile = Data->ToProfile();
        if (bFrozen)
        {
            Profile.Temperature_K = 273.f;
            Profile.Phase = EMaterialPhase::Solid;
        }
        PolygonWirePhysics(Actor, Profile, MassKg, bSimulate, Type);
        if (MaterialPath)
        {
            PolygonSetMaterialOverride(Actor->FindComponentByClass<UStaticMeshComponent>(), MaterialPath);
        }
        else
        {
            PolygonApplyVisual(Actor, Data, Type);
        }
        Actor->Tags.Add(FName(Tag));
        return Actor;
    }

    UMaterialData* PolygonLoadNamedMaterial(const TCHAR* Name)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        IAssetRegistry& Registry = Module.Get();
        if (!Registry.IsSearchAllAssets())
        {
            Registry.SearchAllAssets(true);
        }
        Registry.WaitForCompletion();
        TArray<FAssetData> Assets;
        Registry.GetAssetsByPath(FName(PolygonMaterialPath), Assets, true);
        for (const FAssetData& Asset : Assets)
        {
            if (Asset.GetClass() != UMaterialData::StaticClass())
            {
                continue;
            }
            UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
            if (Data && Data->MaterialId == FName(Name))
            {
                return Data;
            }
        }
        return nullptr;
    }

    bool PolygonLoadMaterials(TMap<EMaterialType, TObjectPtr<UMaterialData>>& OutMaterials)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        IAssetRegistry& Registry = Module.Get();
        if (!Registry.IsSearchAllAssets())
        {
            Registry.SearchAllAssets(true);
        }
        Registry.WaitForCompletion();
        TArray<FAssetData> Assets;
        Registry.GetAssetsByPath(FName(PolygonMaterialPath), Assets, true);
        const EMaterialType Wanted[] = {
            EMaterialType::Stone, EMaterialType::Wood, EMaterialType::Metal, EMaterialType::Water};
        for (const FAssetData& Asset : Assets)
        {
            if (OutMaterials.Num() == 4)
            {
                break;
            }
            if (Asset.GetClass() != UMaterialData::StaticClass())
            {
                continue;
            }
            UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
            if (!Data)
            {
                continue;
            }
            for (EMaterialType Type : Wanted)
            {
                if (Data->MaterialType == Type && !OutMaterials.Contains(Type))
                {
                    OutMaterials.Add(Type, Data);
                    break;
                }
            }
        }
        if (OutMaterials.Num() != 4)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("PolygonLoadMaterials: %d/4 material classes found under %s"),
                OutMaterials.Num(), PolygonMaterialPath);
        }
        return OutMaterials.Num() == 4;
    }
}

FVector APolygonGameMode::GetZoneCenter(EPolygonZone Zone)
{
    // Feature 21: centers spread to ±600-800 m so the zones fill the 2 km floor
    // instead of huddling near the origin. Neighbouring placement radii still
    // leave >= 4000 uu gaps; every prop stays inside the ±100000 uu floor.
    switch (Zone)
    {
    case EPolygonZone::Forest:   return FVector(-70000.f, 60000.f, 0.f);
    case EPolygonZone::Ground:   return FVector(-70000.f, -60000.f, 0.f);
    case EPolygonZone::Water:    return FVector(65000.f, 55000.f, 0.f);
    case EPolygonZone::Mountain: return FVector(65000.f, -55000.f, 0.f);
    case EPolygonZone::Lava:     return FVector(0.f, -75000.f, 0.f);
    case EPolygonZone::Props:    return FVector(0.f, 75000.f, 0.f);
    default:                     return FVector::ZeroVector;
    }
}

FName APolygonGameMode::GetZoneTag(EPolygonZone Zone)
{
    switch (Zone)
    {
    case EPolygonZone::Forest:   return FName(TEXT("Zone_Forest"));
    case EPolygonZone::Ground:   return FName(TEXT("Zone_Ground"));
    case EPolygonZone::Water:    return FName(TEXT("Zone_Water"));
    case EPolygonZone::Mountain: return FName(TEXT("Zone_Mountain"));
    case EPolygonZone::Lava:     return FName(TEXT("Zone_Lava"));
    case EPolygonZone::Props:    return FName(TEXT("Zone_Props"));
    default:                     return NAME_None;
    }
}

float APolygonGameMode::GetZoneRadiusUU(EPolygonZone Zone)
{
    // Feature 21 owner-approved sizes: forest/ground 400x400 m (corner ~28284),
    // water covers the 200x150 m lake AND the 400 m river reach (river center
    // sits 30000 uu west of the lake center, far bank 50000 uu out), mountain
    // 300x300 m base, lava 200x200 m, props 150x150 m yard. The Props zone ALSO
    // scatters static props across the whole floor (Prop_Scatter) — those are
    // bounded by the floor, not by this yard radius.
    switch (Zone)
    {
    case EPolygonZone::Forest:   return 30000.f;
    case EPolygonZone::Ground:   return 30000.f;
    case EPolygonZone::Water:    return 52000.f;
    case EPolygonZone::Mountain: return 22000.f;
    case EPolygonZone::Lava:     return 15000.f;
    case EPolygonZone::Props:    return 12000.f;
    default:                     return ZoneRadiusUU;
    }
}

int32 APolygonGameMode::GetGrassCarpetInstanceCount() const
{
    int32 Count = 0;
    for (const TObjectPtr<AActor>& Carpet : GrassCarpets)
    {
        if (!Carpet)
        {
            continue;
        }
        TArray<UInstancedStaticMeshComponent*> ISMs;
        Carpet->GetComponents<UInstancedStaticMeshComponent>(ISMs);
        for (const UInstancedStaticMeshComponent* ISM : ISMs)
        {
            Count += ISM->GetInstanceCount();
        }
    }
    return Count;
}

APolygonGameMode::APolygonGameMode()
{
    DefaultPawnClass = ATestRoomPlayerCharacter::StaticClass();
}

void APolygonGameMode::BeginPlay()
{
    Super::BeginPlay();
    BuildPolygon();
}

UMaterialData* APolygonGameMode::GetMaterialData(EMaterialType Type) const
{
    return Materials.FindRef(Type);
}

bool APolygonGameMode::BuildPolygon()
{
    if (bPolygonBuilt)
    {
        return true;
    }
    UWorld* World = GetWorld();
    if (!World || !PolygonLoadMaterials(Materials))
    {
        return false;
    }
    UMaterialData* StoneData = Materials.FindRef(EMaterialType::Stone);
    UMaterialData* WoodData = Materials.FindRef(EMaterialType::Wood);
    UMaterialData* MetalData = Materials.FindRef(EMaterialType::Metal);
    UMaterialData* WaterData = Materials.FindRef(EMaterialType::Water);
    // Soil from the real Loam asset; Stone fallback keeps the zone buildable.
    UMaterialData* SoilData = PolygonLoadNamedMaterial(TEXT("Loam"));
    if (!SoilData)
    {
        SoilData = StoneData;
    }
    UMaterialData* IronData = PolygonLoadNamedMaterial(TEXT("Iron"));
    if (!IronData)
    {
        IronData = MetalData;
    }
    UMaterialData* CopperData = PolygonLoadNamedMaterial(TEXT("Copper"));
    if (!CopperData)
    {
        CopperData = IronData;
    }

    Floor = PolygonSpawnBox(World, FVector(0, 0, -50), FVector(PolygonSizeUU, PolygonSizeUU, 100));
    if (Floor)
    {
        Floor->Tags.Add(FName(TEXT("Indestructible")));
        Floor->Tags.Add(FName(TEXT("PolygonFloor")));
        // LOG-48 fix5 (P0-4): the authored Landscape is the visible ground (green
        // auto-blend lowlands / rock slopes). The box stays as the Indestructible
        // collision base UNDER the landscape but is hidden visually — its
        // MI_GrassPlain01 load fell back to the gray Default Material checker.
        Floor->SetActorHiddenInGame(true);
    }
    // LOG-48 fix5 (P0-4): the host map (L_TestRoom) ships a ~20 m default-material
    // cube pad at spawn (a plain AStaticMeshActor at the origin). Over the green
    // ground it read as a gray "box spawn platform". Hide it visually in the
    // polygon only; its collision stays. Our own props are plain AActor (not
    // AStaticMeshActor), so this never touches them.
    for (TActorIterator<AStaticMeshActor> PadIt(World); PadIt; ++PadIt)
    {
        AStaticMeshActor* Pad = *PadIt;
        if (!Pad) { continue; }
        const FVector PadLoc = Pad->GetActorLocation();
        if (FMath::Abs(PadLoc.X) < 5000.f && FMath::Abs(PadLoc.Y) < 5000.f
            && !Pad->ActorHasTag(FName(TEXT("PolygonFloor"))))
        {
            Pad->SetActorHiddenInGame(true);
        }
    }
    // LOG-48 fix5 (P0-4): host-map leftovers at spawn (BasicNPC cube, RuneVoxelBlock
    // clusters) ship with the engine WorldGridMaterial gray. Re-skin only their
    // gray/empty slots with our stone MI so no cube reads as untextured; tags,
    // collision and gameplay stay untouched. Our own props already carry
    // resolver/fallback visuals, so the name check never matches them.
    if (UMaterialInterface* StoneVisual = Cast<UMaterialInterface>(StaticLoadObject(
        UMaterialInterface::StaticClass(), nullptr,
        TEXT("/Game/FreePack-RocksStylized/Materials/M_RocksStylized.M_RocksStylized"))))
    {
        for (TActorIterator<AActor> GrayIt(World); GrayIt; ++GrayIt)
        {
            AActor* GrayActor = *GrayIt;
            if (!GrayActor || GrayActor->ActorHasTag(FName(TEXT("PolygonFloor")))) { continue; }
            const FVector GrayLoc = GrayActor->GetActorLocation();
            if (FMath::Abs(GrayLoc.X) >= 5000.f || FMath::Abs(GrayLoc.Y) >= 5000.f) { continue; }
            TArray<UStaticMeshComponent*> GrayMeshes;
            GrayActor->GetComponents<UStaticMeshComponent>(GrayMeshes);
            for (UStaticMeshComponent* GrayMesh : GrayMeshes)
            {
                if (!GrayMesh) { continue; }
                for (int32 Slot = 0; Slot < GrayMesh->GetNumMaterials(); ++Slot)
                {
                    UMaterialInterface* SlotMat = GrayMesh->GetMaterial(Slot);
                    const FName SlotName = SlotMat ? SlotMat->GetFName() : NAME_None;
                    if (!SlotMat || SlotName == FName(TEXT("WorldGridMaterial"))
                        || SlotName == FName(TEXT("DefaultMaterial")))
                    {
                        GrayMesh->SetMaterial(Slot, StoneVisual);
                    }
                }
            }
        }
    }
    // Phase E: integrate the authored Landscape (L_Landscape) as a sublevel over
    // the Indestructible box base; the main polygon's light/camera/GameMode render
    // it (isolated L_Landscape has no GameMode and captures black).
    bool bLandscapeLoaded = false;
    // LOG-48 fix5: the authored landscape geometry spans local 0..201600 uu
    // (bounds center 100800,100800). Shift the sublevel by -100800 XY so the
    // terrain centers on the polygon (±100000) instead of covering only the NE
    // quadrant; Z=-20 keeps the lowlands at ground level over the hidden box base.
    ULevelStreamingDynamic::LoadLevelInstance(
        World, TEXT("/Game/SangiusTerra/Maps/L_Landscape"), FVector(-100800, -100800, -20), FRotator::ZeroRotator, bLandscapeLoaded);
    // Phase D: once the sublevel is in, put a Soil/Loam ground profile on the
    // landscape actor (actor-level resolve) and refresh its material instances.
    TWeakObjectPtr<UWorld> WeakWorld(World);
    World->GetTimerManager().SetTimerForNextTick([WeakWorld]()
    {
        UWorld* W = WeakWorld.Get();
        if (!W) { return; }
        for (TActorIterator<ALandscape> It(W); It; ++It)
        {
            ALandscape* Land = *It;
            if (!Land) { continue; }
            Land->Tags.Add(FName(TEXT("PolygonFloor")));
            if (!Land->FindComponentByClass<UMaterialStateComponent>())
            {
                UMaterialStateComponent* Ground = NewObject<UMaterialStateComponent>(Land);
                if (UMaterialData* Loam = PolygonLoadNamedMaterial(TEXT("Loam")))
                {
                    Ground->Profile = Loam->ToProfile();
                }
                Land->AddInstanceComponent(Ground);
                Ground->RegisterComponent();
            }
            // AUTO-BLEND REWRITE: custom height/slope/dirt master (no weightmaps),
            // force-invalidate combination -> green lowlands / rock slopes reliably.
            ULandscapeAuthorHelper::ApplyAutoBlendToLandscape(W, Land);
            ULandscapeAuthorHelper::RefreshMaterialInstances(W, Land->LandscapeMaterial);
        }
    });
    // Terrain-layering: the Indestructible box is the base; on top scatter
    // SIMULATING soil/earth bodies (fracture-eligible) so gravity wells pull/tear
    // the ground itself, not just props. Floor stays Indestructible underneath.
    {
        FRandomStream SoilStream(9001);
        for (int32 i = 0; i < 24; ++i)
        {
            const FVector P(SoilStream.FRandRange(-90000.f, 90000.f), SoilStream.FRandRange(-90000.f, 90000.f), 40.f);
            AActor* Soil = PolygonBoxProp(World, P, FVector(300.f, 300.f, 60.f),
                SoilData, EMaterialType::Stone, 200.f, true, TEXT("Prop_Soil"));
            if (Soil) { Soil->Tags.Add(FName(TEXT("PolygonGround"))); }
        }
    }
    StartSpot = World->SpawnActor<APlayerStart>(FVector(0, 0, 100 + PolygonWorldZOffset), FRotator::ZeroRotator);
    if (StartSpot)
    {
        StartSpot->Tags.Add(FName(TEXT("PolygonStart")));
    }

    // Feature 21 target densities: ~2350 props (~1200 trees / 200 bushes /
    // 250 mountain rocks / ~130 lava rocks / ~200 props incl. ~150 floor-wide
    // scatter), bounded under the 2500 cap; the dense grass carpet itself is
    // instanced (HISM, hundreds of thousands of instances) in four actors.
    Props.Reserve(2500);
    auto AddProp = [&](EPolygonZone Zone, AActor* Actor, EMaterialType Type)
    {
        if (!Actor)
        {
            return;
        }
        Actor->Tags.Add(GetZoneTag(Zone));
        FPolygonProp Prop;
        Prop.Actor = Actor;
        Prop.Zone = Zone;
        Prop.Material = Type;
        const UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>();
        Prop.Profile = State ? State->Profile : FMaterialProfile();
        Props.Add(Prop);
    };

    // === FOREST (NW): Feature 21 — a REAL dense forest (400x400 m): ~1200
    // trees + dense undergrowth + continuous grass, all flammable Wood (Fehu
    // targets).
    // RESEARCH NOTE: the pack PCG spread graphs (Advanced_Auto_Material/PCG)
    // cannot run here — the PCG module is not a Game.Build.cs dependency and
    // PCG-spawned instances would miss the per-prop UMaterialData wiring, so
    // bounded deterministic mass static spawn is used instead (ANTI-LOOP).
    {
        const FVector C = GetZoneCenter(EPolygonZone::Forest);
        const TCHAR* PolygonForestTrees[] = {
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Birch_1.SM_Tree_Birch_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Birch_2.SM_Tree_Birch_2"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Broadleaf_1.SM_Tree_Broadleaf_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Broadleaf_2.SM_Tree_Broadleaf_2"),
            TEXT("/Game/HighPoly_Tree_Model/Meshes/SM_HP_Tree.SM_HP_Tree")};
        FRandomStream PolygonForestStream(20261124);
        // Feature 21 target: 400x400 m forest, ~1200 static flammable trees on a
        // jittered 36x34 grid (~11 m trunks; a strict 4-6 m grid would be 4-6k
        // actors — the dense look comes from 200 bushes + the continuous 3 m
        // grass carpet underneath). A small center clearing stays open for casts.
        int32 PolygonForestTreeIndex = 0;
        for (int32 IX = 0; IX < 36; ++IX)
        {
            for (int32 IY = 0; IY < 34; ++IY)
            {
                const FVector Offset(
                    -19500.f + IX * 1114.f + PolygonForestStream.FRandRange(-350.f, 350.f),
                    -19500.f + IY * 1182.f + PolygonForestStream.FRandRange(-350.f, 350.f), 0.f);
                if (Offset.Size2D() < 2500.f)
                {
                    continue;
                }
                // HP_Tree is already large; the stylized trees get 1.6..2.6 scale.
                const float Scale = (PolygonForestTreeIndex % 5 == 4) ? 1.0f : PolygonForestStream.FRandRange(1.6f, 2.6f);
                AddProp(EPolygonZone::Forest, PolygonMeshProp(World, PolygonForestTrees[PolygonForestTreeIndex % 5], C + Offset, Scale,
                    WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"), nullptr,
                    PolygonForestStream.FRandRange(0.f, 360.f)), EMaterialType::Wood);
                ++PolygonForestTreeIndex;
            }
        }
        // Dense undergrowth: 200 bushes (StyleHex + Advanced pack shrubs) spread
        // across the whole 400x400 m floor, not just the center rings. Far
        // bushes render-cull at 600 m (small props, cheap to drop at distance).
        const TCHAR* PolygonForestBushes[] = {
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_1.SM_Fol_Bush_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_2.SM_Fol_Bush_2"),
            TEXT("/Game/Advanced_Auto_Material/Models/Bushes/shrub_02/SM_shrub_02_a.SM_shrub_02_a"),
            TEXT("/Game/Advanced_Auto_Material/Models/Bushes/shrub_02/SM_shrub_02_b.SM_shrub_02_b")};
        for (int32 I = 0; I < 200; ++I)
        {
            const FVector Offset(PolygonForestStream.FRandRange(-19000.f, 19000.f),
                                 PolygonForestStream.FRandRange(-19000.f, 19000.f), 0.f);
            AActor* Bush = PolygonMeshProp(World, PolygonForestBushes[I % 4], C + Offset,
                PolygonForestStream.FRandRange(1.2f, 2.2f), WoodData, EMaterialType::Wood, 0.f, false,
                TEXT("Prop_Bush"), nullptr, PolygonForestStream.FRandRange(0.f, 360.f));
            PolygonSetPropCullDistance(Bush, 60000.f);
            AddProp(EPolygonZone::Forest, Bush, EMaterialType::Wood);
        }
        // Forest-floor flammable grass subset: 12x12 grid at 1400 uu spacing
        // (< FireSpreadRadiusCm 3000) so fire chains across it. The continuous
        // visual carpet is the HISM spawn below; these carry the phase state.
        const TCHAR* PolygonForestGrass[] = {
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_1.SM_Fol_Grass_Clump_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_2.SM_Fol_Grass_Clump_2"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_3.SM_Fol_Grass_Clump_3"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_4.SM_Fol_Grass_Clump_4"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_5.SM_Fol_Grass_Clump_5"),
            // Nanite fix: Advanced grass (Clump_A/Fat) renders Default Material
            // (Nanite mesh, material lacks bUsedWithNanite). Non-Nanite StyleHex
            // clumps instead; rotation repeats are fine, density unchanged.
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_2.SM_Fol_Grass_Clump_2"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_4.SM_Fol_Grass_Clump_4")};
        int32 PolygonForestGrassIndex = 0;
        for (int32 IX = 0; IX < 12; ++IX)
        {
            for (int32 IY = 0; IY < 12; ++IY)
            {
                const FVector Offset(-7700.f + IX * 1400.f + PolygonForestStream.FRandRange(-150.f, 150.f),
                                     -7700.f + IY * 1400.f + PolygonForestStream.FRandRange(-150.f, 150.f), 0.f);
                AddProp(EPolygonZone::Forest, PolygonMeshProp(World, PolygonForestGrass[PolygonForestGrassIndex % 7], C + Offset,
                    PolygonForestStream.FRandRange(2.5f, 4.5f), WoodData, EMaterialType::Wood, 0.f, false,
                    TEXT("Prop_Grass"), nullptr, PolygonForestStream.FRandRange(0.f, 360.f)), EMaterialType::Wood);
                ++PolygonForestGrassIndex;
            }
        }
        // Simulating logs stay: burnable movable Wood for Fehu/Gebo play.
        const TCHAR* Cylinder = TEXT("/Game/Materials_TreeBark/Meshes/SM_Cylinder.SM_Cylinder");
        AddProp(EPolygonZone::Forest, PolygonMeshProp(World, Cylinder, C + FVector(3000, 1000, 60), 1.2f, WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_Log")), EMaterialType::Wood);
        AddProp(EPolygonZone::Forest, PolygonMeshProp(World, Cylinder, C + FVector(-2000, -8000, 60), 1.0f, WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_Log")), EMaterialType::Wood);
    }

    // === GROUND (SW): grass/soil patches, Soil profile (Loam asset).
    {
        const FVector C = GetZoneCenter(EPolygonZone::Ground);
        const FVector Patch(9000, 9000, 20);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(-5000, -5000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/GrassMat/Materials/IM_GrassMat_Inst1.IM_GrassMat_Inst1")), EMaterialType::Soil);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(5000, -5000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_GrassPlain01.MI_GrassPlain01")), EMaterialType::Soil);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(-5000, 5000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_DirtGrassy01.MI_DirtGrassy01")), EMaterialType::Soil);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(5000, 5000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_GroundDirt01.MI_GroundDirt01")), EMaterialType::Soil);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(0, -11000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_ForestDeadLeaves01.MI_ForestDeadLeaves01")), EMaterialType::Soil);
        AddProp(EPolygonZone::Ground, PolygonBoxProp(World, C + FVector(0, 11000, 10), Patch, SoilData, EMaterialType::Soil, 0.f, false, TEXT("Prop_GroundPatch"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_GroundGravel01.MI_GroundGravel01")), EMaterialType::Soil);
        // Feature 21: the meadow wears a CONTINUOUS instanced grass carpet (HISM
        // spawn below). This 14x14 flammable subset (1800 uu spacing < the 3000
        // uu fire-spread radius) carries the phase state so fire crosses it.
        // Nanite fix: all six Advanced grass meshes (incl. the SM_Grass_A_Low
        // redirector -> Thin_B7_Low_Poly) are Nanite with materials missing
        // bUsedWithNanite -> Default Material gray. Non-Nanite StyleHex clumps
        // only; the 9-slot mesh rotation below is unchanged (feature 21 densifies
        // the grid to 14x14 at 1800 uu).
        const TCHAR* PolygonGroundGrass[] = {
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_2.SM_Fol_Grass_Clump_2"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_4.SM_Fol_Grass_Clump_4"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_1.SM_Fol_Grass_Clump_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_2.SM_Fol_Grass_Clump_2"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_3.SM_Fol_Grass_Clump_3"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_4.SM_Fol_Grass_Clump_4"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_1.SM_Fol_Grass_Clump_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_3.SM_Fol_Grass_Clump_3"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_5.SM_Fol_Grass_Clump_5")};
        FRandomStream PolygonGroundStream(424242);
        int32 PolygonGroundGrassIndex = 0;
        for (int32 IX = 0; IX < 14; ++IX)
        {
            for (int32 IY = 0; IY < 14; ++IY)
            {
                const FVector Offset(-11700.f + IX * 1800.f + PolygonGroundStream.FRandRange(-200.f, 200.f),
                                     -11700.f + IY * 1800.f + PolygonGroundStream.FRandRange(-200.f, 200.f), 0.f);
                AddProp(EPolygonZone::Ground, PolygonMeshProp(World, PolygonGroundGrass[PolygonGroundGrassIndex % 9], C + Offset,
                    PolygonGroundStream.FRandRange(2.5f, 5.5f), WoodData, EMaterialType::Wood, 0.f, false,
                    TEXT("Prop_Grass"), nullptr, PolygonGroundStream.FRandRange(0.f, 360.f)), EMaterialType::Wood);
                ++PolygonGroundGrassIndex;
            }
        }
    }

    // === RIVER+LAKE (NE): water surfaces (Water, freezable) + stone basin.
    // Feature 17: gameplay volumes (buoyancy/cast reaction) + Advanced_Auto_Material
    // directional-flow visual; M_Lake stays the fallback if the master is absent.
    // Feature 21 WaterBody hookup: the stock Water plugin is NOT enabled in
    // Game.uproject yet (the fluid writer owns that switch and Build.cs). Until
    // then the lake/river stay tagged FluidWaterVolume box surfaces — the exact
    // contract URuneBuoyancyComponent (and the future shallow-water subsystem)
    // reads. When the plugin lands, AWaterBodyLake/AWaterBodyRiver can wrap these
    // same footprints (lake center C, 20000x15000 uu; river center C-30000 X,
    // 40000x3000 uu, +X flow); the tagged volumes keep buoyancy unchanged.
    {
        const FVector C = GetZoneCenter(EPolygonZone::Water);
        const TCHAR* LakeMat = TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake");
        // Feature 21 target: river 400 m x 30 m flowing strip (+X flow direction)
        // reaching the lake's west rim gap; lake 200x150 m (3 ha) water mirror.
        AActor* RiverSurface = PolygonBoxProp(World, C + FVector(-30000, 0, 25), FVector(40000, 3000, 40), WaterData, EMaterialType::Water, 0.f, false, TEXT("Prop_WaterSurface"), LakeMat);
        AddProp(EPolygonZone::Water, RiverSurface, EMaterialType::Water);
        if (RiverSurface)
        {
            RiverSurface->Tags.Add(FName(TEXT("Prop_River")));
        }
        AActor* LakeSurface = PolygonBoxProp(World, C + FVector(0, 0, 30), FVector(20000, 15000, 60), WaterData, EMaterialType::Water, 0.f, false, TEXT("Prop_WaterSurface"), LakeMat);
        AddProp(EPolygonZone::Water, LakeSurface, EMaterialType::Water);
        if (LakeSurface)
        {
            LakeSurface->Tags.Add(FName(TEXT("Prop_Lake")));
        }
        // Feature 17: gameplay water volumes (buoyancy + cast reaction) and the
        // Advanced_Auto_Material directional-flow visual (river vs lake).
        PolygonWireWaterVolume(RiverSurface);
        PolygonWireWaterVolume(LakeSurface);
        if (RiverSurface)
        {
            if (UMaterialInterface* RiverVisual = PolygonMakeWaterVisual(true))
            {
                if (UStaticMeshComponent* RiverMesh = RiverSurface->FindComponentByClass<UStaticMeshComponent>())
                {
                    RiverMesh->SetMaterial(0, RiverVisual);
                }
            }
        }
        if (LakeSurface)
        {
            if (UMaterialInterface* LakeVisual = PolygonMakeWaterVisual(false))
            {
                if (UStaticMeshComponent* LakeMesh = LakeSurface->FindComponentByClass<UStaticMeshComponent>())
                {
                    LakeMesh->SetMaterial(0, LakeVisual);
                }
            }
        }
        // Basin + rims sized for the 20000x15000 uu mirror.
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(0, 0, 5), FVector(21000, 16000, 20), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(0, 7700, 40), FVector(21000, 400, 80), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(0, -7700, 40), FVector(21000, 400, 80), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
        // West rim is split so the 3000 uu river strip flows in through a gap.
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(-10200, -4650, 40), FVector(400, 5700, 80), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(-10200, 4650, 40), FVector(400, 5700, 80), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
        AddProp(EPolygonZone::Water, PolygonBoxProp(World, C + FVector(10200, 0, 40), FVector(400, 15400, 80), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LakeBasin")), EMaterialType::Stone);
    }

    // === MOUNTAIN (SE): Feature 21 — a FULL mountain assembled from OUR rock
    // meshes (Rock_Collection_04, IcelandicRock, FreePack-RocksStylized,
    // Advanced_Auto_Material Boulders/Rocks, StyleHex stones): a tiered massif,
    // Stone profiles, walkable (complex-as-simple). NOT the removed CliffTowers.
    // A few simulating stones at the foot feed Gebo wells (bounded bodies);
    // Icelandic PBR rock fractures to shards.
    {
        const FVector C = GetZoneCenter(EPolygonZone::Mountain);
        // Feature 17 terrain note: the landscape master is landscape-only and a
        // real ALandscape heightmap needs editor-only APIs; the pack TRIPLANAR
        // mountain instance works on static meshes, so the massif wears it.
        const TCHAR* PolygonTriplanarTerrainMat = TEXT("/Game/Advanced_Auto_Material/Material_Triplanar/MI_Adv_MM_triplanar_25_Mountain.MI_Adv_MM_triplanar_25_Mountain");
        // Our data-driven rock (MI_ST Granite/Basalt), NOT the white triplanar snow
        // or pale embedded materials. Nanite meshes (Adv boulders / Icelandic) are
        // excluded from the table: MI_ST lacks bUsedWithNanite and would render gray.
        struct FPolygonMountainRock { const TCHAR* Mesh; const TCHAR* Material; };
        const FPolygonMountainRock PolygonMountainRocks[] = {
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_01/StaticMeshes/SM_Rock_01.SM_Rock_01"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_02/StaticMeshes/SM_Rock_02.SM_Rock_02"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_03/StaticMeshes/SM_Rock_03.SM_Rock_03"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_04/StaticMeshes/SM_Rock_04.SM_Rock_04"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_05/StaticMeshes/SM_Rock_05.SM_Rock_05"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_06/StaticMeshes/SM_Rock_06.SM_Rock_06"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/Rock_Collection_04/Meshes/Rock_07/StaticMeshes/SM_Rock_07.SM_Rock_07"), PolygonTriplanarTerrainMat },
            { TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01"), nullptr },
            { TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_04.SM_Rock_04"), nullptr },
            { TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_Boulder_1.SM_Stone_Boulder_1"), nullptr }};
        const int32 PolygonMountainRockCount = UE_ARRAY_COUNT(PolygonMountainRocks);
        // Feature 21 target: 300x300 m base, ~150 m (15000 uu) tall massif —
        // 246 static rocks in six tiers (+4 simulating foot stones = 250).
        struct FPolygonMountainTier { int32 Count; float Radius; float Height; float ScaleMin; float ScaleMax; };
        const FPolygonMountainTier PolygonMountainTiers[] = {
            { 70, 15000.f, 0.f, 9.0f, 13.0f },
            { 55, 11500.f, 3000.f, 8.0f, 12.0f },
            { 45, 8500.f, 6000.f, 7.0f, 11.0f },
            { 35, 5500.f, 9000.f, 6.0f, 10.0f },
            { 25, 3000.f, 12000.f, 5.0f, 9.0f },
            { 16, 1000.f, 14000.f, 5.0f, 8.0f }};
        FRandomStream PolygonMountainStream(777);
        int32 PolygonMountainRockIndex = 0;
        for (const FPolygonMountainTier& Tier : PolygonMountainTiers)
        {
            for (int32 I = 0; I < Tier.Count; ++I)
            {
                const float Angle = I * (360.f / Tier.Count) + PolygonMountainStream.FRandRange(-12.f, 12.f);
                const float Radius = Tier.Radius + PolygonMountainStream.FRandRange(-500.f, 500.f);
                const FVector Offset(FMath::Cos(FMath::DegreesToRadians(Angle)) * Radius,
                                     FMath::Sin(FMath::DegreesToRadians(Angle)) * Radius, Tier.Height);
                const FPolygonMountainRock& Rock = PolygonMountainRocks[PolygonMountainRockIndex % PolygonMountainRockCount];
                ++PolygonMountainRockIndex;
                AActor* MountainRock = PolygonMeshProp(World, Rock.Mesh, C + Offset,
                    PolygonMountainStream.FRandRange(Tier.ScaleMin, Tier.ScaleMax), StoneData, EMaterialType::Stone,
                    400.f, false, TEXT("Prop_Stone"), nullptr,
                    PolygonMountainStream.FRandRange(0.f, 360.f));
                // Keep each rock mesh embedded material (Rock_Collection / stylized
                // gray rock, Nanite-native). MI_ST albedo renders white and the
                // triplanar snow instance was the white massif; neither is used.
                AddProp(EPolygonZone::Mountain, MountainRock, EMaterialType::Stone);
            }
        }
        // Four simulating stones at the foot: Gebo targets, bounded body budget.
        const TCHAR* PolygonScatterStones[] = {
            TEXT("/Game/Rock_Collection_04/Meshes/Rock_03/StaticMeshes/SM_Rock_03.SM_Rock_03"),
            TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01"),
            TEXT("/Game/SangiusTerra/ImportedAssets/IcelandicRock/smtjei0k_tier_1/StaticMeshes/smtjei0k_tier_1.smtjei0k_tier_1"),
            TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_2.SM_Stone_2")};
        for (int32 I = 0; I < 4; ++I)
        {
            const float Angle = 45.f + I * 90.f;
            const FVector Offset(FMath::Cos(FMath::DegreesToRadians(Angle)) * 10500.f,
                                 FMath::Sin(FMath::DegreesToRadians(Angle)) * 10500.f, 80.f);
            AActor* FootStone = PolygonMeshProp(World, PolygonScatterStones[I], C + Offset,
                2.0f + I * 0.3f, StoneData, EMaterialType::Stone, 150.f + I * 40.f, true, TEXT("Prop_Stone"),
                nullptr);
            AddProp(EPolygonZone::Mountain, FootStone, EMaterialType::Stone);
        }
    }

    // === LAVA (S): glowing LavaRock meshes, Stone profile hot/molten demo.
    // Basalt asset (Fire affinity, real melt point); the first registry Stone
    // asset may be an ore with t_melt=0, so heat is floored at the canonical
    // lava temperature (MakeLavaProfile, 1200 K) — never inline physics above it.
    {
        const FVector C = GetZoneCenter(EPolygonZone::Lava);
        const TCHAR* LavaMat = TEXT("/Game/SangiusTerra/Materials/Visuals/MI_Lava_Magma.MI_Lava_Magma");
        UMaterialData* LavaData = PolygonLoadNamedMaterial(TEXT("Basalt"));
        if (!LavaData)
        {
            LavaData = StoneData;
        }
        constexpr float PolygonLavaFloorK = 1200.f;
        auto HeatProp = [&](AActor* Actor, bool bMolten) -> AActor*
        {
            if (Actor)
            {
                if (UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>())
                {
                    const float MeltK = State->Profile.MeltingPoint_K;
                    State->Profile.Temperature_K = bMolten
                        ? FMath::Max(MeltK, PolygonLavaFloorK) + 100.f
                        : 700.f; // spires stay below incandescence: dark rock, not glowing bones
                    if (bMolten)
                    {
                        State->Profile.Phase = EMaterialPhase::Liquid;
                        State->Profile.SolidFraction = 0.f;
                    }
                }
            }
            return Actor;
        };
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_1.SM_Lava_Rock_1"), C + FVector(-4000, 2000, 70), 2.0f, LavaData, EMaterialType::Stone, 180.f, true, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_3.SM_Lava_Rock_3"), C + FVector(4000, -2000, 70), 2.5f, LavaData, EMaterialType::Stone, 260.f, false, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_10.SM_Lava_Rock_10"), C + FVector(-6000, -4000, 70), 2.0f, LavaData, EMaterialType::Stone, 200.f, true, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_11.SM_Lava_Rock_11"), C + FVector(6000, 4000, 70), 3.0f, LavaData, EMaterialType::Stone, 320.f, false, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Clustered_Lava_Rock_2.SM_Clustered_Lava_Rock_2"), C + FVector(0, 6000, 80), 2.5f, LavaData, EMaterialType::Stone, 240.f, true, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World, TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Arch_Rock_1.SM_Lava_Arch_Rock_1"), C + FVector(0, -6000, 80), 3.0f, LavaData, EMaterialType::Stone, 400.f, false, TEXT("Prop_LavaRock"), nullptr), false), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonBoxProp(World, C + FVector(0, 0, 15), FVector(6000, 6000, 30), LavaData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LavaPool"), LavaMat), true), EMaterialType::Stone);
        // Feature 21 target: ~120+ lava rocks over the 200x200 m field. Static
        // hot basalt on a jittered 14x10 grid (pool footprint kept clear).
        const TCHAR* PolygonLavaScatter[] = {
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_1.SM_Lava_Rock_1"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_3.SM_Lava_Rock_3"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_10.SM_Lava_Rock_10"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_11.SM_Lava_Rock_11"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_17.SM_Lava_Rock_17"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_19.SM_Lava_Rock_19"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Clustered_Lava_Rock_4.SM_Clustered_Lava_Rock_4"),
            TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Pillar_Rock_2.SM_Lava_Pillar_Rock_2")};
        FRandomStream PolygonLavaStream(1200);
        int32 PolygonLavaScatterIndex = 0;
        for (int32 IX = 0; IX < 14; ++IX)
        {
            for (int32 IY = 0; IY < 10; ++IY)
            {
                const FVector Offset(-9000.f + IX * 1385.f + PolygonLavaStream.FRandRange(-300.f, 300.f),
                                     -9000.f + IY * 2000.f + PolygonLavaStream.FRandRange(-300.f, 300.f), 70.f);
                if (Offset.Size2D() < 3200.f)
                {
                    continue;
                }
                AddProp(EPolygonZone::Lava, HeatProp(PolygonMeshProp(World,
                    PolygonLavaScatter[PolygonLavaScatterIndex % UE_ARRAY_COUNT(PolygonLavaScatter)], C + Offset,
                    PolygonLavaStream.FRandRange(1.2f, 2.6f), LavaData, EMaterialType::Stone,
                    150.f + PolygonLavaStream.FRandRange(0.f, 150.f), false, TEXT("Prop_LavaRock"), nullptr,
                    PolygonLavaStream.FRandRange(0.f, 360.f)), false), EMaterialType::Stone);
                ++PolygonLavaScatterIndex;
            }
        }
        // Molten flow strips radiating from the pool (liquid, above melt point).
        AddProp(EPolygonZone::Lava, HeatProp(PolygonBoxProp(World, C + FVector(5500, 0, 12), FVector(7000, 1200, 24), LavaData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LavaFlow"), LavaMat), true), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonBoxProp(World, C + FVector(-5500, 2500, 12), FVector(7000, 1200, 24), LavaData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LavaFlow"), LavaMat), true), EMaterialType::Stone);
        AddProp(EPolygonZone::Lava, HeatProp(PolygonBoxProp(World, C + FVector(0, -5500, 12), FVector(1200, 7000, 24), LavaData, EMaterialType::Stone, 0.f, false, TEXT("Prop_LavaFlow"), LavaMat), true), EMaterialType::Stone);
    }

    // === PROPS (N): canonical interact set for all schools + a short parkour line.
    {
        const FVector C = GetZoneCenter(EPolygonZone::Props);
        const TCHAR* Cylinder = TEXT("/Game/Materials_TreeBark/Meshes/SM_Cylinder.SM_Cylinder");
        const TCHAR* LakeMat = TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake");
        AddProp(EPolygonZone::Props, PolygonMeshProp(World, Cylinder, C + FVector(-3000, -2000, 50), 2.0f, WoodData, EMaterialType::Wood, 50.f, false, TEXT("Prop_WoodCrate")), EMaterialType::Wood);
        AddProp(EPolygonZone::Props, PolygonMeshProp(World, Cylinder, C + FVector(-1500, -2000, 50), 1.5f, WoodData, EMaterialType::Wood, 30.f, true, TEXT("Prop_WoodCrate")), EMaterialType::Wood);
        AddProp(EPolygonZone::Props, PolygonMeshProp(World, Cylinder, C + FVector(1500, -2000, 60), 1.2f, WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_Log")), EMaterialType::Wood);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(3000, -2000, 20), FVector(4, 4, 30), IronData, EMaterialType::Metal, 0.012f, true, TEXT("Prop_Nail")), EMaterialType::Metal);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(3500, -2000, 30), FVector(10, 10, 60), IronData, EMaterialType::Metal, 1.0f, true, TEXT("Prop_Bar")), EMaterialType::Metal);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(4000, -2000, 10), FVector(30, 30, 4), CopperData, EMaterialType::Metal, 0.2f, true, TEXT("Prop_CopperPlate")), EMaterialType::Metal);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(4500, -2000, 30), FVector(20, 20, 30), WaterData, EMaterialType::Water, 0.15f, true, TEXT("Prop_Vessel")), EMaterialType::Water);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(-4500, 0, 50), FVector(100, 100, 100), WaterData, EMaterialType::Water, 100.f, true, TEXT("Prop_WaterCrate"), LakeMat), EMaterialType::Water);
        AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(5000, 0, 5), FVector(60, 60, 10), WaterData, EMaterialType::Water, 0.f, false, TEXT("Prop_IceTile"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_Ice01.MI_Ice01"), true), EMaterialType::Water);
        for (int32 I = 0; I < 5; ++I)
        {
            const float HeightCm = 50.f + I * 100.f;
            AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + FVector(-6000.f + I * 900.f, 3000.f, HeightCm - 10.f), FVector(80, 80, 20), StoneData, EMaterialType::Stone, 0.f, false, TEXT("ParkourCube")), EMaterialType::Stone);
        }
        // Feature 21 target: ~50 varied interact props in the 150x150 m yard —
        // 36 more crates/bars/plates/vessels/blocks on a 9x4 grid. Only every
        // 12th crate simulates; the rest stay static (body budget).
        for (int32 I = 0; I < 36; ++I)
        {
            const FVector P(-6000.f + (I % 9) * 1500.f, 1000.f + (I / 9) * 1600.f, 0.f);
            switch (I % 6)
            {
            case 0:
                AddProp(EPolygonZone::Props, PolygonMeshProp(World, Cylinder, C + P + FVector(0, 0, 50), 1.3f, WoodData, EMaterialType::Wood, 40.f, false, TEXT("Prop_WoodCrate")), EMaterialType::Wood);
                break;
            case 1:
                AddProp(EPolygonZone::Props, PolygonMeshProp(World, Cylinder, C + P + FVector(0, 0, 50), 1.0f, WoodData, EMaterialType::Wood, 30.f, I % 12 == 1, TEXT("Prop_WoodCrate")), EMaterialType::Wood);
                break;
            case 2:
                AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + P + FVector(0, 0, 30), FVector(10, 10, 60), IronData, EMaterialType::Metal, 1.0f, false, TEXT("Prop_Bar")), EMaterialType::Metal);
                break;
            case 3:
                AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + P + FVector(0, 0, 5), FVector(30, 30, 4), CopperData, EMaterialType::Metal, 0.2f, false, TEXT("Prop_CopperPlate")), EMaterialType::Metal);
                break;
            case 4:
                AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + P + FVector(0, 0, 15), FVector(20, 20, 30), WaterData, EMaterialType::Water, 0.15f, false, TEXT("Prop_Vessel")), EMaterialType::Water);
                break;
            default:
                AddProp(EPolygonZone::Props, PolygonBoxProp(World, C + P + FVector(0, 0, 30), FVector(60, 60, 60), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_StoneBlock")), EMaterialType::Stone);
                break;
            }
        }
        // Feature 21: ~150 varied STATIC props scattered across the whole 2 km
        // floor (not just the yard). Sim-LOD: far props never simulate — only the
        // near yard carries live bodies — and they render-cull at 600 m.
        const TCHAR* PolygonScatterBush = TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_1.SM_Fol_Bush_1");
        FRandomStream PolygonScatterStream(90210);
        int32 PolygonScatterIndex = 0;
        for (int32 IX = 0; IX < 14; ++IX)
        {
            for (int32 IY = 0; IY < 13; ++IY)
            {
                const FVector P(-88000.f + IX * 13538.f + PolygonScatterStream.FRandRange(-2500.f, 2500.f),
                                -88000.f + IY * 14667.f + PolygonScatterStream.FRandRange(-2500.f, 2500.f), 0.f);
                if (PolygonScatterBlocked(P))
                {
                    continue;
                }
                AActor* Scatter = nullptr;
                EMaterialType ScatterType = EMaterialType::Stone;
                switch (PolygonScatterIndex % 6)
                {
                case 0:
                    Scatter = PolygonMeshProp(World, Cylinder, P + FVector(0, 0, 50), 1.3f, WoodData, EMaterialType::Wood, 40.f, false, TEXT("Prop_WoodCrate"));
                    ScatterType = EMaterialType::Wood;
                    break;
                case 1:
                    Scatter = PolygonBoxProp(World, P + FVector(0, 0, 30), FVector(60, 60, 60), StoneData, EMaterialType::Stone, 0.f, false, TEXT("Prop_StoneBlock"));
                    break;
                case 2:
                    Scatter = PolygonBoxProp(World, P + FVector(0, 0, 30), FVector(10, 10, 60), IronData, EMaterialType::Metal, 1.0f, false, TEXT("Prop_Bar"));
                    ScatterType = EMaterialType::Metal;
                    break;
                case 3:
                    Scatter = PolygonBoxProp(World, P + FVector(0, 0, 5), FVector(30, 30, 4), CopperData, EMaterialType::Metal, 0.2f, false, TEXT("Prop_CopperPlate"));
                    ScatterType = EMaterialType::Metal;
                    break;
                case 4:
                    Scatter = PolygonBoxProp(World, P + FVector(0, 0, 15), FVector(20, 20, 30), WaterData, EMaterialType::Water, 0.15f, false, TEXT("Prop_Vessel"));
                    ScatterType = EMaterialType::Water;
                    break;
                default:
                    Scatter = PolygonMeshProp(World, PolygonScatterBush, P, 1.5f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Bush"), nullptr, PolygonScatterStream.FRandRange(0.f, 360.f));
                    ScatterType = EMaterialType::Wood;
                    break;
                }
                if (Scatter)
                {
                    Scatter->Tags.Add(FName(TEXT("Prop_Scatter")));
                    PolygonSetPropCullDistance(Scatter, 60000.f);
                }
                AddProp(EPolygonZone::Props, Scatter, ScatterType);
                ++PolygonScatterIndex;
            }
        }
    }

    // Feature 21: CONTINUOUS floor-wide grass carpet — four quadrant HISM actors
    // at ~300 uu (3 m) spacing cover the whole 2 km polygon (~420k instances,
    // 150-300 m cull). Water/lava/mountain footprints are excluded so grass never
    // pokes through the lake mirror, the lava pool or the massif. Visual-only:
    // the flammable Prop_Grass subsets above carry fire spread.
    auto PolygonAddCarpet = [&](AActor* Carpet, EPolygonZone Zone)
    {
        if (!Carpet)
        {
            return;
        }
        Carpet->Tags.Add(GetZoneTag(Zone));
        Carpet->Tags.Add(FName(TEXT("Prop_GrassCarpet")));
        GrassCarpets.Add(Carpet);
    };
    TArray<FPolygonCarpetExclusion> PolygonCarpetExclusions;
    const FVector PolygonWaterC = GetZoneCenter(EPolygonZone::Water);
    const FVector PolygonMountainC = GetZoneCenter(EPolygonZone::Mountain);
    const FVector PolygonLavaC = GetZoneCenter(EPolygonZone::Lava);
    PolygonCarpetExclusions.Add({ FVector2D(PolygonWaterC.X, PolygonWaterC.Y), FVector2D(10800.f, 8300.f) });            // lake mirror + rims
    PolygonCarpetExclusions.Add({ FVector2D(PolygonWaterC.X - 30000.f, PolygonWaterC.Y), FVector2D(20800.f, 2300.f) });  // river strip
    PolygonCarpetExclusions.Add({ FVector2D(PolygonMountainC.X, PolygonMountainC.Y), FVector2D(16500.f, 16500.f) });     // massif base
    PolygonCarpetExclusions.Add({ FVector2D(PolygonLavaC.X, PolygonLavaC.Y), FVector2D(10800.f, 10800.f) });             // lava field
    PolygonAddCarpet(PolygonGrassCarpet(World, FVector(-50000.f, 50000.f, 0.f), 50000.f, 50000.f, 600.f, 20261125, PolygonCarpetExclusions), EPolygonZone::Forest);
    PolygonAddCarpet(PolygonGrassCarpet(World, FVector(-50000.f, -50000.f, 0.f), 50000.f, 50000.f, 600.f, 424243, PolygonCarpetExclusions), EPolygonZone::Ground);
    PolygonAddCarpet(PolygonGrassCarpet(World, FVector(50000.f, 50000.f, 0.f), 50000.f, 50000.f, 600.f, 17001, PolygonCarpetExclusions), EPolygonZone::Water);
    PolygonAddCarpet(PolygonGrassCarpet(World, FVector(50000.f, -50000.f, 0.f), 50000.f, 50000.f, 600.f, 777001, PolygonCarpetExclusions), EPolygonZone::Mountain);
    UE_LOG(LogTemp, Display, TEXT("BuildPolygon: %d props, %d grass carpet instances (HISM, cull 150-300 m)"),
        Props.Num(), GetGrassCarpetInstanceCount());

    // SHOWCASE: small controlled-demo polygon adjacent (+250000,0), reusing the
    // same prop helpers/physics. Big polygon setup above is untouched.
    {
        const FVector SC(250000.f, 0.f, 0.f);
        auto ShowcaseTag = [](AActor* A) { if (A) { A->Tags.Add(FName(TEXT("Showcase"))); } };
        auto ShowcaseMat = [](AActor* A, const TCHAR* Path)
        {
            if (!A) { return; }
            if (UPrimitiveComponent* P = Cast<UPrimitiveComponent>(A->GetRootComponent()))
            {
                if (UMaterialInterface* M = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, Path)))
                { P->SetMaterial(0, M); }
            }
        };
        AActor* SFloor = PolygonSpawnBox(World, SC + FVector(0, 0, -50), FVector(20000.f, 20000.f, 100.f));
        if (SFloor)
        {
            SFloor->Tags.Add(FName(TEXT("Indestructible")));
            ShowcaseTag(SFloor);
            if (UPrimitiveComponent* P = Cast<UPrimitiveComponent>(SFloor->GetRootComponent()))
            {
                if (UMaterialInterface* G = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
                    TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_DirtGrassy01.MI_DirtGrassy01"))))
                { P->SetMaterial(0, G); }
            }
        }
        // Wood cluster (flammable) for fire+wind spread.
        for (int32 i = 0; i < 3; ++i)
        {
            AActor* W = PolygonBoxProp(World, SC + FVector(-6000.f + i * 1500.f, -4000.f, 100.f), FVector(200.f, 200.f, 200.f),
                WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_WoodCrate"));
            ShowcaseTag(W); AddProp(EPolygonZone::Props, W, EMaterialType::Wood);
            ShowcaseMat(W, TEXT("/Game/Materials_TreeBark/Materials/Instances/MI_TreeBark_01.MI_TreeBark_01"));
        }
        // Granite block: freeze -> thermal shock -> fracture.
        AActor* Stone = PolygonBoxProp(World, SC + FVector(0.f, 0.f, 100.f), FVector(300.f, 300.f, 200.f),
            StoneData, EMaterialType::Stone, 400.f, true, TEXT("Prop_Stone"));
        ShowcaseTag(Stone); AddProp(EPolygonZone::Props, Stone, EMaterialType::Stone);
        ShowcaseMat(Stone, TEXT("/Game/FreePack-RocksStylized/Materials/M_RocksStylized.M_RocksStylized"));
        // Metal block: heat -> melt.
        AActor* Metal = PolygonBoxProp(World, SC + FVector(4000.f, 0.f, 100.f), FVector(200.f, 200.f, 200.f),
            IronData, EMaterialType::Metal, 300.f, true, TEXT("Prop_Bar"));
        ShowcaseTag(Metal); AddProp(EPolygonZone::Props, Metal, EMaterialType::Metal);
        ShowcaseMat(Metal, TEXT("/Game/MetalMat/Materials/MI_MetallMat_Inst1.MI_MetallMat_Inst1"));
        // Water pool: splash / dry-out.
        AActor* Pool = PolygonBoxProp(World, SC + FVector(0.f, 5000.f, 10.f), FVector(4000.f, 3000.f, 20.f),
            WaterData, EMaterialType::Water, 0.f, false, TEXT("Prop_IceTile"));
        ShowcaseTag(Pool); AddProp(EPolygonZone::Props, Pool, EMaterialType::Water);
        ShowcaseMat(Pool, TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake"));
        // Static rocks for gravity-tear.
        for (int32 i = 0; i < 2; ++i)
        {
            AActor* R = PolygonMeshProp(World, TEXT("/Game/Rock_Collection_04/Meshes/Rock_03/StaticMeshes/SM_Rock_03.SM_Rock_03"),
                SC + FVector(-4000.f + i * 8000.f, 4000.f, 100.f), 2.f, StoneData, EMaterialType::Stone, 300.f, true, TEXT("Prop_Stone"));
            ShowcaseTag(R); AddProp(EPolygonZone::Props, R, EMaterialType::Stone);
            ShowcaseMat(R, TEXT("/Game/FreePack-RocksStylized/Materials/M_RocksStylized.M_RocksStylized"));
        }
        UE_LOG(LogTemp, Display, TEXT("BuildShowcase: adjacent demo polygon at +250000"));
    }

    bPolygonBuilt = Floor && StartSpot && Props.Num() > 0;
    return bPolygonBuilt;
}