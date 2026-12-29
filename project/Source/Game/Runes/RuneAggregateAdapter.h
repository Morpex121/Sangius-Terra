#pragma once
#include "RuneAggregateSI.h"

// Value boundary for registered, non-welded whole rigid bodies. No UObject or movement.
namespace RuneAggregateAdapter
{
using namespace RuneAggregateSI;
enum class EMassSource { CertifiedGeometry, Composition, SimulatedBody };
struct FMassInput
{
    // Presence is explicit: an invalid authoritative value must not fall through.
    bool HasCertifiedGeometry=false, HasComposition=false;
    double GeometryKg=0, CompositionKg=0, SimulatedKg=0;
};
struct FSnapshotUE
{
    std::uint32_t MaterialId=0;
    FMassInput Mass;
    double VolumeCm3=0, InternalJ=0;
    RuneAggregateSI::FVector COMCm, VelocityCmS, SpinKgCm2S;
    // World-axis tensor about COM; caller rotates body-space tensors first.
    FTensor InertiaKgCm2;
};
inline bool ResolveMass(const FMassInput& Input, double& Out, EMassSource& Source)
{
    const auto S=Input.HasCertifiedGeometry ? EMassSource::CertifiedGeometry :
        Input.HasComposition ? EMassSource::Composition : EMassSource::SimulatedBody;
    const double M=Input.HasCertifiedGeometry ? Input.GeometryKg :
        Input.HasComposition ? Input.CompositionKg : Input.SimulatedKg;
    if (!Finite(M) || M<=0) return false;
    Out=M; Source=S; return true;
}
inline bool Convert(const FSnapshotUE& Input, FBody& Out)
{
    FBody B; EMassSource Source;
    if (!ResolveMass(Input.Mass,B.MassKg,Source)) return false;
    B.MaterialId=Input.MaterialId;
    B.VolumeM3=Units::VolumeToSI(Input.VolumeCm3);
    B.InternalJ=Input.InternalJ;
    B.COM=Units::PositionToSI(Input.COMCm);
    B.Momentum=Units::VelocityToSI(Input.VelocityCmS)*B.MassKg;
    B.Spin=Units::AngularMomentumToSI(Input.SpinKgCm2S);
    B.Inertia=Units::InertiaToSI(Input.InertiaKgCm2);
    double K;
    if (!Kinetic(B,K)) return false;
    Out=B; return true;
}
// Initialization from UE snapshot into an aggregate.
inline bool Initialize(const FSnapshotUE* Input, std::size_t Count, RuneAggregateSI::FVector OriginCm, FAggregate& Out)
{
    if (!Input || Count==0 || Count>128) return false;
    FBody Bodies[128];
    for (std::size_t I=0; I<Count; ++I)
        if (!Convert(Input[I],Bodies[I])) return false;
    return Combine(Bodies, Count, Units::PositionToSI(OriginCm), Out);
}
}
