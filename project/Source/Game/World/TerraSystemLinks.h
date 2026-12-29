#pragma once
#include "CoreMinimal.h"
#include "World/TerraSystemsSave.h"
#include "ARS/ArsContracts.h"
// Structural calculations are kept outside the world save.
#include "ARS/ArsSpatialPolicy.h"
#include "WMS/WmsDryPlan.h"
#include "ARS/ArsMutableVisualBackend.h"
namespace SmsNative { struct FSmsYardResponse; }
class UWorld;
class AActor;
class UTerraSystemsSave;
class UPrimitiveComponent;
class UCharacterMovementComponent;
class UProceduralMeshComponent;
class APawn;
struct FZoneBodyRecord;

// Per-world adapters. The zone owns all bodies and the world frame is the sole writer.
class FTerraSystemLinks
{
public:
    static bool Bind(UWorld* W);
    static bool Validate(struct FTerraWorldFrame& Frame,const TArray<FZoneBodyRecord>& Rows);
    static bool Seal(UWorld* W,UTerraSystemsSave& Save);
    void Tick(UWorld* W,double Dt,bool Assembled,bool Remote);
    bool AdvanceWorkshop(double Dt,bool Assembled,bool Remote);
    void ManualWorkshop(double Dt,bool Held,const AActor* OperatorActor=nullptr);
    double WorkshopRate(const AActor* OperatorActor) const;
    bool bManual=false;
    FString WorkshopText() const;
    double HaulRemainingS() const;
    FTerraWorkshop Workshop;
    bool bAssembled=false;
    bool bRemote=false;
    bool bWorkshopFault=false;
    TWeakObjectPtr<AActor> WorkshopActor;
    FString MoldNotice;
    double DeckLoadKg=0.;
    double DeckUtilization=0.;
    TSharedPtr<SmsNative::FSmsYardResponse> DeckResponse;
    double DeflectionMm=-1.,DeckTensionPa=0.;
    void TrackRegions(class AStTerrainWorld* Terrain,const FVector& PlayerCm,const FVector& DeckCm,double Dt);
    bool RestoreRegions(const UTerraSystemsSave& S,const class AStTerrainWorld* Terrain);
    void SaveRegions(UTerraSystemsSave& S) const;
    FString RegionText() const;
    FString StockText() const;
    FString NearbyResource(const AActor* Viewer) const;
    FString BrowseWarehouse(const AActor* OperatorActor=nullptr);
    FString PrepareCast(const FVector& PlayerCm,const AActor* OperatorActor,double& V,double& Q) const;
    FString BlendSelected(const FVector& PlayerCm,const AActor* OperatorActor=nullptr);
    FString SortSelected(const FVector& PlayerCm,const AActor* OperatorActor=nullptr);
    FString CastSelected(const FVector& PlayerCm,const AActor* OperatorActor=nullptr);
    FString WorkMold(double Dt,const FVector& PlayerCm,const AActor* OperatorActor,bool ByWorker=false);
    static double MoldSeconds(double M3,double HeatJ);
    static bool MoldCycle(const FTerraCutReceipt& C,double& FillM3,double& CycleJ);
    static FString ProcessingBlock(const FTerraCutReceipt& C,const AActor* OperatorActor,bool Hot);
    static int32 DensityOrder(const FTerraCutReceipt& A,const FTerraCutReceipt& B);
    FString BlendText(int32 Index) const;
    FString LotText(int32 Index) const;
    FString TransferLot(const FVector& PlayerCm);
    double CargoKg() const;
    double CarrierYawInverseMass(const FVector& Point,const FVector& Normal) const;
    void SyncCarrier(APawn* Pawn);
    double UnloadedMassKg(const UCharacterMovementComponent* Move) const;
    FString CargoText() const;
    const FIntPoint* WarehouseOf(FName Stock) const;
    bool LocateDust(int32 Index,const APawn* Player,FVector& OutCm) const;
    bool HasWorkshopSite() const { return !WorkshopRegion.IsEmpty(); }
    const FIntPoint* FindLot(FName Stock) const { return PackedAt.Find(Stock); }
private:
    int32 TerrainSeed=0;
    TArray<FTerraRegionMemory> Regions;
    TMap<FIntPoint,int32> Visited;
    TMap<FName,FIntPoint> PackedAt;
    TArray<double> PackedSeconds;
    TMap<FName,FTerraLotLocation> Transfers;
    TMap<FName,FVector> WarehousePositions;
    TMap<FName,FName> DustIds;
    int32 CarriedIndex=INDEX_NONE;
    int32 BlendInput=INDEX_NONE;
    static double SolidBlendTemperature(const FTerraCutReceipt& A,const FTerraCutReceipt& B);
    TArray<FTerraBlend> Blends;
    TMap<int32,int32> BarOperations;
    TMap<int32,int32> Partners;
    int32 Partner(int32 I) const
    {
        const auto* J=Partners.Find(I);
        return J?*J:INDEX_NONE;
    }
    bool MovePacked(int32 I,FIntPoint Site,const FVector& PlayerCm,bool Pickup);
    FVector ViewerCm=FVector::ZeroVector;
    int32 SelectedLot=INDEX_NONE; // UI cursor for this visit only
    TWeakObjectPtr<UCharacterMovementComponent> LoadedMove;
    TWeakObjectPtr<UProceduralMeshComponent> CargoVisual;
    TWeakObjectPtr<UProceduralMeshComponent> StockVisual;
    void SyncStock(APawn* Pawn);
    FTerraCutReceipt CargoPayload(int32 I) const;
    int32 ShownLot=INDEX_NONE,ShownPartner=INDEX_NONE;
    double ShownBarM3=0.,StockRefreshS=0.;
    float DryMass=0.f, DryAcceleration=0.f, DryJump=0.f;
    float AppliedMass=0.f, AppliedAcceleration=0.f, AppliedJump=0.f;
    double AppliedCargo=0.;
    FName VisualStock;
    double VisualBarM3=0.;
    int32 ActiveRegion=INDEX_NONE;
    int32 SurveyRegion=INDEX_NONE;
    FString SurveyText;
    FString SteamSurvey;
    FIntPoint WorkshopCoord=FIntPoint(MAX_int32,MAX_int32);
    FString WorkshopRegion;
    FVector DeckPositionCm=FVector::ZeroVector;
    bool HasDeckPosition=false;
public:
    void Release();
    TArray<FTerraCutReceipt> Cuts;
    double LastPushNs=0.,LastPushLossJ=0.,LastPushS=-1.;
    double GripWorkJ=0.;
    double GripCarrierWorkJ=0.;
    double LaunchWorkJ=0.;
    FVector LaunchImpulseNs=FVector::ZeroVector;
    double TimeSeconds() const { return Seconds+Carry; }
    FString Status;
    FString Binding;
    TArray<WmsDry::FResource> Resources;
private:
    void Project(UWorld* W,double Elapsed);
    bool SelectVisuals(UWorld* W,double Elapsed,int32 Load);
    ArsSpatial::FArsSpatialPolicy Residency;
    TMap<FString,TWeakObjectPtr<AActor>> SpatialActors;
    TSet<TWeakObjectPtr<UPrimitiveComponent>> Wanted;
    TArray<ArsSpatial::FResidencyEvent> ResidencyEvents;
    TArray<TWeakObjectPtr<AActor>> ProjectionCandidates;
    int32 ProjectionCursor=0;
    int32 LastShadowLoad=0;
    int32 VisualPressure=0;
    double DustCredit=4.,DustClockS=-1.;
    double NextScreenBurstS=0.; // presentation only
    int32 SlowFrames=0;
    double CalmSince=-1.,LastMetricS=-1.;
    void ObserveVisualLoad(const ArsContracts::FSarSample& S,bool Accepted);
public:
    bool ReserveDustBurst(UWorld* World);
    double DustRangeCm() const { return VisualPressure>=2?900.:VisualPressure==1?1800.:3000.; }
private:
    void Sample(UWorld* W);
    ArsContracts::FArsSarShadowAdapter Shadow;
    struct FProjection
    {
        TSharedPtr<ArsMutable::FArsMutableVisualBackend> Backend;
        TWeakObjectPtr<UProceduralMeshComponent> Render;
        int32 PayloadBytes=0;
    };
    TMap<TWeakObjectPtr<UPrimitiveComponent>,FProjection> Meshes;
    int64 ProjectedBytes=0;
    double Seconds=0, Carry=0;
    int64 Sequence=0;
    void RetireMeshes(bool All,bool Cull=false);
};
