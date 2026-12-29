#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Physics/StellarPhysics.h"
#include "ZoneSaveGame.generated.h"

// WD3 (planet blocker, CANON §11): zones remember destruction/creation/
// transformation. CANON_CLARIFICATION (user, 2026-11-19): Forgetfulness NEVER
// arrives on its own — no timer, no N-game-day expiry. It comes ONLY from
// player action, through UZoneStateSubsystem::ForgetZone. CANON.md:339
// ("Forgetfulness через N игровых дней") is outdated; the canon edit belongs
// to the human (§14).

UENUM(BlueprintType)
enum class EZoneChangeType : uint8
{
    Destroyed,
    Created,
    Transformed
};

// One remembered change to a voxel/block/object inside a zone. Deliberately
// decoupled from Runes/* (read-only for WD3): voxel changes address a cell of
// the zone's sparse grid (RuneRoomSparseVoxel::FSnapshot cell domain, see
// RuneRoomSparseVoxel.h FCell/FCellId), block/object changes use TargetId +
// Position. MaterialId is a name so it can carry an EMaterialType name or a
// UMaterialData asset id without a hard dependency.
USTRUCT(BlueprintType)
struct FZoneChangeRecord
{
    GENERATED_BODY()

    // Identity of the changed block/object inside the zone (e.g. actor name).
    // NAME_None is allowed for pure voxel-cell records addressed by VoxelCell.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|ZoneState")
    FName TargetId;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|ZoneState")
    EZoneChangeType ChangeType = EZoneChangeType::Destroyed;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|ZoneState")
    FName MaterialId;

    // World position of the changed block/object, cm.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|ZoneState")
    FVector Position = FVector::ZeroVector;

    // Sparse-voxel cell coordinates; zero for non-voxel targets.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|ZoneState")
    FIntVector VoxelCell = FIntVector::ZeroValue;
};

// UHT forbids nested containers in UPROPERTY (a TMap value can not be a
// TArray), so the per-zone record array travels inside this USTRUCT wrapper.
USTRUCT()
struct FZoneChangeRecordList
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<FZoneChangeRecord> Records;
};

// Unified serializable per-body state container (Gate C, pre-WD3): charge,
// humidity, temperatures, EM fields and per-source magic injection live in ONE
// place so a save round-trips the whole body instead of scattered fields.
// Plain reflected values (no Runes/* dependency) populated at save time.
USTRUCT(BlueprintType)
struct FBodyStateContainer
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    float StoredCharge = 0.f;

    // Conduction network, independent of rune storage.
    UPROPERTY() float NetworkChargeC = 0.f;
    UPROPERTY() double JouleCarryJ = 0.;
    // Unspent source only. Contact geometry, currents and B are derived.
    UPROPERTY() float InjectionA = 0.f;
    UPROPERTY() float InjectionRemainingS = 0.f;
    // Negative one marks legacy saves where the first contact was not recorded.
    UPROPERTY() float ContactWaitS = -1.f;

    // Kept distinct: a stellar field can affect interactions before the actor
    // itself is dilated. Old saves have the ordinary clock on both channels.
    // Optional on older frames. The solver's mass is an aggregate, never a new ledger entry.
    UPROPERTY() int32 StellarVersion = 0;
    UPROPERTY() FStellarState Stellar;
    UPROPERTY() float StellarBaseGravityZ = 0.f;
    UPROPERTY() float StellarK = 0.f;
    UPROPERTY() float StellarEntropy = 0.f;
    UPROPERTY() float StellarVoid = 0.f;
    UPROPERTY() float StellarLight = 0.f;
    UPROPERTY() FVector StellarMagnetic = FVector::ZeroVector;
    UPROPERTY() uint8 SimulationTier = 0;
    UPROPERTY() float MediumElapsedS = 0.f;
    UPROPERTY() float ImportanceRemainingS = 0.f;
    UPROPERTY() int32 FarHour = -1;
    UPROPERTY() float ProcessRate = 1.f;
    UPROPERTY() float ActorRate = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    float Humidity = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    float TemperatureK = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    float SurfaceTemperatureK = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    float CoreTemperatureK = 0.f;

    // EM field scalars keyed by field name (ElectricPotential, MagneticField, ...).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    TMap<FName, float> EMFields;

    // Injected magic joules keyed by source (Cast, Supernova, ...).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|BodyState")
    TMap<FName, float> InjectionJBySource;
};

