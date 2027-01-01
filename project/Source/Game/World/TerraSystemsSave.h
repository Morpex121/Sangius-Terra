#pragma once
#include "CoreMinimal.h"
#include "World/ZoneSaveGame.h"
#include "TerraSystemsSave.generated.h"

USTRUCT()
struct FTerraDriveState
{
    GENERATED_BODY()
    UPROPERTY() bool Enabled=false;
    UPROPERTY() double X=.01;
    UPROPERTY() double Vapor=0.;
    UPROPERTY() double Speed=0.;
    UPROPERTY() double Kelvin=293.15;
    UPROPERTY() double Energy=0.;
    UPROPERTY() double Heat=0.;
    UPROPERTY() double Work=0.;
    UPROPERTY() double Stop=0.;
    UPROPERTY() double RadiatedJ=0.; // zero for pre-radiator frames
    UPROPERTY() double Elapsed=0.;
};

// Distribution of the basin's vapor fraction. The basin remains the sole
// mass and enthalpy owner. Empty in pre-plume worlds.
USTRUCT()
struct FTerraBasinVapor
{
    GENERATED_BODY()
    UPROPERTY() FVector CenterCm=FVector::ZeroVector;
    UPROPERTY() double TemperatureK=0.;
    // First 125 cells are centered on CenterCm. Each additional page is a 10 m offset.
    UPROPERTY() TArray<double> Moles;
    UPROPERTY() TArray<FIntVector> VaporTiles;
    UPROPERTY() double PendingLocalS=0.;
};

USTRUCT()
struct FTerraIceState
{
    GENERATED_BODY()
    UPROPERTY() FVector Center=FVector::ZeroVector;
    UPROPERTY() float MassKg=0;
    UPROPERTY() float EnergyJ=0;
    UPROPERTY() float ReferenceJ=0;
    UPROPERTY() float TemperatureK=0;
};

USTRUCT()
struct FTerraCutReceipt
{
    GENERATED_BODY()
    UPROPERTY() FName Stock;
    UPROPERTY() double SolidFraction=-1.;
    UPROPERTY() double TimeS=0.;
    UPROPERTY() FName Material;
    UPROPERTY() double InputKg=0;
    UPROPERTY() double InputJ=0;
    UPROPERTY() double OutputJ=0;
    UPROPERTY() double KineticBeforeJ=0.;
    UPROPERTY() double KineticAfterJ=0.;
    // Negative only for legacy receipts and non-rune tools.
    UPROPERTY() bool bImpact=false;
    UPROPERTY() double CutLimitJ=-1.;
    UPROPERTY() double CutWorkJ=0.;
    UPROPERTY() double UnresolvedMotionJ=0.;
    UPROPERTY() double DustJ=0;
    UPROPERTY() bool HasPickup=false;
    UPROPERTY() FVector PickupCm=FVector::ZeroVector;
    UPROPERTY() double DustKg=0;
    // Components partition DustKg, never additional inventory.
    UPROPERTY() TMap<FName,double> DustByMaterialKg;
    // Solid constituent volume, excludes inter-grain voids. Zero means unknown.
    UPROPERTY() double DustSolidM3=0.;
    UPROPERTY() double ChipKg=0;
    UPROPERTY() double RetainedKg=0;
    UPROPERTY() int32 Chips=0;
    UPROPERTY() float TemperatureK=0;
};

USTRUCT()
struct FTerraWellSave
{
    GENERATED_BODY()
    UPROPERTY() FVector CenterCm=FVector::ZeroVector;
    UPROPERTY() float RadiusCm=0;
    UPROPERTY() float BaseMu=0;
    UPROPERTY() float LifeS=0;
    UPROPERTY() int32 Kind=0;
    UPROPERTY() FString Effect;
    bool Valid() const
    {
        return !CenterCm.ContainsNaN() && FMath::IsFinite(RadiusCm) && RadiusCm>0 &&
            FMath::IsFinite(BaseMu) && FMath::IsFinite(LifeS) && LifeS>0 && Kind>=0 && Kind<=2 &&
            (Effect.IsEmpty() || Effect.StartsWith(TEXT("/Game/")));
    }
};

