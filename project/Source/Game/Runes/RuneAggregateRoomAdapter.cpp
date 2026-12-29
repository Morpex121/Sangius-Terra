#include "RuneAggregateRoomAdapter.h"

bool RuneAggregateRoomAdapter::ConvertCertified(const RuneRoomRigidBody::FBody& Body,
    uint32 MaterialId, double InternalJ, RuneAggregateSI::FBody& Out)
{
    RuneRoomRigidBody::EFailure Failure;
    if (!RuneRoomRigidBody::ValidateMass(Body.Mass, Failure) ||
        !Body.State.QBodyToWorld.IsNormalized()) return false;
    RuneRoomRigidBody::FTensor World;
    if (!RuneRoomRigidBody::RotateTensor(Body.Mass.BodyInertia,
        Body.State.QBodyToWorld, World, Failure)) return false;
    RuneAggregateSI::FBody Result;
    Result.MaterialId=MaterialId;
    Result.MassKg=Body.Mass.MassKg;
    Result.VolumeM3=Body.Mass.VolumeM3;
    Result.InternalJ=InternalJ;
    const auto& P=Body.State.COMWorldM;
    const auto& V=Body.State.VelocityMs;
    const auto& L=Body.State.AngularMomentumWorld;
    Result.COM={P.X,P.Y,P.Z};
    Result.Momentum={V.X*Result.MassKg,V.Y*Result.MassKg,V.Z*Result.MassKg};
    Result.Spin={L.X,L.Y,L.Z};
    Result.Inertia={World.XX,World.YY,World.ZZ,World.XY,World.XZ,World.YZ};
    double K;
    if (!RuneAggregateSI::Kinetic(Result,K)) return false;
    Out=Result;
    return true;
}
