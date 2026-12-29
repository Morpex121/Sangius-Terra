#include "spf/MaterialCsv.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace spf
{
namespace
{
    std::string Trim(const std::string& S)
    {
        size_t A = 0;
        while (A < S.size() && std::isspace(static_cast<unsigned char>(S[A]))) ++A;
        size_t B = S.size();
        while (B > A && std::isspace(static_cast<unsigned char>(S[B - 1]))) --B;
        return S.substr(A, B - A);
    }

    // RFC4180-style parsing for one logical record (supports quoted commas and
    // doubled quotes); consumed characters include line breaks inside quotes.
    bool ReadCsvRow(std::istream& In, std::vector<std::string>& Out)
    {
        Out.clear();
        std::string Cur;
        bool InQuotes = false;
        bool Any = false;
        char C = 0;
        while (In.get(C))
        {
            Any = true;
            if (InQuotes)
            {
                if (C == '"')
                {
                    if (In.peek() == '"') { In.get(C); Cur.push_back('"'); }
                    else { InQuotes = false; }
                }
                else
                {
                    Cur.push_back(C);
                }
            }
            else if (C == '"')
            {
                InQuotes = true;
            }
            else if (C == ',')
            {
                Out.push_back(Cur);
                Cur.clear();
            }
            else if (C == '\n')
            {
                if (!Cur.empty() && Cur.back() == '\r') Cur.pop_back();
                Out.push_back(Cur);
                return true;
            }
            else
            {
                Cur.push_back(C);
            }
        }
        if (!Any) return false;
        if (!Cur.empty() && Cur.back() == '\r') Cur.pop_back();
        Out.push_back(Cur);
        return true;
    }

    float Number(const std::unordered_map<std::string, std::string>& Row, const char* Key)
    {
        auto It = Row.find(Key);
        if (It == Row.end() || It->second.empty()) return 0.f;
        return std::strtof(It->second.c_str(), nullptr);
    }

    bool HasFlag(const std::string& Flags, const char* Flag)
    {
        std::stringstream Ss(Flags);
        std::string Part;
        while (std::getline(Ss, Part, '|'))
        {
            if (Part == Flag) return true;
        }
        return false;
    }

    float FirstPositive(float A, float B)
    {
        if (A > 0.f) return A;
        return B;
    }
}

bool LoadMaterialById(const std::string& CsvPath, const std::string& MaterialId,
    MaterialRecord& Out, std::string& OutError)
{
    std::ifstream In(CsvPath, std::ios::binary);
    if (!In)
    {
        OutError = "cannot open materials.csv: " + CsvPath;
        return false;
    }
    std::vector<std::string> HeaderCells;
    if (!ReadCsvRow(In, HeaderCells) || HeaderCells.empty())
    {
        OutError = "materials.csv has no header";
        return false;
    }
    if (!HeaderCells.empty() && HeaderCells[0].size() >= 3 &&
        static_cast<unsigned char>(HeaderCells[0][0]) == 0xEF &&
        static_cast<unsigned char>(HeaderCells[0][1]) == 0xBB &&
        static_cast<unsigned char>(HeaderCells[0][2]) == 0xBF)
    {
        HeaderCells[0].erase(0, 3);
    }
    for (std::string& H : HeaderCells) H = Trim(H);

    std::vector<std::string> Cells;
    int Line = 1;
    while (ReadCsvRow(In, Cells))
    {
        ++Line;
        if (Cells.size() == 1 && Cells[0].empty()) continue;
        if (Cells.size() != HeaderCells.size())
        {
            OutError = "materials.csv line " + std::to_string(Line) + ": cell count mismatch";
            return false;
        }
        std::unordered_map<std::string, std::string> Row;
        for (size_t I = 0; I < HeaderCells.size(); ++I) Row[HeaderCells[I]] = Cells[I];
        const std::string& Id = Row["id"];
        if (Id == MaterialId)
        {
            Out = MaterialRecord{};
            Out.Id = Id;
            Out.Name = Row["name"];
            Out.Category = Row["category"];
            Out.PhysicalType = Row["phystype"];
            Out.Flags = Row["flags"];
            Out.ProcessingConstraint = Row["proc"];
            Out.Origin = Row["origin"];
            Out.SourceLine = Line;
            Out.Raw = Row;
            Out.Density = Number(Row, "density");
            Out.MeltingPoint = Number(Row, "t_melt");
            Out.BoilingPoint = Number(Row, "t_boil");
            Out.HeatCapacity = Number(Row, "specific_heat_solid");
            if (Out.HeatCapacity <= 0.f) Out.HeatCapacity = Number(Row, "cp_s");
            if (Out.HeatCapacity <= 0.f) Out.HeatCapacity = 840.f;
            Out.SpecificHeatSolid = FirstPositive(Number(Row, "specific_heat_solid"), Number(Row, "cp_s"));
            Out.SpecificHeatLiquid = FirstPositive(Number(Row, "specific_heat_liquid"), Number(Row, "cp_l"));
            Out.SpecificHeatGas = FirstPositive(Number(Row, "specific_heat_gas"), Number(Row, "cp_g"));
            Out.LatentHeatFusion = FirstPositive(Number(Row, "latent_fusion"), Number(Row, "lf"));
            Out.LatentHeatVaporization = FirstPositive(Number(Row, "latent_vaporization"), Number(Row, "lv"));
            Out.YoungModulus = Number(Row, "young_modulus");
            Out.ThermalExpansion = Number(Row, "thermal_expansion");
            Out.DielectricStrength = Number(Row, "dielectric_strength");
            Out.Emissivity = Number(Row, "emissivity");
            Out.Porosity = Number(Row, "porosity");
            Out.TensileStrength = Number(Row, "tensile_strength");
            Out.ActivationEnergy = Number(Row, "activation_energy");
            Out.CompressiveStrength = Number(Row, "strength");
            Out.ThermalConductivity = Number(Row, "kth");
            Out.ElectricalConductivity = Number(Row, "elec");
            Out.LifeDrain = Number(Row, "lifedrain");
            Out.MemoryCapacity = Number(Row, "memory");
            Out.TimeResonance = Number(Row, "timeres");
            Out.MagicalConductivity = Number(Row, "magic_cond");
            Out.YieldPercent = Number(Row, "yield_pct");
            Out.bIsFlammable = Row["flammable"] == "1";
            Out.bCanOxidize = HasFlag(Out.Flags, "oxidizes");
            Out.bCharsWhenHeated = HasFlag(Out.Flags, "chars");
            Out.bCracksWhenFrozen = HasFlag(Out.Flags, "cracks_frozen");
            Out.bIsFreezable = HasFlag(Out.Flags, "freezable");
            Out.bDecomposesInsteadOfMelting = HasFlag(Out.Flags, "decomposes");
            const std::string& Br = Row["brittle_response"];
            Out.BrittlenessResponse = Br.empty() ? "Constant" : Br;
            return true;
        }
    }
    OutError = "material id not found: " + MaterialId;
    return false;
}

FMaterialProfile BuildProfileFromRecord(const MaterialRecord& Record)
{
    FMaterialProfile Profile;
    Profile.MaterialName = Record.Id;
    Profile.Density_kgm3 = Record.Density;
    Profile.HeatCapacity_JkgK = Record.HeatCapacity;
    Profile.ThermalConductivity_WmK = Record.ThermalConductivity;
    Profile.Emissivity = Record.Emissivity;
    Profile.MeltingPoint_K = Record.MeltingPoint;
    Profile.BoilingPoint_K = Record.BoilingPoint;

    const FMaterialProfile Defaults;
    Profile.SpecificHeatSolid_JkgK = Record.SpecificHeatSolid > 0.f ? Record.SpecificHeatSolid : Defaults.SpecificHeatSolid_JkgK;
    Profile.SpecificHeatLiquid_JkgK = Record.SpecificHeatLiquid > 0.f ? Record.SpecificHeatLiquid : Defaults.SpecificHeatLiquid_JkgK;
    Profile.SpecificHeatGas_JPerKgK = Record.SpecificHeatGas > 0.f ? Record.SpecificHeatGas : Defaults.SpecificHeatGas_JPerKgK;
    Profile.LatentHeatFusion_JPerKg = Record.LatentHeatFusion > 0.f ? Record.LatentHeatFusion : Defaults.LatentHeatFusion_JPerKg;
    Profile.LatentHeatVaporization_JPerKg = Record.LatentHeatVaporization > 0.f ? Record.LatentHeatVaporization : Defaults.LatentHeatVaporization_JPerKg;

    Profile.ElectricalConductivity = Record.ElectricalConductivity;
    Profile.DielectricStrength = Record.DielectricStrength;
    Profile.YoungModulus_GPa = Record.YoungModulus;
    Profile.Plasticity = Record.Plasticity;
    Profile.ThermalExpansion_1perK = Record.ThermalExpansion;
    Profile.Porosity = Record.Porosity;
    Profile.TensileStrength_MPa = Record.TensileStrength;
    Profile.ActivationEnergy_Jmol = Record.ActivationEnergy;
    Profile.bDecomposesInsteadOfMelting = Record.bDecomposesInsteadOfMelting;
    Profile.bIsFlammable = Record.bIsFlammable;
    Profile.bCanOxidize = Record.bCanOxidize;
    Profile.bCharsWhenHeated = Record.bCharsWhenHeated;
    Profile.bCracksWhenFrozen = Record.bCracksWhenFrozen;
    Profile.bIsFreezable = Record.bIsFreezable;
    Profile.MagicalConductivity = Record.MagicalConductivity;
    Profile.BrittlenessResponse = EBrittlenessResponse::Constant;
    if (Record.BrittlenessResponse == "IncreasesWhenHeated") Profile.BrittlenessResponse = EBrittlenessResponse::IncreasesWhenHeated;
    else if (Record.BrittlenessResponse == "DecreasesWhenHeated") Profile.BrittlenessResponse = EBrittlenessResponse::DecreasesWhenHeated;

    // Same initial phase rule as UMaterialData::ToProfile (Temperature_K default 293 K).
    if (Profile.bDecomposesInsteadOfMelting && Profile.MeltingPoint_K > SPF_SMALL_NUMBER)
    {
        Profile.Phase = Profile.Temperature_K >= Profile.MeltingPoint_K
            ? EMaterialPhase::Gas : EMaterialPhase::Solid;
    }
    else
    {
        const bool bCanBoil = Profile.BoilingPoint_K > SPF_SMALL_NUMBER;
        const bool bCanMelt = Profile.MeltingPoint_K > SPF_SMALL_NUMBER;
        Profile.Phase = (bCanBoil && Profile.Temperature_K >= Profile.BoilingPoint_K) ? EMaterialPhase::Gas
            : ((bCanMelt && Profile.Temperature_K >= Profile.MeltingPoint_K) ? EMaterialPhase::Liquid : EMaterialPhase::Solid);
    }
    return Profile;
}

} // namespace spf
