// Line-protocol demonstration/test driver for the C++17 electrostatics API.
// Input: one whitespace-token command per line (no arbitrary code execution).
// Output: one JSON object per input line.
#include "spf/Electrostatics.h"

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

void PrintVector(const char* Name, const Vec3& V)
{
    std::cout << ",\"" << Name << "\":[" << V.X << "," << V.Y << "," << V.Z << "]";
}

void PrintStatus(const EmStatus& S)
{
    std::cout << "{\"status\":" << Quote(S.Code) << ",\"ok\":" << (S.bOk ? "true" : "false");
    if (!S.Message.empty()) std::cout << ",\"reason\":" << Quote(S.Message);
}

bool ReadDouble(std::istringstream& In, double& Out)
{
    if (!(In >> Out)) return false;
    return std::isfinite(Out);
}

bool ReadCharges(std::istringstream& In, std::vector<PointCharge>& Charges)
{
    std::size_t N = 0;
    if (!(In >> N) || N > kDefaultMaxSources) return false;
    Charges.clear();
    for (std::size_t I = 0; I < N; ++I)
    {
        double X = 0, Y = 0, Z = 0, Q = 0;
        if (!ReadDouble(In, X) || !ReadDouble(In, Y) || !ReadDouble(In, Z) || !ReadDouble(In, Q)) return false;
        PointCharge C;
        C.Id = "s" + std::to_string(I);
        C.PositionM = Vec3{X, Y, Z};
        C.ChargeC = Q;
        Charges.push_back(C);
    }
    return true;
}
} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::string Line;
    std::cout << std::setprecision(17);
    while (std::getline(std::cin, Line))
    {
        std::istringstream In(Line);
        std::string Cmd;
        if (!(In >> Cmd) || Cmd.empty() || Cmd[0] == '#') continue;
        EmStatus St;
        if (Cmd == "potential" || Cmd == "field")
        {
            double Eps = 0, Near = 0, X = 0, Y = 0, Z = 0;
            std::vector<PointCharge> Charges;
            if (!ReadDouble(In, Eps) || !ReadDouble(In, Near) || !ReadDouble(In, X) ||
                !ReadDouble(In, Y) || !ReadDouble(In, Z) || !ReadCharges(In, Charges))
            {
                PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                std::cout << "}\n";
                continue;
            }
            const Vec3 Query{X, Y, Z};
            if (Cmd == "potential")
            {
                double Value = 0;
                const bool bOk = PotentialAt(Charges, Eps, Near, Query, Value, St);
                PrintStatus(St);
                if (bOk) std::cout << ",\"value\":" << Value;
                std::cout << "}\n";
            }
            else
            {
                Vec3 Value{};
                const bool bOk = ElectricFieldAt(Charges, Eps, Near, Query, Value, St);
                PrintStatus(St);
                if (bOk) PrintVector("value", Value);
                std::cout << "}\n";
            }
        }
        else if (Cmd == "force" || Cmd == "net_force")
        {
            double Eps = 0, Near = 0;
            std::size_t Target = 0;
            std::vector<PointCharge> Charges;
            if (!ReadDouble(In, Eps) || !ReadDouble(In, Near))
            {
                PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                std::cout << "}\n";
                continue;
            }
            if (Cmd == "force")
            {
                if (!(In >> Target) || !ReadCharges(In, Charges))
                {
                    PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                    std::cout << "}\n";
                    continue;
                }
                Vec3 F{};
                const bool bOk = ForceOnCharge(Charges, Target, Eps, Near, F, St);
                PrintStatus(St);
                if (bOk) PrintVector("value", F);
                std::cout << "}\n";
            }
            else
            {
                if (!ReadCharges(In, Charges))
                {
                    PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                    std::cout << "}\n";
                    continue;
                }
                std::vector<Vec3> Forces;
                const bool bOk = NetForceAll(Charges, Eps, Near, Forces, St);
                PrintStatus(St);
                if (bOk)
                {
                    std::cout << ",\"value\":[";
                    for (std::size_t I = 0; I < Forces.size(); ++I)
                    {
                        if (I) std::cout << ",";
                        std::cout << "[" << Forces[I].X << "," << Forces[I].Y << "," << Forces[I].Z << "]";
                    }
                    std::cout << "]";
                }
                std::cout << "}\n";
            }
        }
        else if (Cmd == "pair_energy")
        {
            double Eps = 0, Near = 0;
            std::vector<PointCharge> Charges;
            if (!ReadDouble(In, Eps) || !ReadDouble(In, Near) || !ReadCharges(In, Charges))
            {
                PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                std::cout << "}\n";
                continue;
            }
            double Value = 0;
            const bool bOk = PairEnergyAll(Charges, Eps, Near, Value, St);
            PrintStatus(St);
            if (bOk) std::cout << ",\"value\":" << Value;
            std::cout << "}\n";
        }
        else if (Cmd == "work")
        {
            double Eps = 0, Near = 0, Q = 0, Sx = 0, Sy = 0, Sz = 0, Ex = 0, Ey = 0, Ez = 0;
            std::vector<PointCharge> Charges;
            if (!ReadDouble(In, Eps) || !ReadDouble(In, Near) || !ReadDouble(In, Q) ||
                !ReadDouble(In, Sx) || !ReadDouble(In, Sy) || !ReadDouble(In, Sz) ||
                !ReadDouble(In, Ex) || !ReadDouble(In, Ey) || !ReadDouble(In, Ez) ||
                !ReadCharges(In, Charges))
            {
                PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "invalid arguments"});
                std::cout << "}\n";
                continue;
            }
            double WorkField = 0, WorkExternal = 0;
            const bool bOk = WorkByFieldOnTestCharge(Charges, Eps, Near, Q,
                Vec3{Sx, Sy, Sz}, Vec3{Ex, Ey, Ez}, WorkField, WorkExternal, St);
            PrintStatus(St);
            if (bOk)
                std::cout << ",\"value\":" << WorkField << ",\"work_external_J\":" << WorkExternal;
            std::cout << "}\n";
        }
        else
        {
            PrintStatus(EmStatus{false, "REFUSED_BAD_PROTOCOL", "unknown command"});
            std::cout << "}\n";
        }
        std::cout.flush();
    }
    return 0;
}