UENUM()
enum class EZoneBodyRole : uint8 { Source, Side, Chip, Dust, Tombstone };

USTRUCT()
struct FZoneCompositionEntry
{
    GENERATED_BODY()
    UPROPERTY() FName CatalogId;
    UPROPERTY() float Fraction = 0.f;
    UPROPERTY() float Rho = 0.f;
    UPROPERTY() float Cp = 0.f;
    UPROPERTY() float L = 0.f;
};

USTRUCT()
struct FZoneFieldPart
{
    GENERATED_BODY()
    UPROPERTY() FName Family;
    UPROPERTY() FVector Axis = FVector::UpVector;
    UPROPERTY() FVector Origin = FVector::ZeroVector;
    UPROPERTY() float SkinCm = 1.f;
    UPROPERTY() int32 Seed = 0;
    UPROPERTY() float ScaleCm = 10.f;
    UPROPERTY() TArray<FZoneCompositionEntry> Entries;
};

USTRUCT()
struct FZonePolyPart
{
    GENERATED_BODY()
    UPROPERTY() FName MaterialId;
    UPROPERTY() double FillFraction = 1.0;
    UPROPERTY() TArray<FVector> V;
    UPROPERTY() TArray<int32> I;
    UPROPERTY() TArray<uint8> TriSlot;
};

USTRUCT()
struct FZoneBodyRecord
{
    GENERATED_BODY()
    UPROPERTY() FName BodyId;
    UPROPERTY() FName ParentId;
    UPROPERTY() int32 CutOrdinal = 0;
    UPROPERTY() EZoneBodyRole Role = EZoneBodyRole::Source;
    UPROPERTY() FName MaterialId;
    UPROPERTY() FTransform WorldXf = FTransform::Identity;
    UPROPERTY() FVector LinearVelocityCmS = FVector::ZeroVector;
    UPROPERTY() FVector AngularVelocityRadS = FVector::ZeroVector;
    // Derived SI snapshot for the common material ledger. Velocity remains
    // the restore input, so reopening never applies an extra impulse.
    UPROPERTY() FVector AngularMomentumKgM2S = FVector::ZeroVector;
    UPROPERTY() double HomogeneousVolumeM3 = 0.;
    UPROPERTY() double MassKg = 0.0;
    UPROPERTY() double InternalEnergyJ = 0.0;
    UPROPERTY() float SolidFraction = 1.f;
    UPROPERTY() FBodyStateContainer State;
    UPROPERTY() float OxidationLevel = 0.f;
    UPROPERTY() float ContactReactionProgress = 0.f;
    UPROPERTY() float TransformProgressSeconds = 0.f;
    UPROPERTY() float MagnetizationLevel = 0.f;
    UPROPERTY() float PlasticDeformation = 0.f;
    UPROPERTY() float ElectricalConductivity = 0.f;
    UPROPERTY() bool bIsBurning = false;
    UPROPERTY() float RemainingFuelSeconds = 0.f;
    UPROPERTY() float FuelTotalSeconds = 0.f;
    UPROPERTY() bool bNodesInitialized = false;
    UPROPERTY() float AmbientK = 293.15f;
    UPROPERTY() bool bThermalTarget = false;
    UPROPERTY() bool bCatalogBody = false;
    UPROPERTY() TArray<FZonePolyPart> Parts;
    UPROPERTY() TArray<FZoneFieldPart> Fields;
};

// Disk payload for zone persistence. One slot per zone (ZoneState_<ZoneId>,
// user index 0): isolation between zones is physical, and ForgetZone deletes
// exactly one zone's traces. The TMap keeps the zone->records shape even
// though a per-zone slot carries a single entry.
UCLASS()
class GAME_API UZoneSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    // Bump on any payload shape change; loaders migrate older versions. Set NOW
    // (pre-WD3, no saves exist) so migration is cheap later.
    UPROPERTY()
    int32 SchemaVersion = 1;

    UPROPERTY()
    TMap<FName, FZoneChangeRecordList> Zones;

    // Per-body unified state, keyed by body/actor id.
    UPROPERTY()
    TMap<FName, FBodyStateContainer> Bodies;

    // Unique save-slot name for a zone: ZoneState_<ZoneId>.
    UPROPERTY()
    TMap<FName, FZoneBodyRecord> BodyRecords;

    static FString ZoneSlotName(FName ZoneId);
    static FString ZoneSlotFilePath(FName ZoneId);
};
