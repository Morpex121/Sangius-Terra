// Independent C++ tests for the adapted thermodynamic core.
// First block mirrors Sangius Terra Game.Materials.Enthalpy.* invariants with
// original MakeWaterProfile constants (2090/4217/2020/334000/2260000).
// Second block exercises catalog rows through the standalone CSV path.
#include "spf/MaterialCsv.h"
#include "spf/ThermalMaterial.h"

#include <cmath>
#include <iostream>
#include <string>

namespace
{
int Failures = 0;
bool Nearly(float A, float B, float Tol) { return std::abs(A - B) <= Tol; }
void Check(const char* Name, bool Ok)
{
    std::cout << (Ok ? "PASS " : "FAIL ") << Name << "\n";
    if (!Ok) ++Failures;
}

spf::FMaterialProfile OriginalWaterProfile()
{
    spf::FMaterialProfile P;
    P.MaterialName = "Water";
    P.Density_kgm3 = 1000.f;
    P.HeatCapacity_JkgK = 4217.f;
    P.ThermalConductivity_WmK = 0.6f;
    P.MeltingPoint_K = 305.f; // overwritten below to 300K test anchors
    P.MeltingPoint_K = 273.15f;
    P.BoilingPoint_K = 373.15f;
    P.SpecificHeatSolid_JkgK = 2090.f;
    P.SpecificHeatLiquid_JkgK = 4217.f;
    P.SpecificHeatGas_JPerKgK = 2020.f;
    P.LatentHeatFusion_JPerKg = 334000.f;
    P.LatentHeatVaporization_JPerKg = 2260000.f;
    P.bIsFreezable = true;
    return P;
}

std::string CatalogPath()
{
    return "Data/Materials/materials.csv";
}
}

