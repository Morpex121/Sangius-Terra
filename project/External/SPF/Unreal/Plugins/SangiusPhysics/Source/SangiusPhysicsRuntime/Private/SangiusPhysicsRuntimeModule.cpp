#include "SangiusPhysicsRuntime.h"

void FSangiusPhysicsRuntimeModule::StartupModule()
{
	UE_LOG(LogTemp, Log, TEXT("SangiusPhysicsRuntime module started (SPF 0.1.0; catalog-only bootstrap)"));
}

void FSangiusPhysicsRuntimeModule::ShutdownModule()
{
	UE_LOG(LogTemp, Log, TEXT("SangiusPhysicsRuntime module stopped"));
}

IMPLEMENT_MODULE(FSangiusPhysicsRuntimeModule, SangiusPhysicsRuntime)
