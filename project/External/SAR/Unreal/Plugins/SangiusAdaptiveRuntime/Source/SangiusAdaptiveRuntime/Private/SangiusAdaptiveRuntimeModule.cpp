#include "SangiusAdaptiveRuntimeModule.h"

#include "Misc/CoreDelegates.h"

void FSangiusAdaptiveRuntimeModule::StartupModule()
{
    UE_LOG(LogTemp, Display, TEXT("SangiusAdaptiveRuntime module started (SAR 0.1.0 UE-SHADOW-1 adapter; shared Core sources; recommendation-only)"));
}

void FSangiusAdaptiveRuntimeModule::ShutdownModule()
{
    UE_LOG(LogTemp, Display, TEXT("SangiusAdaptiveRuntime module stopped (no actuator/setting writes)"));
}

IMPLEMENT_MODULE(FSangiusAdaptiveRuntimeModule, SangiusAdaptiveRuntime)
