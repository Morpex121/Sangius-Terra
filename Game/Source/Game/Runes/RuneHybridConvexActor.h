#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "RuneHybridVoxelSource.h"
#include "RuneHybridMaterialModel.h"
#include "GameFramework/Actor.h"
#include "RuneHybridConvexActor.generated.h"

class UDynamicMeshComponent;

/** Opt-in uniform convex prototype. Chaos is the sole motion authority. */
UCLASS(BlueprintType, Blueprintable)
class GAME_API ARuneHybridConvexActor : public AActor
{
    GENERATED_BODY()
public:
    ARuneHybridConvexActor();

    /** Generate the initial 1m cube; refuses reinitialization. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool InitializeBody();

    bool InitializeComposition(const RuneHybridVoxelSource::FRegion& Composition);



    /** Stage the original composition at the actor origin, then retire only this actor's fragments; blocked space refuses. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ResetBody();

    /** Split an active convex fragment using a world-space infinite plane. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool CutFragment(int32 FragmentIndex, FVector WorldOrigin, FVector WorldNormal);

    /** Apply one native impulse in kg cm/s at a world-space point. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ImpulseFragment(int32 FragmentIndex, FVector Impulse, FVector WorldPoint);

    /** Active collision-ready fragments, excluding retired parents. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rune|Hybrid")
    TArray<TObjectPtr<UDynamicMeshComponent>> Fragments;

    /** Last command acceptance or explicit refusal reason. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rune|Hybrid")
    FString LastResult;

    uint64 GetSourceRegionId(int32 FragmentIndex) const;
    double GetSourceVolumeCm3(int32 FragmentIndex) const;
    FIntVector GetSourceCell(int32 FragmentIndex) const;
    FName GetSourceMaterial(int32 FragmentIndex) const;
    int32 GetCompositionCellCount(int32 FragmentIndex) const;
    double GetCompositionVolumeCm3(int32 FragmentIndex) const;

    /** Deposit signed joules once per operation into the selected bulk thermal fragment. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool HeatFragment(int32 FragmentIndex, double HeatJ, FGuid OperationId);

    /** Separate momentum from nominal chip work; bounded shallow plane cap, not blast or thermal energy. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ExposeFragment(int32 FragmentIndex, FVector WorldPoint, FVector OutwardNormal,
        FVector ImpulseKgCmPerSecond, double DamageWorkJ, FGuid OperationId);

    /** Nominal uniform fracture work density captured at initialization, not a calibrated material law. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rune|Hybrid", meta = (ClampMin = "0.001"))
    double ChipWorkJPerCm3 = 0.1;

    /** Snapshot this actor's fragments; linear surface-distance falloff, no occlusion or recursive child exposure. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool Aftershock(FVector WorldOrigin, double RadiusCm, double ImpulseKgCmPerSecond,
        double DamageWorkJ, FGuid OperationId);

    /** Authored reversible resistance v1: max(minimum,1-softening*max(0,T-293.15K)); captured at initialization. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rune|Hybrid")
    double ThermalSofteningPerK = .005;

    /** Positive residual resistance fraction; not melting, universal fracture physics or contact friction. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rune|Hybrid")
    double MinimumThermalResistance = .25;

    /** Couple all retained regions to a NEW finite external reservoir for <=60 simulated seconds; total W/K distributed by capacity. Active replacement refuses. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool StartThermalReservoir(double MassKg, double SpecificHeat, double TemperatureK,
        double ConductanceWPerK, double DurationSeconds, FGuid OperationId);

    double GetReservoirTemperatureK() const { return ThermalReservoir.TemperatureK; }
    double GetThermalExchangeRemaining() const { return ThermalExchangeRemaining; }
    double GetReservoirHeatToBodyJ() const { return ReservoirHeatToBodyJ; }

    double GetResistanceFraction(int32 FragmentIndex) const;
    double GetTemperatureK(int32 FragmentIndex) const;
    double GetSpecificHeatJPerKgK(int32 FragmentIndex) const;

    /** Set uniform native friction/restitution in [0,1] on all current fragments; retained through cut/reset. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ConfigureContactProfile(double Friction, double Restitution);

    /** Native contact profile used when creating/resetting bodies; replacement children inherit the parent profile. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rune|Hybrid")
    TObjectPtr<class UPhysicalMaterial> ContactMaterial;

    /** Nominal uniform bulk specific heat, captured at initialization; no melting or fracture law. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rune|Hybrid", meta = (ClampMin = "1"))
    double SpecificHeatJPerKgK = 800;

    /** Actor-local extra acceleration (cm/s2, magnitude <=5000) and native linear damping (0..20/s); zero acceleration disables force tick. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ConfigureMotionField(FVector ExtraAccelerationCmPerSecond2, double LinearDragPerSecond);

    /** Replace finite actor-local admitted gravity delta (cm/s2, <=3000); refresh, never stack. Zero duration cancels. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool ApplyGravityStatus(FVector DeltaCmPerSecond2, double DurationSeconds);

    double GetGravityStatusRemaining() const { return GravityStatusRemaining; }
    FVector GetGravityStatusDelta() const { return GravityStatusDelta; }

    FVector GetExtraAcceleration() const { return ExtraAcceleration; }
    double GetFieldDrag() const { return FieldDrag; }
    virtual void Tick(float DeltaSeconds) override;

    /** Native spring grab at a collision surface; rotation remains free. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool GrabFragment(int32 FragmentIndex, FVector WorldPoint);

    /** Move the native handle target within 2000cm of the held body, without teleporting it. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    bool SetGrabTarget(FVector WorldTarget);

    /** Release the native constraint; also called by replacement, reset and controls-off. */
    UFUNCTION(BlueprintCallable, Category = "Rune|Hybrid")
    void ReleaseGrab();

