#pragma once
#include "CoreMinimal.h"
#include "Chaos/PhysicsObject.h"
#include "RuneCaptureSampleSI.h"

namespace RuneCaptureChaos {
// INTERNAL solver thread only (e.g. OnPreSimulate_Internal). No UObject reads.
// Does not register, arbitrate, suspend or capture the body.
/** Solver-bound observation only; does not reserve lifetime or certify future mutations. */
GAME_API bool HasNoPersistentConstraintsInternal(Chaos::FConstPhysicsObjectHandle Object);
GAME_API bool SampleInternal(Chaos::FConstPhysicsObjectHandle Object,
 const RuneAggregateSI::FBody& Authored, RuneAggregateSI::FBody& Out);
}
