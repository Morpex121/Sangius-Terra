// Feature 10 gate: the zoned ~2km polygon builds as a SEPARATE game mode (the
// playroom and its gates stay untouched). Zones exist with tagged props, the
// floor is ~200000 uu, every prop carries a live asset-backed MaterialState
// profile, and the layout stays bounded (feature 21: DENSE floor-wide zones,
// capped total prop count, HISM grass with distance culling, small simulating-
// body budget — far props stay static).
// Unity-build discipline (AGENTS §3): PolygonTest* prefix, no file-scope using.

#include "PolygonGameMode.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Data/MaterialData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Components/PrimitiveComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RunePhysicsComponent.h"

namespace
{
    int32 PolygonTestCountZone(const TArray<FPolygonProp>& Props, EPolygonZone Zone)
    {
        int32 Count = 0;
        for (const FPolygonProp& Prop : Props)
        {
            if (Prop.Zone == Zone && Prop.Actor)
            {
                ++Count;
            }
        }
        return Count;
    }

    int32 PolygonTestCountTag(const TArray<FPolygonProp>& Props, const TCHAR* Tag)
    {
        int32 Count = 0;
        for (const FPolygonProp& Prop : Props)
        {
            if (Prop.Actor && Prop.Actor->Tags.Contains(FName(Tag)))
            {
                ++Count;
            }
        }
        return Count;
    }

    const FPolygonProp* PolygonTestFindTag(const TArray<FPolygonProp>& Props, const TCHAR* Tag)
    {
        for (const FPolygonProp& Prop : Props)
        {
            if (Prop.Actor && Prop.Actor->Tags.Contains(FName(Tag)))
            {
                return &Prop;
            }
        }
        return nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPolygon2kmZonesTest,
    "Game.Levels.Polygon2kmZones",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPolygon2kmZonesTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("Polygon2kmZonesWorld"));
    APolygonGameMode* GameMode = World.Get() ? World.Get()->SpawnActor<APolygonGameMode>() : nullptr;
    if (!TestNotNull(TEXT("polygon game mode created"), GameMode))
    {
        return false;
    }
    if (!TestTrue(TEXT("polygon built from material assets"), GameMode->BuildPolygon()))
    {
        return false;
    }
    const int32 PropCount = GameMode->GetProps().Num();
    TestTrue(TEXT("build is idempotent"), GameMode->BuildPolygon());
    TestEqual(TEXT("rebuild does not duplicate props"), GameMode->GetProps().Num(), PropCount);

    // Floor ~2km and a central PlayerStart.
    AActor* Floor = GameMode->GetFloor();
    if (!TestNotNull(TEXT("floor spawned"), Floor))
    {
        return false;
    }
    FVector Origin = FVector::ZeroVector;
    FVector Extent = FVector::ZeroVector;
    Floor->GetActorBounds(false, Origin, Extent);
    TestTrue(TEXT("floor size X is 200000 uu"), FMath::IsNearlyEqual(Extent.X * 2.0f, 200000.0f, 1.0f));
    TestTrue(TEXT("floor size Y is 200000 uu"), FMath::IsNearlyEqual(Extent.Y * 2.0f, 200000.0f, 1.0f));
    AActor* Start = GameMode->GetPlayerStart();
    if (TestNotNull(TEXT("player start spawned"), Start))
    {
        TestTrue(TEXT("player start in the central area"), Start->GetActorLocation().Size2D() < 5000.0f);
    }

    // Material classes come from UMaterialData assets, not inline profiles.
    const EMaterialType Required[] = {
        EMaterialType::Stone, EMaterialType::Wood, EMaterialType::Metal, EMaterialType::Water};
    for (EMaterialType Type : Required)
    {
        UMaterialData* Data = GameMode->GetMaterialData(Type);
        if (TestNotNull(TEXT("material data asset loaded"), Data))
        {
            TestTrue(TEXT("material asset lives in Content/SangiusTerra/Data/Materials"),
                Data->GetPathName().StartsWith(TEXT("/Game/SangiusTerra/Data/Materials")));
        }
    }