// Partitions of existing .c1.dust records. Never add these to zone mass.
USTRUCT()
struct FTerraWorkshop
{
    GENERATED_BODY()
    UPROPERTY() bool Enabled=false;
    UPROPERTY() int32 Cursor=0;
    UPROPERTY() double ScreenedKg=0.;
    UPROPERTY() double PackedKg=0.;
    UPROPERTY() double ShiftS=0.;
    UPROPERTY() double FoodKg=10.;
    UPROPERTY() double NextDecisionS=0.;
    UPROPERTY() double LastDecisionS=0.;
    UPROPERTY() double Hunger=.2;
    UPROPERTY() double Fatigue=.2;
    UPROPERTY() double Social=.2;
    UPROPERTY() int64 Day=0;
    UPROPERTY() int64 Spent=0;
    UPROPERTY() bool Working=false;
    UPROPERTY() FName CurrentAction=NAME_None;
    UPROPERTY() double DeferredWorkS=0.;
    UPROPERTY() int32 CastIndex=INDEX_NONE;
    UPROPERTY() double CastWorkedS=0.;
    UPROPERTY() double CastDurationS=0.;
    // 0 waiting at deck, 1 outbound, 2 returning with dust, 3 delivered, 4 carried by player.
    UPROPERTY() int32 HaulStage=0;
    UPROPERTY() FVector WorkerCm=FVector::ZeroVector;
};

// Ordered spatial changes to substrate identity, not additional mass reservoirs.
USTRUCT()
struct FTerraSoilChange
{
    GENERATED_BODY()
    UPROPERTY() FVector CenterCm=FVector::ZeroVector;
    UPROPERTY() float RadiusCm=0.f;
    UPROPERTY() FName From;
    UPROPERTY() FName To;
    bool Valid() const
    {
        return !CenterCm.ContainsNaN() && CenterCm.GetAbsMax()<=1.e10 &&
            RadiusCm>0.f && FMath::IsFinite(RadiusCm) && !From.IsNone() && !To.IsNone() && From!=To;
    }
};

USTRUCT()
struct FTerraRegionMemory
{
    GENERATED_BODY()
    UPROPERTY() FIntPoint Coord=FIntPoint::ZeroValue;
    UPROPERTY() FString StableId;
    UPROPERTY() int64 Visits=0;
    UPROPERTY() double ActiveS=0.;
    UPROPERTY() double LastExitS=0.;
};

// The original dust record owns mass. A transfer changes only custody.
USTRUCT()
struct FTerraLotLocation
{
    GENERATED_BODY()
    UPROPERTY() FIntPoint Warehouse=FIntPoint::ZeroValue;
    UPROPERTY() double ChangedS=0.;
    UPROPERTY() int64 Moves=0;
    UPROPERTY() bool InTransit=false;
};

USTRUCT()
struct FTerraBlend
{
    GENERATED_BODY()
    UPROPERTY() int32 First=INDEX_NONE;
    UPROPERTY() int32 Second=INDEX_NONE;
    UPROPERTY() double MixedS=0.;
    UPROPERTY() bool Separated=false;
    // A casting is unary. Its stock remains the original receipt.
    UPROPERTY() bool CastBar=false;
    UPROPERTY() double FillM3=0.;
    UPROPERTY() double CycleJ=0.;
    UPROPERTY() FIntPoint Site=FIntPoint::ZeroValue;
};

