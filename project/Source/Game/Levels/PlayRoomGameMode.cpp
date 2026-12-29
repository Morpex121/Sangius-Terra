#include "PlayRoomGameMode.h"

#include "TestRoomGameMode.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Creature/CreatureData.h"
#include "Creature/CreatureBehaviorComponent.h"
#include "Creature/DevourerBehaviorComponent.h"
#include "NPC/BasicNPC.h"
#include "Characters/EnemyCharacter.h"
#include "EngineUtils.h"
#include "Creature/ScorpionBehaviorComponent.h"
#include "Creature/YearnerBehaviorComponent.h"
#include "Data/MaterialData.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Runes/HealthComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialInterface.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneCosmicPresentationComponent.h"
#include "Runes/RuneActiveBodyBudget.h"
#include "Engine/GameInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Runes/RuneBuoyancyComponent.h"

namespace
{
    // Помощники с префиксом PlayRoom* (unity-blob: имена не изолированы).

    const TCHAR* PlayRoomMaterialPath = TEXT("/Game/SangiusTerra/Data/Materials");

    UStaticMesh* PlayRoomCubeMesh()
    {
        static UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        return Mesh;
    }

    UCreatureDefinition* PlayRoomFindDefinition(FName CreatureId)
    {
        for (UCreatureDefinition* Definition : UCreatureDefinition::GetCanonicalDefinitions())
        {
            if (Definition && Definition->CreatureId == CreatureId)
            {
                return Definition;
            }
        }
        return nullptr;
    }

    // Root-компонент обязателен: без root spawn-трансформ теряется (урок CR3).
    AActor* PlayRoomSpawnRootedActor(UWorld* World, const FVector& Location)
    {
        if (!World)
        {
            return nullptr;
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor)
        {
            return nullptr;
        }
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
        return Actor;
    }

    // Куб 100 uu масштабируется до Size; root = mesh, трансформ сохраняется.
    AActor* PlayRoomSpawnBox(UWorld* World, const FVector& Center, const FVector& Size, bool bNoCollision)
    {
        AActor* Actor = PlayRoomSpawnRootedActor(World, Center);
        UStaticMesh* Cube = PlayRoomCubeMesh();
        if (!Actor || !Cube)
        {
            return nullptr;
        }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetWorldScale3D(Size / 100.0f);
        if (bNoCollision)
        {
            Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Center);
        return Actor;
    }