    bool IsGrabbing() const;
    void FollowGrabView(class APlayerController* Player, float DistanceCm);

    bool EnableHybridControls(class APlayerController* Player);
    void DisableHybridControls();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    UPROPERTY(Transient)
    TObjectPtr<class UPhysicsHandleComponent> GrabHandle;
    UPROPERTY(Transient)
    TWeakObjectPtr<class APlayerController> GrabPlayer;
    FVector RequestedGrabTarget = FVector::ZeroVector;
    FVector GrabLocalPoint = FVector::ZeroVector;
    void UpdateGrabTarget();
    bool bGrabPreviousCCD = false;
    float GrabDistanceCm = 300;
    void GrabInput();
    FVector ExtraAcceleration = FVector::ZeroVector;
    double FieldDrag = 0;
    RuneHybridMaterialModel::FThermalBody ThermalReservoir;
    double ThermalConductance = 0;
    double ThermalExchangeRemaining = 0;
    double ReservoirHeatToBodyJ = 0;
    TSet<FGuid> AppliedReservoirOperations;
    bool AdvanceThermalReservoir(double Seconds);
    FVector GravityStatusDelta = FVector::ZeroVector;
    double GravityStatusRemaining = 0;
    bool bMotionFieldConfigured = false;
    void ApplyMotionFieldSettings();
    void MotionFieldInput();
    void GravityInput();
    void ContactProfileInput();
    bool CutComposition(int32 FragmentIndex, FVector WorldOrigin, FVector WorldNormal);

    struct FSourceRegion
    {
        UE::Geometry::FDynamicMesh3 Solid;
        RuneHybridVoxelSource::FRegion Composition;
        FIntVector Cell = FIntVector::ZeroValue;
        FName Material = TEXT("UniformPrototype");
        uint64 Id = 0;
        bool bCompound = false;
        RuneHybridMaterialModel::FResistanceProfile Resistance;
        double ChipWorkJPerCm3 = 0.1;
        double TemperatureK = 293.15;
        double SpecificHeatJPerKgK = 800;
    };

    TArray<FSourceRegion> SourceRegions;
    uint64 NextRegionId = 1;
    TSet<FGuid> AppliedHeatOperations;
    TSet<FGuid> AppliedExposureOperations;
    TSet<FGuid> AppliedAftershockOperations;
    TOptional<RuneHybridVoxelSource::FRegion> InitialComposition;

    void MoveNavigation(const struct FInputActionValue& Value, FVector Direction);
    void ForwardInput(const struct FInputActionValue& Value);
    void RightInput(const struct FInputActionValue& Value);
    void UpInput(const struct FInputActionValue& Value);
    void YawInput(const struct FInputActionValue& Value);
    void PitchInput(const struct FInputActionValue& Value);
    void UpdateAimFeedback();
    FTimerHandle AimFeedbackTimer;

    void ViewInput();
    void ResetInput();
    void PreviewInput();
    void CutInput();
    void ImpulseInput();
    void HeatInput();
    void ExposureInput();
    void AftershockInput();
    void RunInputCommand(const TCHAR* Name);

    UPROPERTY(Transient)
    TObjectPtr<class UInputMappingContext> HybridContext;

    UPROPERTY(Transient)
    TObjectPtr<class UEnhancedInputComponent> HybridInput;

    UPROPERTY(Transient)
    TWeakObjectPtr<class APlayerController> HybridPlayer;
};