UCLASS()
class GAME_API UTerraSystemsSave : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() int64 Generation=0;
    UPROPERTY() FString Transaction;
    UPROPERTY() FString WmsCopper;
    UPROPERTY() int32 WmsStoneVersion=0;
    UPROPERTY() FString WmsStoneDigest;
    UPROPERTY() FString Binding;
    UPROPERTY() int32 WgsResourceVersion=0;
    UPROPERTY() FString WmsResourceDigest;
    // Background relative humidity. Older tagged records used 50 percent.
    UPROPERTY() float BackgroundHumidity=0.5f;
    UPROPERTY() FTerraDriveState LabDrive;
    // Absent in older tagged records. Never resume a tripped circuit on load.
    UPROPERTY() bool bDriveFault=false;
    UPROPERTY() bool bLabHeating=false;
    UPROPERTY() double LabHeatJ=0.;
    UPROPERTY() FString MaterialLedger;
    UPROPERTY() int32 MaterialLedgerVersion=0;
    UPROPERTY() TArray<FTerraCutReceipt> Cuts;
    UPROPERTY() FString CraftHead;
    UPROPERTY() FString ProductionHead;
    UPROPERTY() TArray<double> PackedSeconds;
    UPROPERTY() FTerraWorkshop Workshop;
    UPROPERTY() int32 TerrainSeed=0;
    UPROPERTY() TArray<FTerraRegionMemory> Regions;
    UPROPERTY() TArray<FTerraSoilChange> SoilChanges;
    UPROPERTY() int32 ActiveRegion=INDEX_NONE;
    UPROPERTY() FString WorkshopRegion;
    UPROPERTY() FIntPoint WorkshopCell=FIntPoint::ZeroValue;
    // A reference to the original dust lot, never another copy of matter.
    UPROPERTY() TMap<FName,FIntPoint> PackedAt;
    UPROPERTY() TMap<FName,FTerraLotLocation> Transfers;
    // Last committed cargo operation. Absent on old saves (zero).
    UPROPERTY() int64 LastCargoEvent=0;
    UPROPERTY() TArray<FTerraBlend> Blends;
    UPROPERTY() TMap<FName,FVector> WarehousePositions;
    UPROPERTY() int32 RegionVersion=0;
    UPROPERTY() double GripWorkJ=0.;
    UPROPERTY() double GripCarrierWorkJ=0.;
    UPROPERTY() double LaunchWorkJ=0.;
    UPROPERTY() FVector LaunchImpulseNs=FVector::ZeroVector;
    UPROPERTY() TArray<FZoneBodyRecord> Samples;
    // Optional on older frames. The original five station IDs never move.
    UPROPERTY() FZoneBodyRecord GroundPlate;
    UPROPERTY() int32 LabSceneVersion=0;
    UPROPERTY() FZoneBodyRecord LabPool;
    UPROPERTY() double LabPoolCarryJ=0.;
    UPROPERTY() TMap<FName,FVector2D> LabPoolContacts;
    UPROPERTY() TArray<FZoneBodyRecord> LogPieces;
    UPROPERTY() TArray<FZoneBodyRecord> WoodFines;
    UPROPERTY() float HeatJPerSec=0;
    UPROPERTY() int32 PlayerStateVersion=0;
    UPROPERTY() float PlayerHealth=0.f;
    UPROPERTY() float PlayerStaggerS=0.f;
    UPROPERTY() TMap<FName,float> PlayerEffects;
    UPROPERTY() FVector PlayerCm=FVector::ZeroVector;
    UPROPERTY() FRotator View=FRotator::ZeroRotator;
    UPROPERTY() TArray<FTerraIceState> Ice;
    UPROPERTY() TArray<FTerraWellSave> Wells;
    UPROPERTY() TArray<uint8> LiquidPatch;
    // Stable zone body -> elapsed local contact seconds, unissued joules.
    UPROPERTY() TMap<FName,FVector2D> LakeContacts;
    // Immersion is independent of heat exchange (including a stopped local clock).
    UPROPERTY() bool bHasImmersionSnapshot=false;
    UPROPERTY() TSet<FName> LakeInside;
    UPROPERTY() float LakeMass=0;
    UPROPERTY() float LakeEnergy=0;
    UPROPERTY() FBodyStateContainer LakeElectrical;
    UPROPERTY() FVector LakePatchCenter=FVector::ZeroVector;
    UPROPERTY() float LakeK=0;
    // Tagged legacy saves omit both properties and run at world rate.
    UPROPERTY() double LakeBedHeatJ=0.;
    UPROPERTY() double LakeContactHeatJ=0.;
    UPROPERTY() float LakeProcessRate=1.f;
    UPROPERTY() float LakeActorRate=1.f;
    UPROPERTY() double InjectedJ=0;
    UPROPERTY() double ReturnedJ=0;
    UPROPERTY() double CarryJ=0;
    UPROPERTY() double ClockSeconds=0;
    UPROPERTY() int32 PhysicsPhase=0;
    UPROPERTY() float PhysicsRemainderS=0.f;
    UPROPERTY() float ContactAgeS=0.f;
    // Signed rune units, never coulombs. No source is reapplied on load.
    UPROPERTY() double RunePassiveLoss=0.;
    UPROPERTY() double RuneContactLoss=0.;
    UPROPERTY() double RuneSnapLoss=0.;
    UPROPERTY() bool HasCalendar=false;
    UPROPERTY() double CalendarSeconds=0.;
    UPROPERTY() float CalendarDayLength=0.f;
    UPROPERTY() int32 CalendarHours=0;
    UPROPERTY() float CalendarNextTick=1.f;
    UPROPERTY() FTerraBasinVapor BasinVapor;
    UPROPERTY() TMap<FName,FTerraBasinVapor> VaporFields;
    UPROPERTY() double BasinElapsedS=0.;
    UPROPERTY() double Remainder=0;
    // Older frames advanced the workshop on the observer boundary.
    UPROPERTY() bool bWorkshopIncludesRemainder=false;
};
