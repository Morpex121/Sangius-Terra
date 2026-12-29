#include "SARShadowSubsystem.h"

#include "CoreGlobals.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "SARShadowRuntime.h"
#include "SARTelemetryProvider.h"

namespace {
std::string FStringToStd(const FString& S) {
    return std::string(TCHAR_TO_UTF8(*S));
}
FString JStrF(const FString& S) {
    FString Out = S;
    Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
    Out.ReplaceInline(TEXT("\""), TEXT("\\\""));
    return Out;
}
} // namespace

USARShadowSubsystem::USARShadowSubsystem() {
    // SHADOW default; subsystem must not force tick on unrelated worlds.
    bShadowEnabled = true;
}

USARShadowSubsystem::~USARShadowSubsystem() {
    if (Runtime) { Runtime->Shutdown(); delete Runtime; Runtime = nullptr; }
    if (Provider) { delete Provider; Provider = nullptr; }
}

void USARShadowSubsystem::Initialize(FSubsystemCollectionBase& Collection) {
    Super::Initialize(Collection);
    Runtime = new FSARShadowRuntime();
    Runtime->Initialize("terralab_33ms");
    Provider = new FSARTelemetryProvider();
    LastWallSec = -1.0;
    StartWallSec = -1.0;
    Sequence = 0;
    FailClosedTicks = 0;

    // Fail-closed if instrumentation explicitly disables shadow mode: provider/controller are not run.
    int32 ShadowInt = 1;
    FParse::Value(FCommandLine::Get(), TEXT("SarShadowEnabled="), ShadowInt);
    bShadowEnabled = (ShadowInt != 0);

    bAutoRun = FParse::Param(FCommandLine::Get(), TEXT("SarAutoRun"));
    if (bAutoRun) {
        double Warm = 10.0;
        double Meas = 30.0;
        FParse::Value(FCommandLine::Get(), TEXT("SarWarmupSec="), Warm);
        FParse::Value(FCommandLine::Get(), TEXT("SarMeasureSec="), Meas);
        WarmupSec = FMath::Max(0.0, Warm);
        MeasureSec = FMath::Max(1.0, Meas);
        AutoOutPath.Empty();
        FParse::Value(FCommandLine::Get(), TEXT("SarOut="), AutoOutPath);
        if (AutoOutPath.IsEmpty()) {
            AutoOutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SarShadow"), TEXT("shadow-report.json"));
        }
        bMeasurementStarted = false;
        bReportWritten = false;
        MeasurementStartWallSec = -1.0;
    }
    SettingsInitialJson = CaptureSettingsJson();

    UE_LOG(LogTemp, Display,
        TEXT("SARShadow: subsystem initialized mode=SHADOW enabled=%d auto=%d profile=terralab_33ms schema=SAR-UE-SHADOW-REPORT-1"),
        bShadowEnabled ? 1 : 0, bAutoRun ? 1 : 0);
}

void USARShadowSubsystem::Deinitialize() {
    // Do not write settings; only release bounded state.
    if (Runtime) { Runtime->Shutdown(); delete Runtime; Runtime = nullptr; }
    if (Provider) { delete Provider; Provider = nullptr; }
    UE_LOG(LogTemp, Display, TEXT("SARShadow: subsystem deinitialized; no actuator/setting writes occurred"));
    Super::Deinitialize();
}

TStatId USARShadowSubsystem::GetStatId() const {
    RETURN_QUICK_DECLARE_CYCLE_STAT(USARShadowSubsystem, STATGROUP_Tickables);
}

FString USARShadowSubsystem::CaptureSettingsJson() const {
    // Read-only CVar probes. No Set/Write calls exist in this plugin.
    const TCHAR* Names[] = {
        TEXT("r.ScreenPercentage"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.Nanite"),
        TEXT("sg.ShadowQuality"), TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"),
        TEXT("r.VSync"), TEXT("t.MaxFPS")};
    FString Out = TEXT("{");
    bool bFirst = true;
    for (const TCHAR* Name : Names) {
        IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name, false);
        if (!CVar) { continue; }
        if (!bFirst) { Out += TEXT(","); }
        bFirst = false;
        Out += FString::Printf(TEXT("\"%s\":\"%s\""), Name, *JStrF(CVar->GetString()));
    }
    Out += TEXT("}");
    return Out;
}

