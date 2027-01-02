#pragma once
#include "Runes/WaterSphCore.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace TerraSphObservation
{
    enum class EResult : uint8 { Skipped, Match, Mismatch };

    // Diagnostics operate on the complete small patch only. A truncated
    // neighborhood could pass equality while missing interactions at its rim.
    inline EResult Compare(const WaterSph::FCore& Live,int32 Load,bool InjectFault)
    {
        const int32 Count=Live.ParticleCount();
        if(Load!=0 || Count<32 || Count>128) return EResult::Skipped;

        // Copy only the input to the two kernels. In particular never inherit
        // live callbacks, pending fields, wake history or a cached row index.
        WaterSph::FCore Candidate,Reference;
        Candidate.Params=Reference.Params=Live.Params;
        Candidate.GetParticlesMutable()=Live.GetParticles();
        Reference.GetParticlesMutable()=Live.GetParticles();
        Candidate.Probe.bFinalRdCsr=true;
        Candidate.ConfigureVectorDistances(true);
        Reference.Probe.Brute=true;
        Candidate.ComputeDensityPressure();
        Reference.ComputeDensityPressure();
        if(Candidate.HashState()!=Reference.HashState()) return EResult::Mismatch;
        Candidate.StepForces(.0001f);
        Reference.StepForces(.0001f);
        // Fault injection goes through the same comparison as a real failure.
        if(InjectFault) Candidate.GetParticlesMutable()[0].Vel.X+=1.;
        return Candidate.HashState()==Reference.HashState()?EResult::Match:EResult::Mismatch;
    }
}
#endif
