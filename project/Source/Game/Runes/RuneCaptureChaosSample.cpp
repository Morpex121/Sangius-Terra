#include "RuneCaptureChaosSample.h"
#include "Chaos/PhysicsObjectInternalInterface.h"

namespace RuneCaptureChaos {
bool HasNoPersistentConstraintsInternal(Chaos::FConstPhysicsObjectHandle Object)
{
    auto Read = Chaos::FPhysicsObjectInternalInterface::GetRead();
    const auto* Rigid = Object ? Read.GetRigidParticle(Object) : nullptr;
    return Rigid && Rigid->ParticleConstraints().Num() == 0;
}
bool SampleInternal(Chaos::FConstPhysicsObjectHandle Object,
 const RuneAggregateSI::FBody& Authored,RuneAggregateSI::FBody& Out) {
 auto Read=Chaos::FPhysicsObjectInternalInterface::GetRead();
 auto* Rigid=Object ? Read.GetRigidParticle(Object) : nullptr;
 if (!Rigid || Rigid->ParticleConstraints().Num() != 0 || (Rigid->ObjectState()!=Chaos::EObjectStateType::Dynamic &&
                Rigid->ObjectState()!=Chaos::EObjectStateType::Sleeping)) return false;
 auto V=[](const auto& A)->RuneAggregateSI::FVector { return {double(A.X),double(A.Y),double(A.Z)}; };
 RuneCaptureSI::FMotionSample Sample;
 Sample.MassKg=Rigid->M(); Sample.COMCm=V(Read.GetWorldCoM(Object));
 Sample.VelocityCmS=V(Read.GetV(Object)); Sample.AngularRadS=V(Read.GetW(Object));
 Sample.PrincipalKgCm2=V(Rigid->I());
 const auto Rotation=Read.GetR(Object)*FQuat(Rigid->RotationOfMass());
 Sample.Axes={V(Rotation.RotateVector(FVector::XAxisVector)),
              V(Rotation.RotateVector(FVector::YAxisVector)),
              V(Rotation.RotateVector(FVector::ZAxisVector))};
 return RuneCaptureSI::ConvertMotion(Sample,Authored,Out);
}
}
