// SAR UE build adapter: compiles the SAME standalone C++17 Core sources.
// Single source of truth: files are included from <SAR>/Core/src via
// PrivateIncludePaths in SangiusAdaptiveRuntime.Build.cs; no algorithm is copied.
// Policy is not modified here; only UBT compatibility flags live in Build.cs.
#include "AdaptiveController.cpp"
#include "Actuators.cpp"
#include "LegacyGovernor.cpp"
#include "Profiles.cpp"
#include "SpfContract.cpp"
#include "SpfScenario.cpp"
#include "TraceRunner.cpp"
#include "WorkScheduler.cpp"
