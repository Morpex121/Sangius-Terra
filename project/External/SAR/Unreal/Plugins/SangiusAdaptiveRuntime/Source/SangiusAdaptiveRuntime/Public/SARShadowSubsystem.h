// SAR UE 5.8 SHADOW subsystem.
// Reads real engine telemetry, runs the shared Core controller in recommendation-only
// mode, exports recommendations/reports. Never applies settings/CVars/physics changes.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SARShadowSubsystem.generated.h"

class FSARShadowRuntime;
class FSARTelemetryProvider;

UCLASS()
class SANGIUSADAPTIVERUNTIME_API USARShadowSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    USARShadowSubsystem();
    virtual ~USARShadowSubsystem();

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    UFUNCTION(BlueprintCallable, Category = "SARShadow")
    bool IsShadowMode() const { return bShadowEnabled; }

    UFUNCTION(BlueprintCallable, Category = "SARShadow")
    FString GetShadowStatusString() const;

    UFUNCTION(BlueprintCallable, Category = "SARShadow")
    int32 GetSampleCount() const;

    UFUNCTION(BlueprintCallable, Category = "SARShadow")
    int32 GetRecommendationCount() const;

    UFUNCTION(BlueprintCallable, Category = "SARShadow")
    bool WriteShadowReportNow(const FString& FilePath);

private:
    FSARShadowRuntime* Runtime = nullptr;
    FSARTelemetryProvider* Provider = nullptr;
    double LastWallSec = -1.0;
    double StartWallSec = -1.0;
    uint64_t Sequence = 0;
    uint64_t FailClosedTicks = 0;
    bool bShadowEnabled = true;

    // Optional auto measurement harness via command line (-SarAutoRun -SarWarmupSec=10 -SarMeasureSec=30 -SarOut=...)
    bool bAutoRun = false;
    double WarmupSec = 10.0;
    double MeasureSec = 30.0;
    FString AutoOutPath;
    bool bMeasurementStarted = false;
    bool bReportWritten = false;
    double MeasurementStartWallSec = -1.0;
    FString SettingsInitialJson;

    FString CaptureSettingsJson() const;
    void WriteReportInternal(const FString& FilePath);
};