    // Every zone is populated and tagged; feature 21 makes zones DENSE and FULL
    // and spreads them across the 2 km floor, while the total prop count stays
    // bounded (perf cap; the grass carpet is instanced, not per-prop actors).
    const TArray<FPolygonProp>& Props = GameMode->GetProps();
    TestTrue(TEXT("prop count bounded (dense zones, capped budget)"), Props.Num() <= 2500);
    TestTrue(TEXT("forest zone populated"), PolygonTestCountZone(Props, EPolygonZone::Forest) >= 10);
    TestTrue(TEXT("ground zone populated"), PolygonTestCountZone(Props, EPolygonZone::Ground) >= 4);
    TestTrue(TEXT("water zone populated"), PolygonTestCountZone(Props, EPolygonZone::Water) >= 5);
    TestTrue(TEXT("mountain zone populated"), PolygonTestCountZone(Props, EPolygonZone::Mountain) >= 8);
    TestTrue(TEXT("lava zone populated"), PolygonTestCountZone(Props, EPolygonZone::Lava) >= 5);
    TestTrue(TEXT("props zone has >= 150 interact props (yard + floor scatter)"), PolygonTestCountZone(Props, EPolygonZone::Props) >= 150);
    TestEqual(TEXT("river strip + lake surface"), PolygonTestCountTag(Props, TEXT("Prop_WaterSurface")), 2);