void USARShadowSubsystem::WriteReportInternal(const FString& FilePath) {
    if (!Runtime) { return; }
    const FString SettingsFinal = CaptureSettingsJson();
    const double NowSec = FPlatformTime::Seconds();
    const double TotalMs = StartWallSec >= 0.0 ? (NowSec - StartWallSec) * 1000.0 : 0.0;
    const double MeasMs = MeasurementStartWallSec >= 0.0 ? (NowSec - MeasurementStartWallSec) * 1000.0 : 0.0;
    const std::string Json = Runtime->BuildReportJson(bShadowEnabled, FStringToStd(SettingsInitialJson),
                                                       FStringToStd(SettingsFinal), MeasMs, TotalMs);
    const FString Dir = FPaths::GetPath(FilePath);
    if (!Dir.IsEmpty()) { IFileManager::Get().MakeDirectory(*Dir, true); }
    const bool bSaved = FFileHelper::SaveStringToFile(FString(UTF8_TO_TCHAR(Json.c_str())), *FilePath,
                                                       FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    UE_LOG(LogTemp, Display, TEXT("SARShadow: report written=%d path=%s bytes=%d shadow=%d samples=%llu recommendations=%llu fail_closed_ticks=%llu"),
        bSaved ? 1 : 0, *FilePath, Json.size(), bShadowEnabled ? 1 : 0,
        static_cast<unsigned long long>(Runtime->Stats().snapshots_accepted),
        static_cast<unsigned long long>(Runtime->RecommendationCount()),
        static_cast<unsigned long long>(FailClosedTicks));
}

bool USARShadowSubsystem::WriteShadowReportNow(const FString& FilePath) {
    WriteReportInternal(FilePath.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SarShadow"), TEXT("shadow-report.json")) : FilePath);
    return true;
}

void USARShadowSubsystem::Tick(float DeltaTime) {
    (void)DeltaTime;
    const UWorld* World = GetWorld();
    if (!World) { return; }
    const EWorldType::Type WorldType = World->WorldType;
    if (WorldType != EWorldType::Game && WorldType != EWorldType::PIE && WorldType != EWorldType::GamePreview) {
        return; // editor/preview helper worlds do not represent game frames
    }
    if (!Runtime || !Provider) { return; }
    const double NowSec = FPlatformTime::Seconds();
    if (LastWallSec < 0.0) {
        LastWallSec = NowSec;
        StartWallSec = NowSec;
        if (bAutoRun && WarmupSec <= 0.0) {
            Runtime->BeginMeasurementWindow();
            bMeasurementStarted = true;
            MeasurementStartWallSec = NowSec;
        }
        return;
    }
    const double DeltaMs = (NowSec - LastWallSec) * 1000.0;
    LastWallSec = NowSec;
    if (!(DeltaMs > 0.0) || !FMath::IsFinite(DeltaMs)) { return; }
    const double MonotonicMs = (NowSec - StartWallSec) * 1000.0;

    // Auto measurement window (used only with explicit -SarAutoRun for real RHI shadow runs).
    if (bAutoRun && !bMeasurementStarted && (NowSec - StartWallSec) >= WarmupSec) {
        Runtime->BeginMeasurementWindow();
        bMeasurementStarted = true;
        MeasurementStartWallSec = NowSec;
    }

    if (!bShadowEnabled) {
        // OFF run: timing only; no provider sampling, no controller, no recommendations.
        Runtime->RecordFrameOnly(DeltaMs);
    } else {
        FSARProviderRawSample Raw;
        sar::ResourceSnapshot Snap;
        const bool bSampleOk = Provider->Sample(MonotonicMs, DeltaMs, GFrameCounter, ++Sequence, Raw, Snap);
        if (!bSampleOk) {
            // Fail-closed: provider unavailable -> no recommendation; keep bounded frame timing only.
            ++FailClosedTicks;
            Runtime->RecordFrameOnly(DeltaMs);
        } else {
            const double T0 = FPlatformTime::Seconds();
            Runtime->Process(Snap, Raw);
            const double ElapsedUs = (FPlatformTime::Seconds() - T0) * 1e6;
            Runtime->NoteOverhead(ElapsedUs);
        }
    }

    if (bAutoRun && bMeasurementStarted && !bReportWritten &&
        (NowSec - MeasurementStartWallSec) >= MeasureSec) {
        bReportWritten = true;
        WriteReportInternal(AutoOutPath);
        UE_LOG(LogTemp, Display, TEXT("SARShadow: auto run complete; requesting exit (no settings changed)"));
        FPlatformMisc::RequestExit(false);
    }
}

FString USARShadowSubsystem::GetShadowStatusString() const {
    if (!Runtime) { return TEXT("SARShadow: not_initialized"); }
    const sar::ControllerStats& S = Runtime->Stats();
    return FString::Printf(
        TEXT("SARShadow mode=SHADOW enabled=%d profile=terralab_33ms schema=SAR-UE-SHADOW-REPORT-1 samples=%llu recommendations=%llu applied_acks=%llu unresolved=%llu fail_closed_ticks=%llu no_writes=1"),
        bShadowEnabled ? 1 : 0,
        static_cast<unsigned long long>(S.snapshots_accepted),
        static_cast<unsigned long long>(S.recommendations),
        static_cast<unsigned long long>(S.applied_acks),
        static_cast<unsigned long long>(S.unresolved_events),
        static_cast<unsigned long long>(FailClosedTicks));
}

int32 USARShadowSubsystem::GetSampleCount() const {
    return Runtime ? static_cast<int32>(Runtime->Stats().snapshots_accepted) : 0;
}

int32 USARShadowSubsystem::GetRecommendationCount() const {
    return Runtime ? static_cast<int32>(Runtime->RecommendationCount()) : 0;
}
