// Line-protocol demonstration/test driver for the C++17 magnetostatics API.
// One whitespace-token command per line; one JSON object output per line.
#include "spf/Magnetostatics.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace spf::em;

std::string Quote(const std::string& S)
{
    std::ostringstream O;
    O << '"';
    for (char C : S)
    {
        if (C == '"' || C == '\\') O << '\\';
        O << C;
    }
    O << '"';
    return O.str();
}

void PrintStatus(const EmStatus& S)
{
    std::cout << "{\"status\":" << Quote(S.Code) << ",\"ok\":" << (S.bOk ? "true" : "false");
    if (!S.Message.empty()) std::cout << ",\"reason\":" << Quote(S.Message);
}

void PrintVec(const char* Name, const Vec3& V)
{
    std::cout << ",\"" << Name << "\":[" << V.X << "," << V.Y << "," << V.Z << "]";
}

bool ReadFinite(std::istringstream& In, double& Out)
{
    if (!(In >> Out)) return false;
    return std::isfinite(Out);
}

bool ReadDipoles(std::istringstream& In, std::vector<MagneticDipole>& Out)
{
    std::size_t N = 0;
    if (!(In >> N) || N > kDefaultMaxDipoles) return false;
    Out.clear();
    for (std::size_t I = 0; I < N; ++I)
    {
        MagneticDipole D;
        D.Id = "d" + std::to_string(I);
        if (!ReadFinite(In, D.PositionM.X) || !ReadFinite(In, D.PositionM.Y) || !ReadFinite(In, D.PositionM.Z) ||
            !ReadFinite(In, D.MomentBodyAm2.X) || !ReadFinite(In, D.MomentBodyAm2.Y) ||
            !ReadFinite(In, D.MomentBodyAm2.Z) || !ReadFinite(In, D.CharacteristicSizeM))
            return false;
        for (int R = 0; R < 3; ++R)
            for (int C = 0; C < 3; ++C)
                if (!ReadFinite(In, D.Orientation.M[R][C])) return false;
        Out.push_back(D);
    }
    return true;
}

bool ReadOneDipole(std::istringstream& In, MagneticDipole& D)
{
    D.Id = "src";
    if (!ReadFinite(In, D.PositionM.X) || !ReadFinite(In, D.PositionM.Y) || !ReadFinite(In, D.PositionM.Z) ||
        !ReadFinite(In, D.MomentBodyAm2.X) || !ReadFinite(In, D.MomentBodyAm2.Y) ||
        !ReadFinite(In, D.MomentBodyAm2.Z) || !ReadFinite(In, D.CharacteristicSizeM))
        return false;
    for (int R = 0; R < 3; ++R)
        for (int C = 0; C < 3; ++C)
            if (!ReadFinite(In, D.Orientation.M[R][C])) return false;
    return true;
}

