#pragma once
// Relativistic-ready (non-relativistic velocity here) Boris pusher candidate.
// SI: q [C], m [kg], v [m/s], E [V/m], B [T], dt [s].

#include "EmTypes.h"

namespace EmRd1
{
    struct FVec3
    {
        double X = 0.0, Y = 0.0, Z = 0.0;
        FVec3 operator+(const FVec3& O) const { return {X + O.X, Y + O.Y, Z + O.Z}; }
        FVec3 operator-(const FVec3& O) const { return {X - O.X, Y - O.Y, Z - O.Z}; }
        FVec3 operator*(double S) const { return {X * S, Y * S, Z * S}; }
    };
    inline double Dot(const FVec3& A, const FVec3& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
    inline FVec3 Cross(const FVec3& A, const FVec3& B)
    {
        return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
    }
    inline bool FiniteVec(const FVec3& V) { return Finite(V.X) && Finite(V.Y) && Finite(V.Z); }

    struct FBorisState
    {
        FVec3 PositionM;
        FVec3 VelocityMPerS;
    };

    inline EStatus BorisPush(FBorisState& State, double ChargeC, double MassKg,
                             const FVec3& ElectricVPerM, const FVec3& MagneticT, double DtS)
    {
        // validate before mutation
        if (!CheckDt(DtS)) return EStatus::InvalidDt;
        if (!Finite(ChargeC) || !Finite(MassKg) || MassKg <= 0.0) return EStatus::InvalidArgument;
        if (!FiniteVec(State.PositionM) || !FiniteVec(State.VelocityMPerS)) return EStatus::NonFinite;
        if (!FiniteVec(ElectricVPerM) || !FiniteVec(MagneticT)) return EStatus::NonFinite;
        const double QoM = ChargeC / MassKg;
        const FVec3 Vminus = State.VelocityMPerS + ElectricVPerM * (0.5 * DtS * QoM);
        const FVec3 T = MagneticT * (0.5 * DtS * QoM);
        const double T2 = Dot(T, T);
        const FVec3 Vprime = Vminus + Cross(Vminus, T);
        const FVec3 Vplus = Vminus + Cross(Vprime, T * (2.0 / (1.0 + T2)));
        const FVec3 Vnew = Vplus + ElectricVPerM * (0.5 * DtS * QoM);
        const FVec3 Xnew = State.PositionM + Vnew * DtS;
        if (!FiniteVec(Vnew) || !FiniteVec(Xnew)) return EStatus::NonFinite;
        State.VelocityMPerS = Vnew; // commit only after finite checks
        State.PositionM = Xnew;
        return EStatus::Ok;
    }

    inline bool BorisKineticEnergyJ(const FBorisState& S, double MassKg, double& OutJ)
    {
        const double V2 = Dot(S.VelocityMPerS, S.VelocityMPerS);
        OutJ = 0.5 * MassKg * V2;
        return Finite(OutJ);
    }
}