int main()
{
    // Original Enthalpy.FreezingCondensationReversible test invariants.
    {
        spf::FMaterialProfile P = OriginalWaterProfile();
        P.Temperature_K = 300.f;
        P.AddHeatEnergy(0.f, 1.f);
        const float E0 = P.InternalEnergy_J;
        const float FreezeOut = 4217.f * (300.f - 273.15f) + 334000.f + 2090.f * 10.f;
        P.AddHeatEnergy(-FreezeOut, 1.f);
        Check("water_freezes_to_263.15K_solid", Nearly(P.Temperature_K, 263.15f, 0.05f) && P.Phase == spf::EMaterialPhase::Solid);
        P.AddHeatEnergy(FreezeOut, 1.f);
        Check("water_melts_back_to_300K_liquid", Nearly(P.Temperature_K, 300.f, 0.05f) && P.Phase == spf::EMaterialPhase::Liquid);
        Check("freeze_melt_roundtrip_conserves_internal_energy",
            Nearly(P.InternalEnergy_J, E0, 1.0e-4f * std::max(std::abs(E0), 1.f)));
    }
    // Original Enthalpy.WaterBoilingPlateau invariants.
    {
        spf::FMaterialProfile P = OriginalWaterProfile();
        P.Temperature_K = 373.15f;
        P.AddHeatEnergy(0.f, 1.f);
        const float Lv = P.LatentHeatVaporization_JPerKg;
        P.AddHeatEnergy(0.5f * Lv, 1.f);
        Check("boiling_plateau_stays_liquid_at_373.15K",
            P.Temperature_K <= 373.15f && Nearly(P.Temperature_K, 373.15f, 0.01f) && P.Phase == spf::EMaterialPhase::Liquid);
        P.AddHeatEnergy(0.5f * Lv + 2020.f * 5.f, 1.f);
        Check("steam_heats_to_378.15K_gas", Nearly(P.Temperature_K, 378.15f, 0.05f) && P.Phase == spf::EMaterialPhase::Gas);
    }

    // Catalog path: exact CSV Water row (committed snapshot).
    {
        spf::MaterialRecord Water;
        std::string Err;
        const bool Loaded = spf::LoadMaterialById(CatalogPath(), "Water", Water, Err);
        Check("catalog_water_loaded", Loaded);
        if (Loaded)
        {
            spf::FMaterialProfile P = spf::BuildProfileFromRecord(Water);
            P.Temperature_K = 300.f;
            P.AddHeatEnergy(0.f, 1.f);
            const float E0 = P.InternalEnergy_J;
            P.AddHeatEnergy(42170.f, 1.f);
            Check("catalog_water_300K_plus_42170J_is_310K",
                Nearly(P.Temperature_K, 310.f, 0.05f) && P.Phase == spf::EMaterialPhase::Liquid);

            spf::FMaterialProfile Q = spf::BuildProfileFromRecord(Water);
            Q.Temperature_K = 270.f;
            Q.AddHeatEnergy(0.f, 1.f);
            Q.AddHeatEnergy(10000.f, 1.f);
            Check("catalog_water_fusion_plateau_270K_plus_10000J",
                Nearly(Q.Temperature_K, 273.f, 0.01f) && Q.SolidFraction > 0.f && Q.SolidFraction < 1.f);

            spf::FMaterialProfile R = spf::BuildProfileFromRecord(Water);
            R.Temperature_K = 300.f;
            R.AddHeatEnergy(0.f, 1.f);
            R.AddHeatEnergy(-(4217.f * 27.f + 350016.f + 2217.f * 10.f), 1.f);
            Check("catalog_water_freezes_and_energy_clamps", R.Phase == spf::EMaterialPhase::Solid && Nearly(R.Temperature_K, 263.f, 0.05f));
        }
    }
    // Catalog path: multiple materials with different parameters.
    {
        struct Case { const char* Id; float T0; float Heat; float ExpectedT; };
        const Case Cases[] = {
            {"Copper", 300.f, 889.f * 50.f, 350.f},
            {"Granite", 300.f, 769.f * 100.f, 400.f},
            {"Quartz", 300.f, 479.f * 100.f, 400.f},
            {"Iron", 300.f, 518.f * 100.f, 400.f}
        };
        for (const Case& C : Cases)
        {
            spf::MaterialRecord Rec;
            std::string Err;
            const bool Ok = spf::LoadMaterialById(CatalogPath(), C.Id, Rec, Err);
            if (!Ok) { Check(C.Id, false); continue; }
            spf::FMaterialProfile P = spf::BuildProfileFromRecord(Rec);
            P.Temperature_K = C.T0;
            P.AddHeatEnergy(0.f, 1.f);
            const float Before = P.InternalEnergy_J;
            const float Applied = P.AddHeatEnergy(C.Heat, 1.f);
            const bool Balance = std::abs(Before + Applied - P.InternalEnergy_J) <= 1.0e-3f * std::max(1.f, std::abs(Before));
            Check((std::string("catalog_single_phase_") + C.Id).c_str(),
                Nearly(P.Temperature_K, C.ExpectedT, 0.05f) && P.Phase == spf::EMaterialPhase::Solid && Balance);
        }
    }
    // Catalog path: Copper melting plateau uses catalog data, t_boil=0 omits boil.
    {
        spf::MaterialRecord Rec;
        std::string Err;
        const bool Ok = spf::LoadMaterialById(CatalogPath(), "Copper", Rec, Err);
        Check("catalog_copper_loaded", Ok);
        if (Ok && Rec.BoilingPoint == 0.f)
        {
            spf::FMaterialProfile P = spf::BuildProfileFromRecord(Rec);
            P.Temperature_K = 1358.f; // exactly at melt; initialize will land at HMeltStart
            P.AddHeatEnergy(0.f, 1.f);
            const float E0 = P.InternalEnergy_J;
            P.AddHeatEnergy(0.5f * Rec.LatentHeatFusion, 1.f);
            Check("catalog_copper_fusion_plateau_partial",
                Nearly(P.Temperature_K, 1358.f, 0.01f) && P.SolidFraction > 0.f && P.SolidFraction < 1.f && P.InternalEnergy_J > E0);
            P.AddHeatEnergy(0.5f * Rec.LatentHeatFusion + 1.f, 1.f);
            Check("catalog_copper_liquid_after_full_fusion_and_no_boil_plateau",
                P.Phase == spf::EMaterialPhase::Liquid && P.SolidFraction == 0.f);
        }
    }
    std::cout << (Failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return Failures == 0 ? 0 : 1;
}