void BadProtocol()
{
    PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
    std::cout << "}\n";
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(17);
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        std::istringstream In(Line);
        std::string Cmd;
        if (!(In >> Cmd) || Cmd.empty() || Cmd[0] == '#') continue;
        EmStatus St;
        if (Cmd == "dipole_field")
        {
            double Near = 0, Far = 0, Qx = 0, Qy = 0, Qz = 0;
            std::vector<MagneticDipole> Ds;
            if (!ReadFinite(In, Near) || !ReadFinite(In, Far) ||
                !ReadFinite(In, Qx) || !ReadFinite(In, Qy) || !ReadFinite(In, Qz) || !ReadDipoles(In, Ds))
            {
                BadProtocol();
                continue;
            }
            Vec3 B{};
            const bool Ok = DipoleFieldAt(Ds, Vec3{Qx, Qy, Qz}, Near, Far, B, St);
            PrintStatus(St);
            if (Ok) PrintVec("value", B);
            std::cout << "}\n";
        }
        else if (Cmd == "dipole_pairs")
        {
            double Near = 0, Far = 0;
            std::vector<MagneticDipole> Ds;
            if (!ReadFinite(In, Near) || !ReadFinite(In, Far) || !ReadDipoles(In, Ds))
            {
                BadProtocol();
                continue;
            }
            double Energy = 0;
            std::vector<Vec3> Forces, Intrinsic;
            Vec3 Orbital{}, TotalT{}, TotalF{};
            const bool Ok = DipolePairEnergyForces(Ds, Near, Far, Energy, Forces, Intrinsic, Orbital, TotalT, TotalF, St);
            PrintStatus(St);
            if (Ok)
            {
                std::cout << ",\"energy_J\":" << Energy << ",\"forces\":[";
                for (std::size_t I = 0; I < Forces.size(); ++I)
                {
                    if (I) std::cout << ",";
                    std::cout << "[" << Forces[I].X << "," << Forces[I].Y << "," << Forces[I].Z << "]";
                }
                std::cout << "],\"intrinsic_torques\":[";
                for (std::size_t I = 0; I < Intrinsic.size(); ++I)
                {
                    if (I) std::cout << ",";
                    std::cout << "[" << Intrinsic[I].X << "," << Intrinsic[I].Y << "," << Intrinsic[I].Z << "]";
                }
                std::cout << "]";
                PrintVec("orbital_torque", Orbital);
                PrintVec("total_torque_about_origin", TotalT);
                PrintVec("total_force", TotalF);
            }
            std::cout << "}\n";
        }
        else if (Cmd == "loop_field" || Cmd == "loop_moment")
        {
            MagneticLoop L;
            L.Id = "loop";
            std::size_t N = 0;
            if (Cmd == "loop_field")
            {
                double Wire = 0, Qx = 0, Qy = 0, Qz = 0;
                if (!ReadFinite(In, Wire) || !ReadFinite(In, Qx) || !ReadFinite(In, Qy) || !ReadFinite(In, Qz) ||
                    !(In >> N) || N > kDefaultMaxLoopSegments || !ReadFinite(In, L.CurrentA))
                {
                    BadProtocol();
                    continue;
                }
                for (std::size_t I = 0; I < N; ++I)
                {
                    double X = 0, Y = 0, Z = 0;
                    if (!ReadFinite(In, X) || !ReadFinite(In, Y) || !ReadFinite(In, Z)) { BadProtocol(); goto next_line; }
                    L.VerticesM.push_back(Vec3{X, Y, Z});
                }
                {
                    Vec3 B{};
                    const bool Ok = LoopFieldAt({L}, Vec3{Qx, Qy, Qz}, Wire, kDefaultMaxLoopSegments, B, St);
                    PrintStatus(St);
                    if (Ok) PrintVec("value", B);
                    std::cout << "}\n";
                }
            }
            else
            {
                if (!(In >> N) || N > kDefaultMaxLoopSegments || !ReadFinite(In, L.CurrentA))
                {
                    BadProtocol();
                    continue;
                }
                for (std::size_t I = 0; I < N; ++I)
                {
                    double X = 0, Y = 0, Z = 0;
                    if (!ReadFinite(In, X) || !ReadFinite(In, Y) || !ReadFinite(In, Z)) { BadProtocol(); goto next_line; }
                    L.VerticesM.push_back(Vec3{X, Y, Z});
                }
                {
                    Vec3 M{};
                    const bool Ok = LoopMagneticMoment(L, M, St);
                    PrintStatus(St);
                    if (Ok) PrintVec("value", M);
                    std::cout << "}\n";
                }
            }
        }
        else if (Cmd == "induced")
        {
            double Near = 0, Far = 0, Alpha = 0, MaxH = 0, Qx = 0, Qy = 0, Qz = 0;
            MagneticDipole Src;
            if (!ReadFinite(In, Near) || !ReadFinite(In, Far) || !ReadFinite(In, Alpha) || !ReadFinite(In, MaxH) ||
                !ReadFinite(In, Qx) || !ReadFinite(In, Qy) || !ReadFinite(In, Qz) || !ReadOneDipole(In, Src))
            {
                BadProtocol();
                continue;
            }
            Vec3 M{}, F{};
            double U = 0;
            const bool Ok = InducedDipoleInSourceField(Alpha, Src, Vec3{Qx, Qy, Qz}, Near, Far, MaxH, M, U, F, St);
            PrintStatus(St);
            if (Ok)
            {
                PrintVec("induced_moment", M);
                std::cout << ",\"energy_J\":" << U;
                PrintVec("force", F);
            }
            std::cout << "}\n";
        }
        else if (Cmd == "inductance")
        {
            double L = 0, I = 0, D = 0;
            if (!ReadFinite(In, L) || !ReadFinite(In, I) || !ReadFinite(In, D))
            {
                BadProtocol();
                continue;
            }
            InductanceConventionResult R{};
            const bool Ok = InductanceConvention(L, I, D, R, St);
            PrintStatus(St);
            if (Ok)
            {
                std::cout << ",\"field_energy_J\":" << R.FieldEnergyJ
                          << ",\"coenergy_J\":" << R.CoenergyJ
                          << ",\"flux_linkage_Wb\":" << R.FluxLinkageWb
                          << ",\"force_held_current_N\":" << R.ForceHeldCurrentN
                          << ",\"force_held_flux_N\":" << R.ForceHeldFluxN
                          << ",\"supplied_current_J_per_m\":" << R.SuppliedElectricalPerDxHeldCurrentJPerM
                          << ",\"supplied_flux_J_per_m\":" << R.SuppliedElectricalPerDxHeldFluxJPerM
                          << ",\"field_change_current_J_per_m\":" << R.FieldEnergyChangePerDxHeldCurrentJPerM
                          << ",\"field_change_flux_J_per_m\":" << R.FieldEnergyChangePerDxHeldFluxJPerM
                          << ",\"held_current_balance\":" << (R.bHeldCurrentBalance ? "true" : "false")
                          << ",\"held_flux_balance\":" << (R.bHeldFluxBalance ? "true" : "false");
            }
            std::cout << "}\n";
        }
        else
        {
            BadProtocol();
            continue;
        }
next_line:
        std::cout.flush();
    }
    return 0;
}