    // LOG-44 addendum: visible swamp-water surface (imported PBR) on water actors.
    // Unity-blob: unique WaterAsset* prefix, no file-scope using-directives.
    void WaterAssetApplySurface(AActor* Actor)
    {
        if (!Actor) { return; }
        UStaticMeshComponent* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
        if (!Mesh) { return; }
        if (UMaterialInterface* Mat = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
            TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake"))))
        {
            Mesh->SetMaterial(0, Mat);
        }
    }

    // Feature 8 (owner "все через материалы"): every interact prop carries a visible
    // class material, not the untextured engine cube. Imported mesh props keep their
    // own materials; this covers the canonical cube props, parkour platforms and the
    // cube fallback when a mesh asset is missing. Unity-blob: PlayRoom* prefix.
    void PlayRoomApplyClassVisual(AActor* Actor, EMaterialType Type)
    {
        if (!Actor) { return; }
        UStaticMeshComponent* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
        if (!Mesh) { return; }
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
        case EMaterialType::Soil:
            Path = TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_DirtGrassy01.MI_DirtGrassy01"); break;
        default:
            break;
        }
        if (!Path) { return; }
        if (UMaterialInterface* Mat = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr, Path)))
        {
            Mesh->SetMaterial(0, Mat);
        }
    }

    // Wiring: live material state (thermal/contact/reactions auto-register OnRegister)
    // + rune physics (production cast target via CastChainAtActorDetailed->ApplyCast).
    void PlayRoomWirePhysics(AActor* Actor, const FMaterialProfile& Profile, float MassKg, bool bSimulate, EMaterialType Type)
    {
        if (!Actor) { return; }
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = Profile;
        if (MassKg > 0.f) { Material->MassKg = MassKg; }
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        // LOG-44 F1: persistent burning/frozen feedback driven by the material state.
        UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
        Actor->AddInstanceComponent(Presentation);
        Presentation->RegisterComponent();
        // LOG-44 F3: persistent gravity-well / cosmic-phase feedback on props.
        URuneCosmicPresentationComponent* Cosmic = NewObject<URuneCosmicPresentationComponent>(Actor);
        Actor->AddInstanceComponent(Cosmic);
        Cosmic->RegisterComponent();
        // LOG-44 polygon: rune physics uses the real material class (Wood burns,
        // Water freezes, Stone fractures) — the old blanket Metal profile was a bug.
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
            }
        }
    }

    // LOG-44 polygon: prop from an imported Fab mesh, wired like the cube props.
    // Missing asset -> cube fallback so the prop (and its tag) still exists.
    // Caller adds the returned actor to Props (file-local helper, no member access).
    AActor* PlayRoomMeshProp(UWorld* World, const TCHAR* MeshPath, const FVector& Center, float Scale,
                             UMaterialData* Data, EMaterialType Type, float MassKg, bool bSimulate, const TCHAR* Tag,
                             const TCHAR* MaterialPath = nullptr)
    {
        if (!World || !Data)
        {
            return nullptr;
        }
        UStaticMesh* Mesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, MeshPath));
        const bool bCubeFallback = (Mesh == nullptr);
        if (!Mesh)
        {
            Mesh = PlayRoomCubeMesh();
        }
        AActor* Actor = PlayRoomSpawnRootedActor(World, Center);
        if (!Actor || !Mesh)
        {
            return nullptr;
        }
        UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(MeshComp);
        MeshComp->SetStaticMesh(Mesh);
        // LOG-44: optional PBR material override (imported glTF MI_* assets).
        if (MaterialPath)
        {
            if (UMaterialInterface* Mat = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, MaterialPath)))
            {
                MeshComp->SetMaterial(0, Mat);
            }
        }
        MeshComp->SetWorldScale3D(FVector(Scale));
        // LOG-44: imported Fab meshes may lack simple collision; static props use
        // complex-as-simple so cursor casts hit them. Simulating bodies need simple
        // collision (complex-as-simple is unsupported for simulation).
        MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
        if (!bSimulate)
        {
            // UE 5.8: complex-as-simple is a BodySetup trace flag (no per-component
            // setter). Set before RegisterComponent so the physics state cooks it.
            if (UBodySetup* BodySetup = MeshComp->GetBodySetup())
            {
                BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
            }
        }
        MeshComp->RegisterComponent();
        if (!MaterialPath && bCubeFallback)
        {
            // Feature 8: a missing mesh asset must not leave an untextured cube —
            // the fallback still shows its material class (after registration so
            // FindComponentByClass sees the mesh).
            PlayRoomApplyClassVisual(Actor, Type);
        }
        Actor->SetActorLocation(Center);
        PlayRoomWirePhysics(Actor, Data->ToProfile(), MassKg, bSimulate, Type);
        Actor->Tags.Add(FName(Tag));
        return Actor;
    }

    UMaterialData* PlayRoomLoadNamedMaterial(const TCHAR* Name)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        IAssetRegistry& Registry = Module.Get();
        if (!Registry.IsSearchAllAssets()) { Registry.SearchAllAssets(true); }
        Registry.WaitForCompletion();
        TArray<FAssetData> Assets;
        Registry.GetAssetsByPath(FName(PlayRoomMaterialPath), Assets, true);
        for (const FAssetData& Asset : Assets)
        {
            if (Asset.GetClass() != UMaterialData::StaticClass()) { continue; }
            UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
            if (Data && Data->MaterialId == FName(Name)) { return Data; }
        }
        return nullptr;
    }

    void PlayRoomBuildStations(UWorld* World, TArray<FPlayRoomStation>& OutStations)
    {
        if (!World) { return; }
        const EPlayRoomStation Ids[] = {
            EPlayRoomStation::ReactiveFloor, EPlayRoomStation::Thermal,
            EPlayRoomStation::Timber, EPlayRoomStation::Lava,
            EPlayRoomStation::Flow, EPlayRoomStation::Cut,
            EPlayRoomStation::Gravity};
        const TCHAR* Labels[] = {
            TEXT("A/B  REACTIVE GROUND"), TEXT("B  FIRE / ICE"),
            TEXT("C  WOOD -> EmBERS"), TEXT("D  LAVA / METAL"),
            TEXT("E  WATER FLOW"), TEXT("F  CLAW + Q"),
            TEXT("G  GRAVITY WELL")};
        constexpr float StationSpacingUU = 800.f;
        constexpr float StationY = -1200.f;
        OutStations.Reserve(UE_ARRAY_COUNT(Ids));
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Ids); ++Index)
        {
            const FVector Location(Index * StationSpacingUU, StationY, 140.f);
            AActor* Marker = PlayRoomSpawnRootedActor(World, Location);
            if (!Marker) { continue; }
            UTextRenderComponent* Label = NewObject<UTextRenderComponent>(Marker);
            Label->SetText(FText::FromString(Labels[Index]));
            Label->SetWorldSize(42.f);
            Label->SetHorizontalAlignment(EHTA_Center);
            Label->SetVerticalAlignment(EVRTA_TextCenter);
            Label->SetTextRenderColor(FColor(235, 244, 255));
            Label->SetWorldRotation(FRotator(0.f, -90.f, 0.f));
            Marker->AddInstanceComponent(Label);
            Label->RegisterComponent();
            Marker->Tags.Add(FName(*FString::Printf(TEXT("LabStation_%d"), Index)));
            FPlayRoomStation Station;
            Station.Id = Ids[Index];
            Station.Location = Location;
            Station.Marker = Marker;
            OutStations.Add(Station);
        }
    }

    void PlayRoomBuildReactiveFloor(UWorld* World, UMaterialData* WoodData, UMaterialData* SoilData,
        UMaterialData* WaterData, const FVector& StationLocation, TArray<TObjectPtr<AActor>>& OutProps)
    {
        if (!World) { return; }
        struct FTileSpec
        {
            const TCHAR* Tag;
            UMaterialData* Data;
            EMaterialType Type;
            bool bIce;
        };
        const FTileSpec Specs[] = {
            {TEXT("LabReactiveTile_Wood"), WoodData, EMaterialType::Wood, false},
            {TEXT("LabReactiveTile_Soil"), SoilData, EMaterialType::Soil, false},
            {TEXT("LabReactiveTile_Water"), WaterData, EMaterialType::Water, false},
            {TEXT("LabReactiveTile_Ice"), WaterData, EMaterialType::Water, true}
        };
        constexpr float TileSpacingCm = 220.f;
        const FVector FirstTile(StationLocation.X - 1.5f * TileSpacingCm,
            StationLocation.Y - 300.f, 20.f);
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Specs); ++Index)
        {
            const FTileSpec& Spec = Specs[Index];
            if (!Spec.Data) { continue; }
            const FVector Center = FirstTile + FVector(TileSpacingCm * Index, 0.f, 0.f);
            AActor* Tile = PlayRoomSpawnBox(World, Center, FVector(200.f, 200.f, 40.f), false);
            if (!Tile) { continue; }
            FMaterialProfile Profile = Spec.Data->ToProfile();
            Profile.Temperature_K = Spec.bIce ? 250.f : 293.15f;
            if (Spec.bIce)
            {
                Profile.Phase = EMaterialPhase::Solid;
                Profile.SolidFraction = 1.f;
            }
            PlayRoomWirePhysics(Tile, Profile, 0.f, true, Spec.Type);
            if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Tile->GetRootComponent()))
            {
                Primitive->SetEnableGravity(true);
            }
            PlayRoomApplyClassVisual(Tile, Spec.Type);
            if (Spec.bIce)
            {
                if (UMaterialInterface* Ice = Cast<UMaterialInterface>(StaticLoadObject(
                    UMaterialInterface::StaticClass(), nullptr,
                    TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/MI_Ice01.MI_Ice01"))))
                {
                    Tile->FindComponentByClass<UStaticMeshComponent>()->SetMaterial(0, Ice);
                }
            }
            Tile->Tags.Add(FName(TEXT("RuneWorldThermalTarget")));
            Tile->Tags.Add(FName(Spec.Tag));
            OutProps.Add(Tile);
        }
    }

    void PlayRoomBuildLavaStation(UWorld* World, UMaterialData* LavaData, UMaterialData* CopperData,
        UMaterialData* IronData, const FVector& StationLocation, TArray<TObjectPtr<AActor>>& OutProps)
    {
        if (!World) { return; }
        constexpr float LabLavaTemperatureK = 1500.f;
        const FVector PoolCenter(StationLocation.X, StationLocation.Y - 300.f, 20.f);
        AActor* Pool = PlayRoomSpawnBox(World, PoolCenter, FVector(300.f, 300.f, 40.f), false);
        if (Pool && LavaData)
        {
            FMaterialProfile LavaProfile = LavaData->ToProfile();
            LavaProfile.Temperature_K = FMath::Max(LavaProfile.MeltingPoint_K, LabLavaTemperatureK) + 100.f;
            LavaProfile.Phase = EMaterialPhase::Liquid;
            LavaProfile.SolidFraction = 0.f;
            LavaProfile.InternalEnergy_J = 0.f;
            if (LavaProfile.BoilingPoint_K <= LavaProfile.MeltingPoint_K)
            {
                LavaProfile.BoilingPoint_K = MakeLavaProfile().BoilingPoint_K;
            }
            PlayRoomWirePhysics(Pool, LavaProfile, 0.f, false, EMaterialType::Stone);
            if (UMaterialInterface* LavaMat = Cast<UMaterialInterface>(StaticLoadObject(
                UMaterialInterface::StaticClass(), nullptr,
                TEXT("/Game/SangiusTerra/Materials/Visuals/MI_Lava_Magma.MI_Lava_Magma"))))
            {
                Pool->FindComponentByClass<UStaticMeshComponent>()->SetMaterial(0, LavaMat);
            }
            Pool->Tags.Add(FName(TEXT("LabLavaPool")));
            OutProps.Add(Pool);
        }
        struct FBarSpec
        {
            const TCHAR* Tag;
            UMaterialData* Data;
            float FallbackBoilK;
        };
        const FBarSpec Bars[] = {
            {TEXT("LabCopperBar"), CopperData, MakeCopperProfile().BoilingPoint_K},
            {TEXT("LabIronBar"), IronData, MakeIronProfile().BoilingPoint_K}
        };
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Bars); ++Index)
        {
            const FBarSpec& Spec = Bars[Index];
            if (!Spec.Data) { continue; }
            const FVector Center = PoolCenter + FVector(80.f * Index - 40.f, 0.f, 50.f);
            AActor* Bar = PlayRoomSpawnBox(World, Center, FVector(20.f, 20.f, 60.f), false);
            if (!Bar) { continue; }
            FMaterialProfile Profile = Spec.Data->ToProfile();
            Profile.Temperature_K = 293.15f;
            Profile.Phase = EMaterialPhase::Solid;
            Profile.SolidFraction = 1.f;
            Profile.InternalEnergy_J = 0.f;
            if (Profile.BoilingPoint_K <= Profile.MeltingPoint_K)
            {
                Profile.BoilingPoint_K = Spec.FallbackBoilK;
            }
            PlayRoomWirePhysics(Bar, Profile, 1.f, true, EMaterialType::Metal);
            if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Bar->GetRootComponent()))
            {
                Primitive->SetEnableGravity(true);
            }
            PlayRoomApplyClassVisual(Bar, EMaterialType::Metal);
            Bar->Tags.Add(FName(Spec.Tag));
            OutProps.Add(Bar);
        }
    }

    UMaterialInterface* PlayRoomMakeFlowWaterVisual()
    {
        UMaterialInterface* Master = Cast<UMaterialInterface>(StaticLoadObject(
            UMaterialInterface::StaticClass(), nullptr,
            TEXT("/Game/Advanced_Auto_Material/Material_Water/MM_Adv_MM_Water_Single_Layer.MM_Adv_MM_Water_Single_Layer")));
        if (!Master)
        {
            return Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
                TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake")));
        }
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Master, GetTransientPackage());
        if (!MID) { return Master; }
        MID->SetScalarParameterValue(FName(TEXT("Flow Angle")), 0.f);
        MID->SetVectorParameterValue(FName(TEXT("WindSpeedVector")), FLinearColor(30.f, 0.f, 0.f, 0.f));
        MID->SetScalarParameterValue(FName(TEXT("SpeedX")), 20.f);
        MID->SetScalarParameterValue(FName(TEXT("SpeedY")), 0.f);
        return MID;
    }

    void PlayRoomBuildFlowStation(UWorld* World, UMaterialData* WaterData, UMaterialData* StoneData,
        const FVector& StationLocation, TArray<TObjectPtr<AActor>>& OutProps)
    {
        if (!World) { return; }
        const FVector ChannelCenter(StationLocation.X, StationLocation.Y - 300.f, 20.f);
        AActor* Channel = PlayRoomSpawnBox(World, ChannelCenter, FVector(600.f, 120.f, 40.f), false);
        if (Channel && WaterData)
        {
            FMaterialProfile WaterProfile = WaterData->ToProfile();
            WaterProfile.Temperature_K = 293.15f;
            WaterProfile.Phase = EMaterialPhase::Liquid;
            WaterProfile.SolidFraction = 0.f;
            PlayRoomWirePhysics(Channel, WaterProfile, 0.f, false, EMaterialType::Water);
            Channel->Tags.Add(URuneBuoyancyComponent::WaterVolumeTag);
            Channel->Tags.Add(FName(TEXT("LabFlowChannel")));
            if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Channel->GetRootComponent()))
            {
                Primitive->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
                Primitive->SetCollisionResponseToAllChannels(ECR_Overlap);
                Primitive->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
                Primitive->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
            }
            if (UMaterialStatePresentationComponent* Presentation =
                Channel->FindComponentByClass<UMaterialStatePresentationComponent>())
            {
                Presentation->EnableWaterCastReaction();
            }
            if (UStaticMeshComponent* Mesh = Channel->FindComponentByClass<UStaticMeshComponent>())
            {
                if (UMaterialInterface* FlowVisual = PlayRoomMakeFlowWaterVisual())
                {
                    Mesh->SetMaterial(0, FlowVisual);
                }
            }
            OutProps.Add(Channel);
        }
        if (StoneData)
        {
            for (float RimY : {-80.f, 80.f})
            {
                AActor* Rim = PlayRoomSpawnBox(World,
                    ChannelCenter + FVector(0.f, RimY, 20.f), FVector(600.f, 40.f, 80.f), false);
                if (!Rim) { continue; }
                PlayRoomWirePhysics(Rim, StoneData->ToProfile(), 0.f, false, EMaterialType::Stone);
                PlayRoomApplyClassVisual(Rim, EMaterialType::Stone);
                Rim->Tags.Add(FName(TEXT("LabFlowRim")));
                OutProps.Add(Rim);
            }
        }
    }

    void PlayRoomBuildGravityStation(UWorld* World, UMaterialData* StoneData, UMaterialData* WoodData,
        const FVector& StationLocation, TArray<TObjectPtr<AActor>>& OutProps)
    {
        if (!World) { return; }
        const FVector PadCenter(StationLocation.X, StationLocation.Y - 300.f, 20.f);
        AActor* Pad = PlayRoomSpawnBox(World, PadCenter, FVector(500.f, 500.f, 40.f), false);
        if (Pad && StoneData)
        {
            PlayRoomWirePhysics(Pad, StoneData->ToProfile(), 0.f, false, EMaterialType::Stone);
            PlayRoomApplyClassVisual(Pad, EMaterialType::Stone);
            Pad->Tags.Add(FName(TEXT("LabGravityPad")));
            OutProps.Add(Pad);
        }
        struct FProbeSpec
        {
            const TCHAR* Tag;
            UMaterialData* Data;
            EMaterialType Type;
            FVector Offset;
        };
        const FProbeSpec Probes[] = {
            {TEXT("LabGravityProbe_Stone"), StoneData, EMaterialType::Stone, FVector(200.f, 0.f, 50.f)},
            {TEXT("LabGravityProbe_Wood"), WoodData, EMaterialType::Wood, FVector(-200.f, 0.f, 50.f)},
            {TEXT("LabGravityProbe_Stone2"), StoneData, EMaterialType::Stone, FVector(0.f, 200.f, 50.f)}
        };
        for (const FProbeSpec& Spec : Probes)
        {
            if (!Spec.Data) { continue; }
            AActor* Probe = PlayRoomSpawnBox(World, PadCenter + Spec.Offset, FVector(60.f, 60.f, 60.f), false);
            if (!Probe) { continue; }
            FMaterialProfile Profile = Spec.Data->ToProfile();
            Profile.Temperature_K = 293.15f;
            PlayRoomWirePhysics(Probe, Profile, 50.f, true, Spec.Type);
            if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Probe->GetRootComponent()))
            {
                Primitive->SetEnableGravity(true);
            }
            PlayRoomApplyClassVisual(Probe, Spec.Type);
            Probe->Tags.Add(FName(Spec.Tag));
            OutProps.Add(Probe);
        }
    }

    AActor* PlayRoomSpawnMonster(UWorld* World, const FVector& Location, float MaxHealth)
    {
        AActor* Actor = PlayRoomSpawnRootedActor(World, Location);
        if (!Actor)
        {
            return nullptr;
        }
        UHealthComponent* Health = NewObject<UHealthComponent>(Actor);
        Health->MaxHealth = MaxHealth;
        Actor->AddInstanceComponent(Health);
        Health->RegisterComponent();
        // LOG-44 F2: monsters join the rune physics runtime so Death/Space/Chaos
        // (and all other schools) manifest on them instead of the legacy path.
        URunePhysicsComponent::AddToActor(Actor, EMaterialType::Flesh, 0.5f);
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = MakeFleshProfile();
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
        Actor->AddInstanceComponent(Presentation);
        Presentation->RegisterComponent();
        // LOG-44 F3: monsters show gravity-well / cosmic-phase feedback too.
        URuneCosmicPresentationComponent* Cosmic = NewObject<URuneCosmicPresentationComponent>(Actor);
        Actor->AddInstanceComponent(Cosmic);
        Cosmic->RegisterComponent();
        return Actor;
    }

    // Setup ДО RegisterComponent: BeginPlay видит настроенные свойства
    // (bAutoStart=false — тесты шагают UpdateBehavior вручную, идиома CR4).
    template<typename TBehavior>
    TBehavior* PlayRoomAddBehavior(AActor* Actor, UCreatureDefinition* Definition)
    {
        TBehavior* Behavior = NewObject<TBehavior>(Actor);
        Behavior->Definition = Definition;
        Behavior->bAutoStart = false;
        Actor->AddInstanceComponent(Behavior);
        Behavior->RegisterComponent();
        return Behavior;
    }

    // Классы Stone/Wood/Metal/Water — из ассетов UMaterialData через AssetRegistry.
    bool PlayRoomLoadMaterials(TMap<EMaterialType, TObjectPtr<UMaterialData>>& OutMaterials)
    {
        FAssetRegistryModule& Module =
            FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        IAssetRegistry& Registry = Module.Get();
        // Automation/commandlet: the registry may be unscanned (on-demand mode,
        // IsSearchAsync()==false) or still mid async scan; GetAssetsByPath returns
        // empty until it is ready. Force a synchronous scan only if none ran.
        if (!Registry.IsSearchAllAssets())
        {
            Registry.SearchAllAssets(true);
        }
        Registry.WaitForCompletion();
        TArray<FAssetData> Assets;
        Registry.GetAssetsByPath(FName(PlayRoomMaterialPath), Assets, true);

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
                TEXT("PlayRoomLoadMaterials: %d/4 material classes found, %d registry assets under %s"),
                OutMaterials.Num(), Assets.Num(), PlayRoomMaterialPath);
        }
        return OutMaterials.Num() == 4;
    }
}

