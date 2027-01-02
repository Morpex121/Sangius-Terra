#pragma once
#include "CoreMinimal.h"
#include "World/TerraSystemsSave.h"
#include "World/TerraCellIndex.h"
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
    static bool Seal(UWorld* W,UTerraSystemsSave& Save,bool Queue=false);
    static bool ValidateCutFamilies(const TArray<FZoneBodyRecord>& Rows,const TArray<FTerraCutReceipt>& Cuts);
    void Tick(UWorld* W,double Dt,bool Assembled,bool Remote);
    bool AdvanceWorkshop(double Dt,bool Assembled,bool Remote,bool BatchLocal=false);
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
    double DeckLoadKg=0.,DeckLoadN=0.;
    double DeckUtilization=0.;
    TSharedPtr<SmsNative::FSmsYardResponse> DeckResponse;
    double DeflectionMm=-1.,DeckTensionPa=0.,DeckTidePa=0.;
    void TrackRegions(class AStTerrainWorld* Terrain,const FVector& PlayerCm,const FVector& DeckCm,double Dt);
    bool RestoreRegions(const UTerraSystemsSave& S,const class AStTerrainWorld* Terrain);
    void SaveRegions(UTerraSystemsSave& S) const;
    bool RecordSoilChange(const FTerraSoilChange& Change);
    void RestoreSoil(class UMaterialStateComponent* Material) const;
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
    bool MoldState(double& ExcessJ,float& TemperatureK,const TCHAR*& Stage) const;
    FString MoldStatus() const;
    static bool MoldCycle(const FTerraCutReceipt& C,double& FillM3,double& CycleJ);
    static FString ProcessingBlock(const FTerraCutReceipt& C,const AActor* OperatorActor,bool Hot);
    static int32 DensityOrder(const FTerraCutReceipt& A,const FTerraCutReceipt& B);
    FString BlendText(int32 Index) const;
    FString LotText(int32 Index) const;
    FString TransferLot(const FVector& PlayerCm);
    FString TransferLotOnce(const FVector& PlayerCm,int64 Event);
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
    TWeakObjectPtr<const AStTerrainWorld> RegionWorld;
    struct FRegionalDepot
    {
        FIntPoint Coord;
        FString Id,Name;
        int64 Founded=0;
    };
    TArray<FRegionalDepot> Depots;
    void BindDepots(const AStTerrainWorld* Terrain);
    FString DepotText() const;
    int32 TerrainSeed=0;
    TArray<FTerraRegionMemory> Regions;
    TArray<FTerraSoilChange> SoilChanges;
    TMap<FIntPoint,int32> Visited;
    TMap<FName,FIntPoint> PackedAt;
    TArray<double> PackedSeconds;
    TMap<FName,FTerraLotLocation> Transfers;
    TMap<FName,FVector> WarehousePositions;
    TMap<FName,FName> DustIds;
    int32 CarriedIndex=INDEX_NONE;
    int64 LastCargoEvent=0;
    FString ApplyTransferLot(const FVector& PlayerCm);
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
    int32 NearbyStock(const FVector& Eye);
    int32 SearchRegion=INDEX_NONE,SearchCursor=0,SearchBest=INDEX_NONE,NearbyLot=INDEX_NONE;
    double NextSearchS=0.,BestRangeSq=0.;
    FVector SearchOrigin=FVector::ZeroVector;
    void SyncHaul(APawn* Pawn);
    void SyncDepot(APawn* Pawn);
    TWeakObjectPtr<UProceduralMeshComponent> DepotVisual;
    double NextDepotS=0.;
    TWeakObjectPtr<UProceduralMeshComponent> CartVisual,FreightVisual;
    FName FreightStock;
    double CartNextTraceS=0.;
    FVector CartGround=FVector::ZeroVector,CartNormal=FVector::UpVector;
    bool bCartSupported=false;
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
    TWeakObjectPtr<AActor> BasinOwner;
    FTerraBasinVapor BasinVapor;
    double BasinElapsedS=0.;
    bool bVaporFault=false;
    TMap<FName,FTerraBasinVapor> VaporFields;
    TMap<FName,TWeakObjectPtr<AActor>> VaporOwners;
    void AccumulateVaporTime(UWorld* W,double Dt);
    bool AdvanceVaporFields(UWorld* W,double WorldDt);
    TMap<FIntVector,TArray<FName>> VaporIndex;
    void IndexVaporFields();
    double VaporPressurePa(const FVector& Point) const;
    FIntPoint WorkshopCoord=FIntPoint(MAX_int32,MAX_int32);
    FString WorkshopRegion;
    FVector DeckPositionCm=FVector::ZeroVector;
    bool HasDeckPosition=false;
