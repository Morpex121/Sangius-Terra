// SPF-MATERIAL-FUNCTIONS-1 C++ evaluator tests.
// Production extension must be catalog-derived; family fixtures are synthetic test-only data.
#include "spf/PropertyFunctions.h"

#include <cmath>
#include <iostream>
#include <map>
#include <string>

namespace
{
int Failures = 0;
void Check(const char* Name, bool Ok)
{
    std::cout << (Ok ? "PASS " : "FAIL ") << Name << "\n";
    if (!Ok) ++Failures;
}
bool Nearly(double A, double B, double Tol = 1.0e-9) { return std::abs(A - B) <= Tol; }

std::map<std::string, std::string> State(std::initializer_list<std::pair<const char*, const char*>> Items)
{
    std::map<std::string, std::string> S;
    for (const auto& Item : Items) S[Item.first] = Item.second;
    return S;
}
}

int main()
{
    const std::string Csv = "Data/Materials/materials.csv";
    const std::string Prod = "Data/MaterialFunctions/property_functions.json";
    const std::string Fixture = "Tests/fixtures/material-functions-fixture.json";
    const std::string BadSchema = "Tests/fixtures/material-functions-bad-schema.json";

    spf::PropertyExtension Ext;
    std::string Err;
    Check("production_extension_loads", Ext.Load(Prod, Err));
    Check("production_schema_version_1_0", Ext.SchemaVersion() == "1.0" && Ext.ExtensionVersion() == "1.0.0");
    Check("production_function_count_4", Ext.FunctionIds().size() == 4);

    {
        spf::FPropertyRequest R;
        R.MaterialId = "Copper"; R.FunctionId = "Copper.thermal_conductivity";
        spf::FPropertyResult Out;
        Check("constant_catalog_eval_true", Ext.Evaluate(Csv, R, Out, Err));
        Check("constant_catalog_copper_kth_401", Out.Status == "OK" && Out.bHasValue && Nearly(Out.Value, 401.0) && Out.Unit == "W/(m*K)");
        Check("constant_catalog_provenance_and_uncertainty", Out.ProvenanceSource == "Data/Materials/materials.csv" && Out.Uncertainty == "NOT_PROVIDED_BY_SOURCE");
    }
    {
        spf::PropertyExtension E;
        Check("bad_schema_rejected", !E.Load(BadSchema, Err) && Err.find("schema_version") != std::string::npos);
    }
    {
        spf::FPropertyResult Out;
        Check("implicit_constant_copper_density", Ext.EvaluateImplicitConstant(Csv, "Copper", "density", "kg/m^3", {}, Out, Err) && Out.Status == "OK" && Nearly(Out.Value, 8960.0));
        Check("implicit_constant_missing_t_boil", Ext.EvaluateImplicitConstant(Csv, "Copper", "t_boil", "K", {}, Out, Err) && Out.Status == "DATA_MISSING" && !Out.bHasValue);
        Check("implicit_constant_unknown_field", Ext.EvaluateImplicitConstant(Csv, "Copper", "nope_field", "x", {}, Out, Err) && Out.Status == "DATA_MISSING");
    }
    {
        spf::FPropertyRequest R;
        R.MaterialId = "Water"; R.FunctionId = "Water.specific_heat_by_phase";
        R.State = State({{"phase", "Solid"}});
        spf::FPropertyResult Out;
        Ext.Evaluate(Csv, R, Out, Err);
        Check("phase_solid_2217", Out.Status == "OK" && Nearly(Out.Value, 2217.0));
        R.State = State({{"phase", "Liquid"}});
        Ext.Evaluate(Csv, R, Out, Err);
        Check("phase_liquid_4217", Out.Status == "OK" && Nearly(Out.Value, 4217.0));
        R.State = State({{"phase", "Gas"}});
        Ext.Evaluate(Csv, R, Out, Err);
        Check("phase_gas_2067", Out.Status == "OK" && Nearly(Out.Value, 2067.0));
        R.State = State({{"phase", "Plasma"}});
        Ext.Evaluate(Csv, R, Out, Err);
        Check("phase_plasma_out_of_range", Out.Status == "OUT_OF_RANGE" && !Out.bHasValue && Out.bOutOfRange);
        R.State = {};
        Ext.Evaluate(Csv, R, Out, Err);
        Check("phase_missing_state", Out.Status == "MISSING_STATE_VARIABLE" && Out.ErrorCode == "MISSING_STATE_VARIABLE");
    }
    {
        spf::FPropertyRequest R;
        R.MaterialId = "Copper"; R.FunctionId = "Water.specific_heat_by_phase";
        spf::FPropertyResult Out;
        Check("material_mismatch_rejected", !Ext.Evaluate(Csv, R, Out, Err) && Err.find("bound to material") != std::string::npos);
        R.FunctionId = "NoSuchFunction";
        Check("unknown_function_rejected", !Ext.Evaluate(Csv, R, Out, Err) && Err.find("PROPERTY_FUNCTION_NOT_FOUND") != std::string::npos);
    }

    spf::PropertyExtension Fx;
    Check("fixture_extension_loads", Fx.Load(Fixture, Err));
    Check("fixture_function_count_8", Fx.FunctionIds().size() == 8);
    {
        auto Eval = [&](const char* FunctionId, std::map<std::string, std::string> S) -> spf::FPropertyResult
        {
            spf::FPropertyRequest R;
            R.MaterialId = "Copper";
            if (std::string(FunctionId).find("Water.") == 0) R.MaterialId = "Water";
            R.FunctionId = FunctionId;
            R.State = std::move(S);
            spf::FPropertyResult Out;
            std::string E;
            Fx.Evaluate(Csv, R, Out, E);
            return Out;
        };
        auto Out = Eval("Copper.constant_test", {});
        Check("constant_value_123_5", Out.Status == "OK" && Nearly(Out.Value, 123.5) && Out.Unit == "test_unit");

        Out = Eval("Water.thermal_conductivity_linear_test", State({{"temperature_K", "323"}}));
        Check("temperature_dependent_linear_midpoint", Out.Status == "OK" && Nearly(Out.Value, 0.615));
        Out = Eval("Water.thermal_conductivity_linear_test", State({{"temperature_K", "400"}}));
        Check("temperature_dependent_refuse_out_of_range", Out.Status == "OUT_OF_RANGE" && !Out.bHasValue && !Out.bClamped);
        Out = Eval("Water.thermal_conductivity_linear_test", {});
        Check("temperature_dependent_missing_state", Out.Status == "MISSING_STATE_VARIABLE");

        Out = Eval("Copper.conductivity_tabulated_clamp", State({{"temperature_K", "600"}}));
        Check("tabulated_clamp_high_380", Out.Status == "OK" && Nearly(Out.Value, 380.0) && Out.bClamped);
        Out = Eval("Copper.conductivity_tabulated_clamp", State({{"temperature_K", "250"}}));
        Check("tabulated_clamp_low_400", Out.Status == "OK" && Nearly(Out.Value, 400.0) && Out.bClamped);
        Out = Eval("Copper.conductivity_tabulated_clamp", State({{"temperature_K", "400"}}));
        Check("tabulated_linear_midpoint_390", Out.Status == "OK" && Nearly(Out.Value, 390.0) && !Out.bClamped);

        Out = Eval("Water.piecewise_test", State({{"temperature_K", "272"}}));
        Check("piecewise_first_segment_2217", Out.Status == "OK" && Nearly(Out.Value, 2217.0));
        Out = Eval("Water.piecewise_test", State({{"temperature_K", "300"}}));
        Check("piecewise_second_segment_4217", Out.Status == "OK" && Nearly(Out.Value, 4217.0));
        Out = Eval("Water.piecewise_test", State({{"temperature_K", "373"}}));
        Check("piecewise_boundary_uses_next_segment", Out.Status == "OK" && Nearly(Out.Value, 2067.0));
        Out = Eval("Water.piecewise_test", State({{"temperature_K", "269"}}));
        Check("piecewise_refuse_out_of_range", Out.Status == "OUT_OF_RANGE");

        Out = Eval("Copper.composition_test_mass", State({{"comp_Fe", "0.25"}, {"comp_C", "0.75"}}));
        Check("composition_mass_weighted_77_5", Out.Status == "OK" && Nearly(Out.Value, 77.5) && Out.Weighting == "mass");
        Out = Eval("Copper.composition_test_volume", State({{"comp_Fe", "0.25"}, {"comp_C", "0.75"}}));
        Check("composition_volume_declared", Out.Status == "OK" && Nearly(Out.Value, 77.5) && Out.Weighting == "volume");
        Out = Eval("Copper.composition_test_mass", State({{"comp_Fe", "0.2"}, {"comp_C", "0.7"}}));
        Check("composition_weights_not_normalized", Out.Status == "INVALID_STATE" && Out.ErrorCode == "COMPOSITION_WEIGHTS_NOT_NORMALIZED");
        Out = Eval("Copper.composition_test_mass", State({{"comp_Fe", "-0.25"}, {"comp_C", "1.25"}}));
        Check("composition_negative_weight", Out.Status == "INVALID_STATE" && Out.ErrorCode == "NEGATIVE_COMPOSITION_WEIGHT");

        Out = Eval("Copper.damage_test", State({{"damage", "0"}}));
        Check("damage_zero_400", Out.Status == "OK" && Nearly(Out.Value, 400.0));
        Out = Eval("Copper.damage_test", State({{"damage", "0.5"}}));
        Check("damage_half_225", Out.Status == "OK" && Nearly(Out.Value, 225.0));
        Out = Eval("Copper.damage_test", State({{"damage", "1"}}));
        Check("damage_one_50", Out.Status == "OK" && Nearly(Out.Value, 50.0));
        Out = Eval("Copper.damage_test", State({{"damage", "1.2"}}));
        Check("damage_out_of_range", Out.Status == "OUT_OF_RANGE" && !Out.bHasValue);
        Out = Eval("Copper.damage_test", State({{"damage", "abc"}}));
        Check("damage_non_numeric_invalid_state", Out.Status == "INVALID_STATE");
    }
    std::cout << (Failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return Failures == 0 ? 0 : 1;
}
