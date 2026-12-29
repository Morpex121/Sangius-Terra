#pragma once

// Feature 10 (owner-approved): zoned ~2km polygon (200000 uu) for testing all
// schools/materials. Separate build path from APlayRoomGameMode — the playroom
// and its gates stay untouched. Zones: forest / ground / river+lake / mountain /
// lava / props. Physics profiles come from UMaterialData assets (ToProfile),
// visuals from the data-driven resolver or explicit pack materials.

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Materials/MaterialProfile.h"
#include "PolygonGameMode.generated.h"

class UMaterialData;
class AActor;

/** Zone of the 2km polygon. */
UENUM()
enum class EPolygonZone : uint8
{
    Forest,
    Ground,
    Water,
    Mountain,
    Lava,
    Props
};

/** Polygon prop: actor + zone + material class + asset-backed profile. */
USTRUCT()
struct FPolygonProp
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<AActor> Actor = nullptr;

    UPROPERTY()
    EPolygonZone Zone = EPolygonZone::Props;

    UPROPERTY()
    EMaterialType Material = EMaterialType::Stone;

    UPROPERTY()
    FMaterialProfile Profile;
};

UCLASS()
class GAME_API APolygonGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    APolygonGameMode();

    /** Floor side, uu (~2km owner-approved polygon). */
    static constexpr float PolygonSizeUU = 200000.0f;

    /** Largest zone radius, uu (feature 21: water covers lake + 400 m river).
        Per-zone radii come from GetZoneRadiusUU; this stays the global cap. */
    static constexpr float ZoneRadiusUU = 52000.0f;

    /** Zone center on the floor (PlayerStart sits at the origin between zones). */
    static FVector GetZoneCenter(EPolygonZone Zone);

    /** Per-zone placement radius, uu (feature 21 owner-approved target sizes). */
    static float GetZoneRadiusUU(EPolygonZone Zone);

    /** Zone actor tag (Zone_Forest / Zone_Ground / ...). */
    static FName GetZoneTag(EPolygonZone Zone);

    virtual void BeginPlay() override;

    /** Builds the zoned polygon. Idempotent. false if material assets missing. */
    bool BuildPolygon();

    bool IsPolygonBuilt() const { return bPolygonBuilt; }
    const TArray<FPolygonProp>& GetProps() const { return Props; }

    /** Feature 21: dense continuous grass carpet — four quadrant HISM actors
        (~3 m spacing, hundreds of thousands of instances, 150-300 m cull).
        Visual-only; fire spread is carried by the bounded flammable Prop_Grass
        subset (spacing < FireSpreadRadiusCm 3000 uu). */
    const TArray<TObjectPtr<AActor>>& GetGrassCarpets() const { return GrassCarpets; }
    int32 GetGrassCarpetInstanceCount() const;
    UMaterialData* GetMaterialData(EMaterialType Type) const;
    AActor* GetFloor() const { return Floor; }
    AActor* GetPlayerStart() const { return StartSpot; }

private:
    UPROPERTY(Transient)
    TArray<FPolygonProp> Props;

    UPROPERTY(Transient)
    TMap<EMaterialType, TObjectPtr<UMaterialData>> Materials;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Floor;

    UPROPERTY(Transient)
    TObjectPtr<AActor> StartSpot;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AActor>> GrassCarpets;

    bool bPolygonBuilt = false;
};
