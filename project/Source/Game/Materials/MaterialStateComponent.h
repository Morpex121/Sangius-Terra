#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MaterialProfile.h"
#include "MaterialStateComponent.generated.h"

UCLASS(ClassGroup=(Materials), meta=(BlueprintSpawnableComponent))
class GAME_API UMaterialStateComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UMaterialStateComponent();

    // Feeds the shared Chaos contact-graph registry of both material subsystems.
    virtual void OnRegister() override;
    virtual void OnUnregister() override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
    FMaterialProfile Profile;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float AmbientTemperatureK = 293.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float DissipationCoefficient = 2.0f;

    // Масса тела, кг. <= 0 — выводится из объёма примитива владельца × плотность
    // профиля; при недоступности примитива — fallback 1 кг.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float MassKg = 0.f;

    // D2 (I): два температурных узла тела. Поверхность быстро следует за
    // энтальпийной bulk-температурой (контакт/излучение), ядро медленно — за
    // поверхностью через теплопроводность kth. Градиент ΔT = |Surface - Core|
    // даёт термошок-напряжение σ = E·α·ΔT (CANON §5/§7, PLAY1 п.7).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float SurfaceTemperatureK = 293.15f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Thermal")
    float CoreTemperatureK = 293.15f;

    // D2 (I): σ превысил tensile_strength (растяжение, НЕ strength=сжатие).
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Thermal")
    bool bThermalShock = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Thermal")
    bool bThermalNodesInitialized = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Fire")
    bool bIsBurning = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fire")
    float RemainingFuelSeconds = 5.0f;

    // F2b (LOG-17): полный бюджет топлива на момент начала горения, секунды.
    // Нужен, чтобы перевести сожжённое время в потреблённую МАССУ (тепло ровно
    // один раз на потреблённую массу). 0 — горение ещё не начиналось.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Fire")
    float FuelTotalSeconds = 0.0f;

    UFUNCTION(BlueprintCallable, Category="Thermal")
    void ApplyHeat(float DeltaKelvin);

    UFUNCTION(BlueprintCallable, Category="Thermal")
    float GetMassKg() const;

    UFUNCTION(BlueprintCallable, Category="Thermal")
    void ApplyHeatEnergy(float DeltaJoules);

    // Signed rounding remainder in J, shared by contact and electrical exchange.
    UPROPERTY() double JouleCarryJ=0.;
    // Stable world identity for contacts without enrolling fixtures as zone resources.
    FName ExchangeBodyId=NAME_None;
    bool CanExchangeHeat(double Joules) const;
    void ExchangeHeatJ(double Joules);

    // FIELD-RES-1: объёмный равномерный депозит при полном охвате поля —
    // оба узла (поверхность и ядро) получают равный ΔT, σ = 0.
    UFUNCTION(BlueprintCallable, Category="Thermal")
    void ApplyVolumetricHeatEnergy(float DeltaJoules);

    UFUNCTION(BlueprintCallable, Category="Fire")
    void UpdateBurning(float DeltaSeconds);

    UFUNCTION(BlueprintCallable, Category="Thermal")
    void UpdateThermal(float DeltaSeconds);

    // D2 (I): градиент между узлами поверхность/ядро, K.
    UFUNCTION(BlueprintPure, Category="Thermal")
    float GetThermalGradientK() const;

    // D2 (I): термошок-напряжение σ = E·α·ΔT, Па (SI E/α из профиля ассета).
    UFUNCTION(BlueprintPure, Category="Thermal")
    float GetThermalShockStressPa() const;

    // D2 (I): σ > tensile_strength (Па) -> bThermalShock. Нулевой tensile
    // (поле ассета не импортировано) решения о разрушении не даёт.
    UFUNCTION(BlueprintCallable, Category="Thermal")
    bool EvaluateThermalShock();

    // D2 (I): интеграция узлов поверхность/ядро + переоценка термошока.
    UFUNCTION(BlueprintCallable, Category="Thermal")
    void UpdateThermalNodes(float DeltaSeconds);

    UFUNCTION(BlueprintPure, Category="Material")
    EMaterialPhase GetPhase() const;

    UFUNCTION(BlueprintPure, Category="Material")
    bool ShouldFracture(float ThermalShock) const;

    UFUNCTION(BlueprintPure, Category="Material")
    float GetMagicalConductivity() const;
};
