#pragma once

// B2/ROOM1: играбельная комната 20x20 м (2000x2000 uu).
// Все числа в C++; Blueprint только отображает. Материалы берутся из
// ассетов UMaterialData (Content/SangiusTerra/Data/Materials) через
// AssetRegistry; плотность/тепло — из данных (ToProfile), не руками.
// Гравитация — дефолт UE (-980 см/с²), не меняется. Terrain-воксели не трогаем.

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Materials/MaterialProfile.h"
#include "PlayRoomGameMode.generated.h"

class UMaterialData;
class AActor;

/** Роль геометрического куска комнаты. */
UENUM()
enum class EPlayRoomRole : uint8
{
    Floor,
    Wall,
    Beam,
    Door,
    Basin,
    Water,
    HeatSource,
    YearnerAnchor
};

UENUM()
enum class EPlayRoomStation : uint8
{
    ReactiveFloor,
    Thermal,
    Timber,
    Lava,
    Flow,
    Cut,
    Gravity
};

USTRUCT()
struct FPlayRoomStation
{
    GENERATED_BODY()

    UPROPERTY()
    EPlayRoomStation Id = EPlayRoomStation::ReactiveFloor;

    UPROPERTY()
    FVector Location = FVector::ZeroVector;

    UPROPERTY()
    TObjectPtr<AActor> Marker = nullptr;
};

/** Кусок комнаты: актор + материал из ассета + профиль из данных. */
USTRUCT()
struct FPlayRoomPiece
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<AActor> Actor = nullptr;

    UPROPERTY()
    EPlayRoomRole Role = EPlayRoomRole::Floor;

    UPROPERTY()
    EMaterialType Material = EMaterialType::Stone;

    UPROPERTY()
    FMaterialProfile Profile;
};

UCLASS()
class GAME_API APlayRoomGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    APlayRoomGameMode();

    /** Сторона комнаты, uu (200 м playroom, x10). */
    static constexpr float RoomSizeUU = 20000.0f;

    /** Начальная температура источника тепла, K (выше окружающей 293 K). */
    static constexpr float HeatSourceTemperatureK = 800.0f;

    /** LOG-44: spawn the CR4 monsters. Off by default for peaceful effect playtest
     *  (owner request 2026-11-23); automation helpers enable it explicitly. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PlayRoom")
    bool bSpawnMonsters = false;

    virtual void BeginPlay() override;

    /** Строит комнату. Идемпотентен. false — если материалы не найдены в ассетах. */
    bool BuildPlayRoom();

    bool IsRoomBuilt() const { return bRoomBuilt; }
    const TArray<FPlayRoomPiece>& GetPieces() const { return Pieces; }
    const TArray<FPlayRoomStation>& GetStations() const { return Stations; }
    UMaterialData* GetMaterialData(EMaterialType Type) const;

    AActor* GetDevourer() const { return Devourer; }
    AActor* GetScorpion() const { return Scorpion; }
    AActor* GetYearner() const { return Yearner; }
    const TArray<TObjectPtr<AActor>>& GetGCAnchors() const { return GCAnchors; }
    const TArray<TObjectPtr<AActor>>& GetProps() const { return Props; }

private:
    UPROPERTY(Transient)
    TArray<FPlayRoomPiece> Pieces;

    UPROPERTY(Transient)
    TArray<FPlayRoomStation> Stations;

    UPROPERTY(Transient)
    TMap<EMaterialType, TObjectPtr<UMaterialData>> Materials;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Devourer;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Scorpion;

    UPROPERTY(Transient)
    TObjectPtr<AActor> Yearner;

    /** Пустые точки спавна под будущие Geometry Collections (сами GC не делаем). */
    UPROPERTY(Transient)
    TArray<TObjectPtr<AActor>> GCAnchors;

    /** Играбельные предметы PLAY1: live material+rune physics. Вне Pieces (B2 не трогать). */
    UPROPERTY(Transient)
    TArray<TObjectPtr<AActor>> Props;

    bool bRoomBuilt = false;
};