    // Feature 21 zone spread: centers reach ±600-800 m so the zones fill the
    // 2 km polygon instead of huddling near the origin.
    TestTrue(TEXT("forest zone spread west (<= -600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Forest).X <= -60000.f);
    TestTrue(TEXT("ground zone spread west (<= -600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Ground).X <= -60000.f);
    TestTrue(TEXT("water zone spread east (>= 600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Water).X >= 60000.f);
    TestTrue(TEXT("mountain zone spread east (>= 600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Mountain).X >= 60000.f);
    TestTrue(TEXT("lava zone spread south (<= -600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Lava).Y <= -60000.f);
    TestTrue(TEXT("props zone spread north (>= 600 m)"), APolygonGameMode::GetZoneCenter(EPolygonZone::Props).Y >= 60000.f);

    // Feature 21 owner-approved target densities: forest 800-1500 trees + dense
    // undergrowth, mountain ~250 rocks, lava ~120 rocks, lake 200x150 m mirror,
    // river 400x30 m strip, ~150 floor-wide scatter props, and a CONTINUOUS
    // floor-wide HISM grass carpet (hundreds of thousands of instances).
    const int32 TreeCount = PolygonTestCountTag(Props, TEXT("Prop_Tree"));
    TestTrue(TEXT("forest has 800-1500 trees"), TreeCount >= 800 && TreeCount <= 1500);
    TestTrue(TEXT("forest has dense undergrowth"), PolygonTestCountTag(Props, TEXT("Prop_Bush")) >= 150);
    TestTrue(TEXT("flammable grass subset for fire spread"), PolygonTestCountTag(Props, TEXT("Prop_Grass")) >= 100);
    TestTrue(TEXT("mountain is a ~250-rock massif"), PolygonTestCountTag(Props, TEXT("Prop_Stone")) >= 250);
    TestTrue(TEXT("lava field has ~120 lava rocks"), PolygonTestCountTag(Props, TEXT("Prop_LavaRock")) >= 120);
    TestTrue(TEXT("lava flows present"), PolygonTestCountTag(Props, TEXT("Prop_LavaFlow")) >= 1);
    TestTrue(TEXT("varied props scattered across the floor"), PolygonTestCountTag(Props, TEXT("Prop_Scatter")) >= 120);
    // Continuous carpet: HISM instances (visual) — hundreds of thousands, cheap,
    // no bodies; four quadrant actors cover the whole floor.
    TestTrue(TEXT("grass carpets exist (four quadrant HISM actors)"), GameMode->GetGrassCarpets().Num() >= 4);
    TestTrue(TEXT("grass carpet is dense (>= 100000 HISM instances)"),
        GameMode->GetGrassCarpetInstanceCount() >= 100000);
    // Distance optimization: every carpet component is a HISM with a bounded
    // cull distance (far grass culled, near grass full — render LOD).
    int32 PolygonTestHismCount = 0;
    for (const TObjectPtr<AActor>& Carpet : GameMode->GetGrassCarpets())
    {
        if (!Carpet)
        {
            continue;
        }
        TArray<UHierarchicalInstancedStaticMeshComponent*> HISMs;
        Carpet->GetComponents<UHierarchicalInstancedStaticMeshComponent>(HISMs);
        for (const UHierarchicalInstancedStaticMeshComponent* HISM : HISMs)
        {
            ++PolygonTestHismCount;
            int32 StartCull = 0;
            int32 EndCull = 0;
            HISM->GetCullDistances(StartCull, EndCull);
            TestTrue(TEXT("grass HISM cull distance is set (150-300 m)"),
                StartCull > 0 && EndCull >= StartCull && EndCull <= 30000);
        }
    }
    TestTrue(TEXT("grass carpets use HISM components (LOD + culling)"), PolygonTestHismCount >= 4);
    const FPolygonProp* Lake = PolygonTestFindTag(Props, TEXT("Prop_Lake"));
    if (TestNotNull(TEXT("big lake surface present"), Lake))
    {
        FVector LakeOrigin = FVector::ZeroVector;
        FVector LakeExtent = FVector::ZeroVector;
        Lake->Actor->GetActorBounds(false, LakeOrigin, LakeExtent);
        TestTrue(TEXT("lake is 200 m wide (>= 20000 uu)"), LakeExtent.X * 2.0f >= 20000.0f);
        TestTrue(TEXT("lake is 150 m deep (>= 15000 uu)"), LakeExtent.Y * 2.0f >= 15000.0f);
        TestTrue(TEXT("lake is a buoyancy water volume"),
            Lake->Actor->Tags.Contains(URuneBuoyancyComponent::WaterVolumeTag));
    }
    const FPolygonProp* River = PolygonTestFindTag(Props, TEXT("Prop_River"));
    if (TestNotNull(TEXT("river strip present"), River))
    {
        FVector RiverOrigin = FVector::ZeroVector;
        FVector RiverExtent = FVector::ZeroVector;
        River->Actor->GetActorBounds(false, RiverOrigin, RiverExtent);
        TestTrue(TEXT("river is 400 m long (>= 40000 uu)"), RiverExtent.X * 2.0f >= 40000.0f);
        TestTrue(TEXT("river is ~30 m wide"), FMath::IsNearlyEqual(RiverExtent.Y * 2.0f, 3000.0f, 100.0f));
        TestTrue(TEXT("river is a buoyancy water volume"),
            River->Actor->Tags.Contains(URuneBuoyancyComponent::WaterVolumeTag));
    }

    // Per-prop wiring: live MaterialState with an asset-backed profile, rune
    // physics, zone tag, and placement inside the zone radius (cast-reachable).
    const EPolygonZone AllZones[] = {
        EPolygonZone::Forest, EPolygonZone::Ground, EPolygonZone::Water,
        EPolygonZone::Mountain, EPolygonZone::Lava, EPolygonZone::Props};
    for (const FPolygonProp& Prop : Props)
    {
        if (!TestNotNull(TEXT("prop actor valid"), Prop.Actor.Get()))
        {
            continue;
        }
        UMaterialStateComponent* State = Prop.Actor->FindComponentByClass<UMaterialStateComponent>();
        if (!TestNotNull(TEXT("prop has material state"), State))
        {
            continue;
        }
        TestTrue(TEXT("profile density from asset data"), State->Profile.Density_kgm3 > 0.0f);
        TestTrue(TEXT("profile named from asset data"), State->Profile.MaterialName != NAME_None);
        TestNotNull(TEXT("prop has rune physics"), Prop.Actor->FindComponentByClass<URunePhysicsComponent>());
        bool bInZone = false;
        const FVector PropLocation = Prop.Actor->GetActorLocation();
        // Feature 21: every prop stays on the 2 km floor.
        const bool bOnFloor = FMath::Abs(PropLocation.X) <= 100000.f && FMath::Abs(PropLocation.Y) <= 100000.f;
        if (!bOnFloor)
        {
            FString TagList;
            for (const FName& Tag : Prop.Actor->Tags) { TagList += Tag.ToString() + TEXT(","); }
            UE_LOG(LogTemp, Warning, TEXT("POLYGON-FLOOR-DIAG actor=%s tags=%s loc=(%.1f,%.1f,%.1f) zone=%d"),
                *Prop.Actor->GetName(), *TagList, PropLocation.X, PropLocation.Y, PropLocation.Z,
                static_cast<int32>(Prop.Zone));
        }
        TestTrue(TEXT("prop stays on the 2 km floor"), bOnFloor);
        for (EPolygonZone Zone : AllZones)
        {
            if (Prop.Zone == Zone && Prop.Actor->Tags.Contains(APolygonGameMode::GetZoneTag(Zone)))
            {
                bInZone = true;
                if (Zone == EPolygonZone::Props)
                {
                    // The Props zone also scatters static props across the whole
                    // floor (Prop_Scatter) — bounded by the floor check above,
                    // not by the yard radius.
                    continue;
                }
                const FVector Delta = PropLocation - APolygonGameMode::GetZoneCenter(Zone);
                TestTrue(TEXT("prop inside its zone radius"), Delta.Size2D() <= APolygonGameMode::GetZoneRadiusUU(Zone));
            }
        }
        TestTrue(TEXT("prop carries its zone tag"), bInZone);
        if (Prop.Material == EMaterialType::Wood)
        {
            TestTrue(TEXT("wood props are flammable (asset flag)"), State->Profile.bIsFlammable);
        }
        if (Prop.Actor->Tags.Contains(FName(TEXT("Prop_Grass"))))
        {
            TestEqual(TEXT("grass is flammable Wood (fire spreads across it)"), Prop.Material, EMaterialType::Wood);
        }
        if (Prop.Actor->Tags.Contains(FName(TEXT("Prop_WaterSurface"))))
        {
            TestTrue(TEXT("water surfaces are freezable (asset flag)"), State->Profile.bIsFreezable);
        }
        if (Prop.Zone == EPolygonZone::Lava)
        {
            TestTrue(TEXT("lava zone props are hot"), State->Profile.Temperature_K > 293.0f);
        }
    }

    // Molten pool demo: liquid phase above the asset melting point.
    const FPolygonProp* Pool = PolygonTestFindTag(Props, TEXT("Prop_LavaPool"));
    if (TestNotNull(TEXT("lava pool present"), Pool))
    {
        TestEqual(TEXT("lava pool is molten"), Pool->Profile.Phase, EMaterialPhase::Liquid);
        TestTrue(TEXT("lava pool above melting point"), Pool->Profile.Temperature_K > Pool->Profile.MeltingPoint_K);
    }

    // Ice tile starts frozen solid (Isa demo target).
    const FPolygonProp* Ice = PolygonTestFindTag(Props, TEXT("Prop_IceTile"));
    if (TestNotNull(TEXT("ice tile present"), Ice))
    {
        TestEqual(TEXT("ice tile solid"), Ice->Profile.Phase, EMaterialPhase::Solid);
        TestTrue(TEXT("ice tile at/below freeze point"), Ice->Profile.Temperature_K <= 273.0f);
    }

    // Mountain has simulating bodies for Gebo wells.
    int32 SimulatingStones = 0;
    for (const FPolygonProp& Prop : Props)
    {
        if (Prop.Zone == EPolygonZone::Mountain && Prop.Actor)
        {
            if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Prop.Actor->GetRootComponent()))
            {
                if (Prim->IsSimulatingPhysics())
                {
                    ++SimulatingStones;
                }
            }
        }
    }
    TestTrue(TEXT("mountain has simulating stones for Gebo"), SimulatingStones >= 1);
    TestTrue(TEXT("mountain simulating stones stay a few (massif is static)"), SimulatingStones <= 6);

    // Feature 21 perf bound (sim-LOD): dense zones are static (trees/rocks/grass
    // HISM carry no physics), far floor scatter NEVER simulates; simulating
    // bodies stay under RuneActiveBodyBudget (200), near-zone only.
    int32 SimulatingTotal = 0;
    int32 SimulatingScatter = 0;
    int32 SimulatingTrees = 0;
    for (const FPolygonProp& Prop : Props)
    {
        if (Prop.Actor)
        {
            if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Prop.Actor->GetRootComponent()))
            {
                if (Prim->IsSimulatingPhysics())
                {
                    ++SimulatingTotal;
                    if (Prop.Actor->Tags.Contains(FName(TEXT("Prop_Scatter"))))
                    {
                        ++SimulatingScatter;
                    }
                    if (Prop.Actor->Tags.Contains(FName(TEXT("Prop_Tree"))))
                    {
                        ++SimulatingTrees;
                    }
                }
            }
        }
    }
    TestTrue(TEXT("simulating body budget bounded across the polygon"), SimulatingTotal <= 200);
    TestTrue(TEXT("simulating bodies stay a small fraction of the budget"), SimulatingTotal <= 40);
    TestEqual(TEXT("far floor scatter props never simulate (sim-LOD)"), SimulatingScatter, 0);
    TestEqual(TEXT("trees stay static (no physics)"), SimulatingTrees, 0);

    // Owner decision (feature 7) carries over: no giant cliff towers anywhere.
    int32 CliffCount = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It)
    {
        if (It->Tags.Contains(FName(TEXT("Prop_Cliff"))))
        {
            ++CliffCount;
        }
    }
    TestEqual(TEXT("no Prop_Cliff actors in the polygon"), CliffCount, 0);

    return true;
}
