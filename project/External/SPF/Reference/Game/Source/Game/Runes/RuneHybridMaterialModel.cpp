#include "RuneHybridMaterialModel.h"
#include <cmath>

namespace RuneHybridMaterialModel
{
namespace
{
bool Capacity(const FThermalBody& Body, double& Out, EFailure& Failure)
{
    if (!FMath::IsFinite(Body.MassKg) || !FMath::IsFinite(Body.SpecificHeatJPerKgK) ||
        !FMath::IsFinite(Body.TemperatureK))
    { Failure = EFailure::NonFinite; return false; }
    if (Body.MassKg <= 0 || Body.SpecificHeatJPerKgK <= 0 || Body.TemperatureK < 0)
    { Failure = EFailure::InvalidInput; return false; }
    Out = Body.MassKg * Body.SpecificHeatJPerKgK;
    if (!FMath::IsFinite(Out) || Out <= 0)
    { Failure = EFailure::Unrepresentable; return false; }
    return true;
}
}
bool ResistanceFraction(const FResistanceProfile& Profile, double TemperatureK,
    double& OutFraction, EFailure& Failure)
{
    if (!FMath::IsFinite(TemperatureK) || !FMath::IsFinite(Profile.ReferenceTemperatureK) ||
        !FMath::IsFinite(Profile.SofteningPerK) || !FMath::IsFinite(Profile.MinimumFraction))
    { Failure = EFailure::NonFinite; return false; }
    if (Profile.Version != 1 || TemperatureK < 0 || Profile.ReferenceTemperatureK < 0 ||
        Profile.SofteningPerK < 0 || Profile.MinimumFraction <= 0 || Profile.MinimumFraction > 1)
    { Failure = EFailure::InvalidInput; return false; }
    const double Reduction = FMath::Max(0.0, TemperatureK-Profile.ReferenceTemperatureK)*Profile.SofteningPerK;
    if (!FMath::IsFinite(Reduction)) { Failure = EFailure::Unrepresentable; return false; }
    OutFraction = FMath::Max(Profile.MinimumFraction, 1-Reduction);
    Failure = EFailure::None;
    return true;
}
bool Exchange(const FThermalBody& A, const FThermalBody& B,
    double ConductanceWPerK, double Seconds, FHeatExchange& Out, EFailure& Failure)
{
    double CA, CB;
    if (!Capacity(A, CA, Failure) || !Capacity(B, CB, Failure)) { return false; }
    if (!FMath::IsFinite(ConductanceWPerK) || !FMath::IsFinite(Seconds))
    { Failure = EFailure::NonFinite; return false; }
    if (ConductanceWPerK < 0 || Seconds < 0)
    { Failure = EFailure::InvalidInput; return false; }
    const double InverseSum = 1 / CA + 1 / CB;
    const double Difference = A.TemperatureK - B.TemperatureK;
    const double Exponent = ConductanceWPerK * Seconds * InverseSum;
    if (!FMath::IsFinite(InverseSum) || InverseSum <= 0 || !FMath::IsFinite(Difference) ||
        !FMath::IsFinite(Exponent))
    { Failure = EFailure::Unrepresentable; return false; }
    const double Fraction = -std::expm1(-Exponent);
    const double Heat = (Difference / InverseSum) * Fraction;
    FHeatExchange Candidate;
    Candidate.TemperatureAK = A.TemperatureK - Heat / CA;
    Candidate.TemperatureBK = B.TemperatureK + Heat / CB;
    Candidate.HeatAToBJ = Heat;
    if (!FMath::IsFinite(Heat) || !FMath::IsFinite(Candidate.TemperatureAK) ||
        !FMath::IsFinite(Candidate.TemperatureBK) || Candidate.TemperatureAK < 0 || Candidate.TemperatureBK < 0)
    { Failure = EFailure::Unrepresentable; return false; }
    Out = Candidate;
    Failure = EFailure::None;
    return true;
}
bool ApplyHeat(const FThermalBody& Body, double HeatJ, double& OutTemperatureK, EFailure& Failure)
{
    double C;
    if (!Capacity(Body, C, Failure)) { return false; }
    if (!FMath::IsFinite(HeatJ)) { Failure = EFailure::NonFinite; return false; }
    const double Candidate = Body.TemperatureK + HeatJ / C;
    if (!FMath::IsFinite(Candidate) || Candidate < 0)
    { Failure = EFailure::Unrepresentable; return false; }
    OutTemperatureK = Candidate;
    Failure = EFailure::None;
    return true;
}
}