APlayRoomGameMode::APlayRoomGameMode()
{
    DefaultPawnClass = ATestRoomPlayerCharacter::StaticClass();
}

void APlayRoomGameMode::BeginPlay()
{
    Super::BeginPlay();
    BuildPlayRoom();

    // LOG-44 polygon: the map ships placed NPC/enemy/creature actors that chase and
    // kill the player during peaceful effect playtest. Remove them (owner request).
    if (UWorld* World = GetWorld())
    {
        TArray<AActor*> ToRemove;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (!Actor) { continue; }
            if (Actor->IsA<ABasicNPC>() || Actor->IsA<AEnemyCharacter>()
                || Actor->FindComponentByClass<UCreatureBehaviorComponent>())
            {
                ToRemove.Add(Actor);
            }
        }
        for (AActor* Actor : ToRemove) { Actor->Destroy(); }
    }
}

UMaterialData* APlayRoomGameMode::GetMaterialData(EMaterialType Type) const
{
    return Materials.FindRef(Type);
}

bool APlayRoomGameMode::BuildPlayRoom()
{
    if (bRoomBuilt)
    {
        return true;
    }
    UWorld* World = GetWorld();
    if (!World || !PlayRoomLoadMaterials(Materials))
    {
        return false;
    }

    // Room shell scaled x10 (200x200 m playroom). Props and parkour step heights
    // keep canonical sizes; only the shell envelope and horizontal spread scale.
    // LOG-44 playtest design (feature 1): larger platform. Room shell (floor/walls/
    // beams/monsters) scales by this; mesh props near the player keep absolute spots.
    const float RoomScale = 15.0f;
    // Профиль — только из данных ассета (ToProfile), без inline-значений.
    auto AddPiece = [&](EPlayRoomRole PieceRole, EMaterialType Type,
                        const FVector& Center, const FVector& Size, bool bNoCollision = false)
    {
        FPlayRoomPiece Piece;
        Piece.Role = PieceRole;
        Piece.Material = Type;
        Piece.Profile = Materials.FindRef(Type)->ToProfile();
        Piece.Actor = PlayRoomSpawnBox(World, Center * RoomScale, Size * RoomScale, bNoCollision);
        // Temporary indestructible shell (owner playtest 2026-11-23): walls/floor
        // must not fracture into the void. Interior props stay destructible.
        if (Piece.Actor && (PieceRole == EPlayRoomRole::Floor || PieceRole == EPlayRoomRole::Wall))
        {
            Piece.Actor->Tags.Add(FName(TEXT("Indestructible")));
        }
        // LOG-44 rework: the visible interactive geometry (wood beams, water pool,
        // metal door, heat source) must carry live material state + rune physics so
        // casts manifest fire/freeze/gravity on what the player actually targets.
        // Previously only the tiny PLAY1 props were wired; casts at the big beams
        // and pool fell through to the legacy fracture-only path.
        if (Piece.Actor && (PieceRole == EPlayRoomRole::Beam || PieceRole == EPlayRoomRole::Water
            || PieceRole == EPlayRoomRole::Door || PieceRole == EPlayRoomRole::HeatSource))
        {
            PlayRoomWirePhysics(Piece.Actor, Piece.Profile, 0.f, false, Type);
        }
        Pieces.Add(Piece);
        return Piece.Actor != nullptr;
    };

    bool bOk = true;

    // Камень: пол 2000x2000 uu и стены (южная — с проёмом под дверь).
    bOk &= AddPiece(EPlayRoomRole::Floor, EMaterialType::Stone, FVector(0, 0, -50), FVector(2000, 2000, 100));
    bOk &= AddPiece(EPlayRoomRole::Wall, EMaterialType::Stone, FVector(0, 950, 200), FVector(2000, 100, 400));
    bOk &= AddPiece(EPlayRoomRole::Wall, EMaterialType::Stone, FVector(950, 0, 200), FVector(100, 1800, 400));
    bOk &= AddPiece(EPlayRoomRole::Wall, EMaterialType::Stone, FVector(-950, 0, 200), FVector(100, 1800, 400));
    bOk &= AddPiece(EPlayRoomRole::Wall, EMaterialType::Stone, FVector(-550, -950, 200), FVector(900, 100, 400));
    bOk &= AddPiece(EPlayRoomRole::Wall, EMaterialType::Stone, FVector(550, -950, 200), FVector(900, 100, 400));

    // Металл: дверь/решётка в южном проёме.
    bOk &= AddPiece(EPlayRoomRole::Door, EMaterialType::Metal, FVector(0, -950, 160), FVector(200, 60, 320));

    // Дерево: три балки поперёк комнаты.
    for (float BeamY : {-450.0f, 0.0f, 450.0f})
    {
        bOk &= AddPiece(EPlayRoomRole::Beam, EMaterialType::Wood, FVector(0, BeamY, 380), FVector(1800, 80, 80));
    }

    // Бассейн: каменное дно и борта, вода внутри (freezable — из данных ассета).
    bOk &= AddPiece(EPlayRoomRole::Basin, EMaterialType::Stone, FVector(-500, 500, 10), FVector(440, 440, 20));
    bOk &= AddPiece(EPlayRoomRole::Basin, EMaterialType::Stone, FVector(-500, 700, 40), FVector(440, 40, 80));
    bOk &= AddPiece(EPlayRoomRole::Basin, EMaterialType::Stone, FVector(-500, 300, 40), FVector(440, 40, 80));
    bOk &= AddPiece(EPlayRoomRole::Basin, EMaterialType::Stone, FVector(-700, 500, 40), FVector(40, 360, 80));
    bOk &= AddPiece(EPlayRoomRole::Basin, EMaterialType::Stone, FVector(-300, 500, 40), FVector(40, 360, 80));
    bOk &= AddPiece(EPlayRoomRole::Water, EMaterialType::Water, FVector(-500, 500, 45), FVector(380, 380, 50), false);
    // LOG-44 addendum: visible swamp-water surface (imported PBR) on the pool.
    if (Pieces.Num() > 0 && Pieces.Last().Role == EPlayRoomRole::Water && Pieces.Last().Actor)
    {
        WaterAssetApplySurface(Pieces.Last().Actor);
    }

    // Источник тепла: горячий металлический объект, начальная T выше окружающей.
    bOk &= AddPiece(EPlayRoomRole::HeatSource, EMaterialType::Metal, FVector(500, 500, 60), FVector(120, 120, 120));
    Pieces.Last().Profile.Temperature_K = HeatSourceTemperatureK;

    // Тело-якорь Страждущего (камень).
    bOk &= AddPiece(EPlayRoomRole::YearnerAnchor, EMaterialType::Stone, FVector(0, 650, 60), FVector(80, 80, 120));
    AActor* YearnerAnchorBody = Pieces.Last().Actor;

    // === Играбельные предметы PLAY1 (п.1-5,8). Массы канонические (MassKg), профиль из
    // ассета (asset-backed). Отдельный массив Props — B2 (Pieces) не затрагивается.
    // Сверка с каноном (не ребаланс): гвоздь 12г ~11кДж до плавления, пруток 1кг ~929кДж
    // (83x, один импульс не берёт оба); сосуд 150г ~63кДж отвода. Расхождения -> отчёт, фаза F.
    {
        UMaterialData* WoodData = Materials.FindRef(EMaterialType::Wood);
        UMaterialData* WaterData = Materials.FindRef(EMaterialType::Water);
        UMaterialData* IronData = PlayRoomLoadNamedMaterial(TEXT("Iron"));
        if (!IronData) { IronData = Materials.FindRef(EMaterialType::Metal); }
        UMaterialData* CopperData = PlayRoomLoadNamedMaterial(TEXT("Copper"));
        if (!CopperData) { CopperData = IronData; }
        auto AddProp = [&](const TCHAR* Tag, UMaterialData* Data, EMaterialType Type,
                           const FVector& Center, const FVector& Size, float MassKg,
                           bool bSimulate, bool bFrozen)
        {
            if (!Data) { return; }
            AActor* Actor = PlayRoomSpawnBox(World, Center, Size, false);
            if (!Actor) { return; }
            FMaterialProfile Profile = Data->ToProfile();
            Profile.Temperature_K = bFrozen ? 273.f : 293.f;
            if (bFrozen) { Profile.Phase = EMaterialPhase::Solid; }
            PlayRoomWirePhysics(Actor, Profile, MassKg, bSimulate, Type);
            // Feature 8: canonical cube props show their material class too.
            PlayRoomApplyClassVisual(Actor, Type);
            Actor->Tags.Add(FName(Tag));
            Props.Add(Actor);
        };
        AddProp(TEXT("Prop_Kindling"), WoodData, EMaterialType::Wood, FVector(327,300,20), FVector(6,6,40), 0.010f, true, false);
        AddProp(TEXT("Prop_Log"), WoodData, EMaterialType::Wood, FVector(340,300,30), FVector(20,20,60), 1.0f, true, false);
        // LOG-44 rework: large player-level demo targets so fire/freeze are easy to
        // see and aim at (the canonical props are tiny; the beams are 38 m up).
        // LOG-44 polygon: the production-fire target is a real log mesh now;
        // same tag/place/mass, still simulating flammable wood (cube fallback).
        if (AActor* Crate = PlayRoomMeshProp(World,
            TEXT("/Game/Materials_TreeBark/Meshes/SM_Cylinder.SM_Cylinder"),
            FVector(150,300,50), 1.5f, WoodData, EMaterialType::Wood, 50.f, false, TEXT("Prop_WoodCrate")))
        {
            Props.Add(Crate);
        }
        AddProp(TEXT("Prop_WaterCrate"), WaterData, EMaterialType::Water, FVector(400,100,50), FVector(100,100,100), 100.f, true, false);
        // LOG-44 addendum: the player-level water target also shows the swamp-water PBR.
        if (Props.Num() > 0 && Props.Last()) { WaterAssetApplySurface(Props.Last()); }
        AddProp(TEXT("Prop_Nail"), IronData, EMaterialType::Metal, FVector(400,300,20), FVector(4,4,30), 0.012f, true, false);
        AddProp(TEXT("Prop_Bar"), IronData, EMaterialType::Metal, FVector(450,300,30), FVector(10,10,60), 1.0f, true, false);
        AddProp(TEXT("Prop_Vessel"), WaterData, EMaterialType::Water, FVector(500,300,30), FVector(20,20,30), 0.150f, true, false);
        AddProp(TEXT("Prop_CopperPlate"), CopperData, EMaterialType::Metal, FVector(550,300,10), FVector(30,30,4), 0.2f, true, false);
        AddProp(TEXT("Prop_IceTile"), WaterData, EMaterialType::Water, FVector(620,300,5), FVector(60,60,10), 0.f, false, true);
    }

    // === Паркурс PA1 (PLAY1 п.9): 9 кубов 0.5->7.6 м + маяк. Прыжком не берётся,
    // Gebo(C)/Raido x2(V) берёт. Статичные платформы Stone, вне Pieces (B2 не трогать).
    {
        UMaterialData* StoneData = Materials.FindRef(EMaterialType::Stone);
        for (int32 I = 0; I < 9; ++I)
        {
            const float HeightCm = 50.f + I * (710.f / 8.f);
            const FVector Center(700.f + I * 900.f, -300.f, HeightCm - 10.f);
            AActor* Cube = PlayRoomSpawnBox(World, Center, FVector(80, 80, 20), false);
            if (Cube && StoneData)
            {
                PlayRoomWirePhysics(Cube, StoneData->ToProfile(), 0.f, false, EMaterialType::Stone);
                PlayRoomApplyClassVisual(Cube, EMaterialType::Stone);
                Cube->Tags.Add(FName(TEXT("ParkourCube")));
                Props.Add(Cube);
            }
        }
        // Feature 8: the beacon was a bare marker without mesh/materials — the only
        // interact prop with no UMaterialData profile. It is now a stone body wired
        // like the parkour platforms (same tag/place, visible class material).
        AActor* Beacon = PlayRoomSpawnBox(World, FVector(700.f + 8 * 900.f, -300.f, 800.f), FVector(60, 60, 120), false);
        if (Beacon && StoneData)
        {
            PlayRoomWirePhysics(Beacon, StoneData->ToProfile(), 0.f, false, EMaterialType::Stone);
            PlayRoomApplyClassVisual(Beacon, EMaterialType::Stone);
            Beacon->Tags.Add(FName(TEXT("ParkourBeacon")));
            Props.Add(Beacon);
        }
    }

    // === LOG-44 polygon: imported Fab meshes on the same material/rune wiring.
    // Fehu burns the grove, Isa freezes the pool, Gebo pulls the simulating
    // stones, fracture spawns voxel debris. All within +-9000 uu, z >= 0.
    {
        UMaterialData* WoodData = Materials.FindRef(EMaterialType::Wood);
        UMaterialData* StoneData = Materials.FindRef(EMaterialType::Stone);
        auto AddMeshProp = [&](const TCHAR* MeshPath, const FVector& Center, float Scale,
                               UMaterialData* Data, EMaterialType Type, float MassKg,
                               bool bSimulate, const TCHAR* Tag, const TCHAR* MaterialPath = nullptr)
        {
            AActor* Actor = PlayRoomMeshProp(World, MeshPath, Center, Scale, Data, Type, MassKg, bSimulate, Tag, MaterialPath);
            if (Actor) { Props.Add(Actor); }
        };

        // Grove (NE quadrant): static flammable trees, Fehu burn targets.
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Birch_1.SM_Tree_Birch_1"),
            FVector(1800, 1800, 0), 1.5f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Birch_2.SM_Tree_Birch_2"),
            FVector(2600, 1600, 0), 1.2f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Broadleaf_1.SM_Tree_Broadleaf_1"),
            FVector(3400, 2200, 0), 1.8f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Broadleaf_2.SM_Tree_Broadleaf_2"),
            FVector(2000, 3000, 0), 1.4f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));
        AddMeshProp(TEXT("/Game/HighPoly_Tree_Model/Meshes/SM_HP_Tree.SM_HP_Tree"),
            FVector(3000, 3400, 0), 1.0f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Trees/SM_Tree_Birch_1.SM_Tree_Birch_1"),
            FVector(3800, 3000, 0), 2.0f, WoodData, EMaterialType::Wood, 200.f, false, TEXT("Prop_Tree"));

        // Stone scatter (NW quadrant + near spawn): simulating ones feed Gebo wells.
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_1.SM_Stone_1"),
            FVector(-2200, 1200, 60), 1.5f, StoneData, EMaterialType::Stone, 150.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_2.SM_Stone_2"),
            FVector(-2800, 1800, 60), 2.0f, StoneData, EMaterialType::Stone, 250.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_3.SM_Stone_3"),
            FVector(-3400, 1400, 60), 1.2f, StoneData, EMaterialType::Stone, 120.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_Boulder_1.SM_Stone_Boulder_1"),
            FVector(-3800, 2600, 100), 2.5f, StoneData, EMaterialType::Stone, 500.f, false, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/Rock_Collection_04/Meshes/Rock_01/StaticMeshes/SM_Rock_01.SM_Rock_01"),
            FVector(-2400, 2800, 60), 1.8f, StoneData, EMaterialType::Stone, 200.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01"),
            FVector(-3200, 2400, 60), 1.4f, StoneData, EMaterialType::Stone, 180.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_2.SM_Stone_2"),
            FVector(600, -600, 60), 1.0f, StoneData, EMaterialType::Stone, 100.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01"),
            FVector(-500, -800, 60), 1.2f, StoneData, EMaterialType::Stone, 140.f, true, TEXT("Prop_Stone"));
        // Simulating stones inside the grove so gravity wells cast at the trees always
        // have nearby pullable bodies (the NW scatter alone is out of radius).
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_1.SM_Stone_1"),
            FVector(2000, 2000, 60), 1.3f, StoneData, EMaterialType::Stone, 120.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/FreePack-RocksStylized/Meshes/SM_Rock_01.SM_Rock_01"),
            FVector(2800, 2400, 60), 1.5f, StoneData, EMaterialType::Stone, 160.f, true, TEXT("Prop_Stone"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Stones/SM_Stone_3.SM_Stone_3"),
            FVector(1600, 2800, 60), 1.1f, StoneData, EMaterialType::Stone, 100.f, true, TEXT("Prop_Stone"));

        // LOG-44: imported Icelandic cracked volcanic rock (PBR MI_smtjei0k) — visible
        // stone targets that fracture into their own shards. Some simulating for Gebo.
        const TCHAR* IceRockMesh = TEXT("/Game/SangiusTerra/ImportedAssets/IcelandicRock/smtjei0k_tier_1/StaticMeshes/smtjei0k_tier_1.smtjei0k_tier_1");
        const TCHAR* IceRockMat = TEXT("/Game/SangiusTerra/ImportedAssets/IcelandicRock/smtjei0k_tier_1/Materials/MI_smtjei0k.MI_smtjei0k");
        AddMeshProp(IceRockMesh, FVector(800, 600, 80), 1.5f, StoneData, EMaterialType::Stone, 200.f, true, TEXT("Prop_Stone"), IceRockMat);
        AddMeshProp(IceRockMesh, FVector(-1500, 500, 80), 2.0f, StoneData, EMaterialType::Stone, 300.f, false, TEXT("Prop_Stone"), IceRockMat);
        AddMeshProp(IceRockMesh, FVector(2400, 1200, 80), 1.2f, StoneData, EMaterialType::Stone, 150.f, true, TEXT("Prop_Stone"), IceRockMat);

        // LOG-44 addendum: imported stylized lava rock (glowing M_Lava_Rock) — vivid
        // stone targets that fracture into their own shards; some simulating for Gebo.
        const TCHAR* LavaMat = TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Material/M_Lava_Rock.M_Lava_Rock");
        AddMeshProp(TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_1.SM_Lava_Rock_1"),
            FVector(600, -300, 60), 1.4f, StoneData, EMaterialType::Stone, 180.f, true, TEXT("Prop_Stone"), LavaMat);
        AddMeshProp(TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_3.SM_Lava_Rock_3"),
            FVector(-800, -400, 60), 1.6f, StoneData, EMaterialType::Stone, 220.f, false, TEXT("Prop_Stone"), LavaMat);
        AddMeshProp(TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Lava_Rock_10.SM_Lava_Rock_10"),
            FVector(1800, 1600, 60), 1.3f, StoneData, EMaterialType::Stone, 160.f, true, TEXT("Prop_Stone"), LavaMat);
        AddMeshProp(TEXT("/Game/JayantChakradhariAssets_Free_Stylized_Lava_Rock/Meshes/SM_Clustered_Lava_Rock_2.SM_Clustered_Lava_Rock_2"),
            FVector(-2000, 1600, 70), 1.5f, StoneData, EMaterialType::Stone, 240.f, true, TEXT("Prop_Stone"), LavaMat);

        // Feature 7 (owner decision): the giant cliff towers (SM_CliffTower_01,
        // Prop_Cliff) are REMOVED entirely — "убрать большие горы, от них пока нет
        // толку". Gate: Game.Levels.NoBigMountains asserts zero Prop_Cliff actors.

        // Undergrowth around the grove (Wood data = flammable greenery, static).
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_1.SM_Fol_Bush_1"),
            FVector(1500, 2500, 0), 1.0f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Plant"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_2.SM_Fol_Bush_2"),
            FVector(2400, 2400, 0), 1.0f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Plant"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Grass_Clump_1.SM_Fol_Grass_Clump_1"),
            FVector(3200, 1800, 0), 1.0f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Plant"));
        // FicusElastica07 dropped: its 4K texture set (~5 GB) exceeds the streaming
        // pool and stalls shader/texture compilation -> black viewport on load.
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_2.SM_Fol_Bush_2"),
            FVector(4000, 1800, 0), 1.3f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Plant"));
        AddMeshProp(TEXT("/Game/StyleHex_Studio/Free_Packs/FREE_Stylized_Forest_Sample/Meshes/Foliage/SM_Fol_Bush_1.SM_Fol_Bush_1"),
            FVector(2800, 3800, 0), 1.0f, WoodData, EMaterialType::Wood, 0.f, false, TEXT("Prop_Plant"));

        // Loose logs on the ground (simulating wood; canonical Prop_Log cube stays first).
        AddMeshProp(TEXT("/Game/Materials_TreeBark/Meshes/SM_Cylinder.SM_Cylinder"),
            FVector(-1200, -1500, 60), 1.0f, WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_Log"));
        AddMeshProp(TEXT("/Game/Materials_TreeBark/Meshes/SM_Cylinder.SM_Cylinder"),
            FVector(1000, -2000, 60), 1.0f, WoodData, EMaterialType::Wood, 50.f, true, TEXT("Prop_Log"));
    }

    if (!bOk)
    {
        return false;
    }

    PlayRoomBuildStations(World, Stations);
    PlayRoomBuildReactiveFloor(World, Materials.FindRef(EMaterialType::Wood),
        PlayRoomLoadNamedMaterial(TEXT("Loam")), Materials.FindRef(EMaterialType::Water),
        Stations.Num() > 0 ? Stations[0].Location : FVector(0.f, -1200.f, 140.f), Props);
    UMaterialData* LabLavaData = PlayRoomLoadNamedMaterial(TEXT("Basalt"));
    if (!LabLavaData) { LabLavaData = Materials.FindRef(EMaterialType::Stone); }
    UMaterialData* LabIronData = PlayRoomLoadNamedMaterial(TEXT("Iron"));
    if (!LabIronData) { LabIronData = Materials.FindRef(EMaterialType::Metal); }
    PlayRoomBuildLavaStation(World, LabLavaData, PlayRoomLoadNamedMaterial(TEXT("Copper")),
        LabIronData, Stations.Num() > 3 ? Stations[3].Location : FVector(2400.f, -1200.f, 140.f), Props);
    PlayRoomBuildFlowStation(World, Materials.FindRef(EMaterialType::Water),
        Materials.FindRef(EMaterialType::Stone),
        Stations.Num() > 4 ? Stations[4].Location : FVector(3200.f, -1200.f, 140.f), Props);
    PlayRoomBuildGravityStation(World, Materials.FindRef(EMaterialType::Stone),
        Materials.FindRef(EMaterialType::Wood),
        Stations.Num() > 6 ? Stations[6].Location : FVector(4800.f, -1200.f, 140.f), Props);

    // Места под GC-объекты: пустые якоря/маркеры, сами Geometry Collections не делаем.
    for (const FVector& AnchorLocation : {FVector(700, 700, 0), FVector(-700, 700, 0),
                                          FVector(700, -700, 0), FVector(-700, -700, 0)})
    {
        AActor* Anchor = PlayRoomSpawnRootedActor(World, AnchorLocation * RoomScale);
        if (Anchor)
        {
            Anchor->Tags.Add(TEXT("GCAnchor"));
            GCAnchors.Add(Anchor);
        }
    }

    // Три монстра CR4. Definition ищется в canonical-данных по CreatureId;
    // если ассет/запись не найдена — компонент работает без профиля сопротивлений.
    // LOG-44: gated by bSpawnMonsters (off for peaceful effect playtest).
    if (bSpawnMonsters)
    {
    Devourer = PlayRoomSpawnMonster(World, FVector(600, -400, 0) * RoomScale, 300.0f);
    if (Devourer)
    {
        PlayRoomAddBehavior<UDevourerBehaviorComponent>(
            Devourer, PlayRoomFindDefinition(TEXT("Devourer")));
    }

    Scorpion = PlayRoomSpawnMonster(World, FVector(-600, -500, 0) * RoomScale, 150.0f);
    if (Scorpion)
    {
        UScorpionBehaviorComponent* Behavior = PlayRoomAddBehavior<UScorpionBehaviorComponent>(
            Scorpion, PlayRoomFindDefinition(TEXT("Scorpion")));
        Behavior->PatrolPoints = {FVector(-600, -500, 0) * RoomScale, FVector(-600, -200, 0) * RoomScale, FVector(-300, -200, 0) * RoomScale};
    }

    Yearner = PlayRoomSpawnMonster(World, FVector(0, 600, 0) * RoomScale, 100.0f);
    if (Yearner)
    {
        UYearnerBehaviorComponent* Behavior = NewObject<UYearnerBehaviorComponent>(Yearner);
        Behavior->Definition = PlayRoomFindDefinition(TEXT("Yearner"));
        Behavior->bAutoStart = false;
        Behavior->AnchorBody = YearnerAnchorBody;
        Yearner->AddInstanceComponent(Behavior);
        Behavior->RegisterComponent();
    }
    }

    bRoomBuilt = (bSpawnMonsters ? (Devourer && Scorpion && Yearner) : true) && GCAnchors.Num() == 4;
    return bRoomBuilt;
}