public:
    void Release();
    void BindBasin(AActor* Owner);
    void StepMaterialFields(UWorld* W,double Dt,bool Publish);
    float BackgroundHumidity=0.5f;
    float LocalAirFraction(const FVector& AtCm) const;
    float LocalHumidity(const FVector& AtCm,float AmbientK,float Background) const;
    TArray<FTerraCutReceipt> Cuts;
    TArray<FZoneBodyRecord> WoodFines;
    double LastPushNs=0.,LastPushLossJ=0.,LastPushS=-1.;
    double GripWorkJ=0.;
    double RunePassiveLoss=0.,RuneContactLoss=0.,RuneSnapLoss=0.;
    double GripCarrierWorkJ=0.;
    double LaunchWorkJ=0.;
    FVector LaunchImpulseNs=FVector::ZeroVector;
    double TimeSeconds() const { return Seconds+Carry; }
    FString Status;
    FString Binding;
    TArray<WmsDry::FResource> Resources;
    WmsDry::FLabRoute LabRoute;
    TWeakObjectPtr<AActor> LabWaterBody;
    FTerraDriveState LabDrive;
    bool bDriveFault=false;
    bool bLabHeating=false;
    double LabHeatJ=0.;
    bool SwitchLabHeat(const FVector& Hit,bool Enabled);
    FString LabGuide() const;
    void AdvanceLabHeat(UWorld* W,double Dt);
    void SyncLabGuide();
    static FString ProjectionIdentity(AActor* Actor,const class UZoneStateSubsystem* Zones,FName Zone);
    TWeakObjectPtr<UProceduralMeshComponent> LabMark;
    bool bLabMarkHot=false;
private:
    void Project(UWorld* W,double Elapsed);
    bool SelectVisuals(UWorld* W,double Elapsed,int32 Load);
    ArsSpatial::FArsSpatialPolicy Residency;
    TMap<FString,TWeakObjectPtr<AActor>> SpatialActors;
    TSet<TWeakObjectPtr<UPrimitiveComponent>> Wanted;
    TArray<ArsSpatial::FResidencyEvent> ResidencyEvents;
    TArray<TWeakObjectPtr<AActor>> ProjectionCandidates;
    uint64 VisualEpoch=0;
    TerraActivity::FCellIndex VisualCells;
    TArray<TWeakObjectPtr<AActor>> VisualSlots;
    int64 ProfileQueries=0;
    int32 ProfileCollected=0;
    double ProfileSeconds=0.;
    int32 ProjectionCursor=0;
    int32 LastShadowLoad=0;
    int32 VisualPressure=0;
    double DustCredit=4.,DustClockS=-1.;
    double NextScreenBurstS=0.; // presentation only
    int32 SlowFrames=0;
    double CalmSince=-1.,LastMetricS=-1.;
    void ObserveVisualLoad(const ArsContracts::FSarSample& S,bool Accepted);
    // Per world, for Niagara activations only. No particle or shard ownership.
    struct FFxWindow
    {
        static constexpr int32 Capacity=24;
        double Times[Capacity]={};
        double LastDust=-1.;
        uint8 Head=0,Count=0;
        int64 DustStarts=0,SplashStarts=0,Rejected=0;
        bool Admit(double Now,int32 Pressure,bool Dust);
    } FxWindow;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FTerraWholeWorldTest;
#endif
public:
    bool ReserveDustBurst(UWorld* World);
    enum class EFxKind : uint8 { Dust, Splash };
    bool AdmitNiagara(const UWorld* W,EFxKind Kind);
    void RecordNiagaraStart(EFxKind Kind);
    double DustRangeCm() const { return VisualPressure>=2?900.:VisualPressure==1?1800.:3000.; }
private:
    void Sample(UWorld* W);
    ArsContracts::FArsSarShadowAdapter Shadow;
    struct FProjection
    {
        TSharedPtr<ArsMutable::FArsMutableVisualBackend> Backend;
        TWeakObjectPtr<UProceduralMeshComponent> Render;
        int32 PayloadBytes=0;
        uint64 SourceRevision=0;
    };
    TMap<TWeakObjectPtr<UPrimitiveComponent>,FProjection> Meshes;
    int64 ProjectedBytes=0;
    double Seconds=0, Carry=0;
    bool bLegacyWorkshopCarry=false;
    int64 Sequence=0;
    void RetireMeshes(bool All,bool Cull=false);
};
