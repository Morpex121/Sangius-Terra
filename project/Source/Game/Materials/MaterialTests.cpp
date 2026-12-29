#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialTransform.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraContactCurveTest,"Game.Materials.TerraContactCurve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraContactCurveTest::RunTest(const FString&)
{
    FMaterialProfile A,B;
    A.HeatCapacity_JkgK=A.SpecificHeatSolid_JkgK=A.SpecificHeatLiquid_JkgK=A.SpecificHeatGas_JPerKgK=10.f;
    A.MeltingPoint_K=300.f;
    A.BoilingPoint_K=500.f;
    A.LatentHeatFusion_JPerKg=1000.f;
    A.LatentHeatVaporization_JPerKg=500.f;
    A.bDecomposesInsteadOfMelting=false;
    B=A;
    A.InternalEnergy_J=2200.f;
    B.InternalEnergy_J=1200.f;
    A.AddHeatEnergy(0,1); B.AddHeatEnergy(0,1);
    TestTrue(TEXT("analytic constant capacities"),FMath::Abs(A.ContactEnergyJ(1,B,1,5.)-500.*(1.-FMath::Exp(-1.)))<1.e-6);
    TestEqual(TEXT("no zero mass transfer"),A.ContactEnergyJ(0,B,1,5.),0.);
    A.InternalEnergy_J=6250.f;
    B.InternalEnergy_J=3500.f;
    A.AddHeatEnergy(0,1); B.AddHeatEnergy(0,1);
    TestEqual(TEXT("dual latent plateau"),A.ContactEnergyJ(1,B,1,.5),100.);
    A.InternalEnergy_J=7500.f;
    B.InternalEnergy_J=1000.f;
    A.AddHeatEnergy(0,1); B.AddHeatEnergy(0,1);
    const double Q=A.ContactEnergyJ(1,B,1,1000.);
    TestTrue(TEXT("boiling and melting crossed"),FMath::Abs(Q-3250.)<1.e-6);
    TestEqual(TEXT("reciprocal"),B.ContactEnergyJ(1,A,1,1000.),-Q);
    const float First=static_cast<float>(A.ContactEnergyJ(1,B,1,4.));
    A.AddHeatEnergy(-First,1); B.AddHeatEnergy(First,1);
    const float Tail=static_cast<float>(A.ContactEnergyJ(1,B,1,996.));
    A.AddHeatEnergy(-Tail,1); B.AddHeatEnergy(Tail,1);
    TestTrue(TEXT("step split and conservation"),FMath::Abs(A.Temperature_K-325.)<.001 &&
        FMath::Abs(B.Temperature_K-325.)<.001 && FMath::Abs(A.InternalEnergy_J+B.InternalEnergy_J-8500.)<.002);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialProfileTest, "Game.Materials.Profile",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialProfileTest::RunTest(const FString&)
{
    FMaterialProfile Stone = MakeStoneProfile();
    TestEqual(TEXT("Stone name"), Stone.MaterialName, FName(TEXT("Stone")));
    TestTrue(TEXT("Density positive"), Stone.Density_kgm3 > 0.f);
    TestTrue(TEXT("Melting point above room temperature"), Stone.MeltingPoint_K > 300.f);

    FFieldState Delta;
    Delta.Temperature = 500.f;
    Stone.ApplyFieldDelta(Delta, 5.f, 10.f);
    TestTrue(TEXT("Material heated"), Stone.Temperature_K > 293.f);
    TestTrue(TEXT("Internal energy increased"), Stone.InternalEnergy_J > 0.f);
    TestEqual(TEXT("Stone is liquid above its melting point"), Stone.Phase, EMaterialPhase::Liquid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialMagicalConductivityTest, "Game.Materials.MagicalConductivity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialMagicalConductivityTest::RunTest(const FString&)
{
    FMaterialProfile Crystal = MakeCrystalProfile();
    FMaterialProfile Iron = MakeIronProfile();
    FMaterialProfile Air = MakeAirProfile();
    FMaterialProfile Water = MakeWaterProfile();
    FMaterialProfile Stone = MakeStoneProfile();
    TestTrue(TEXT("Crystal conducts magic better than iron"), Crystal.GetMagicalConductivity() > Iron.GetMagicalConductivity());
    TestTrue(TEXT("Crystal conductivity is 2.0"), FMath::IsNearlyEqual(Crystal.GetMagicalConductivity(), 2.f));
    TestTrue(TEXT("Air conductivity is 1.5"), FMath::IsNearlyEqual(Air.GetMagicalConductivity(), 1.5f));
    TestTrue(TEXT("Water conductivity is 1.0"), FMath::IsNearlyEqual(Water.GetMagicalConductivity(), 1.f));
    TestTrue(TEXT("Stone conductivity is 0.7"), FMath::IsNearlyEqual(Stone.GetMagicalConductivity(), 0.7f));
    TestTrue(TEXT("Iron conductivity is 0.3"), FMath::IsNearlyEqual(Iron.GetMagicalConductivity(), 0.3f));
    Iron.OxidationLevel = 1.f;
    TestTrue(TEXT("Full oxidation halves conductivity"), FMath::IsNearlyEqual(Iron.GetMagicalConductivity(), 0.15f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialStrengthVsTempTest, "Game.Materials.StrengthVsTemp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialStrengthVsTempTest::RunTest(const FString&)
{
    FMaterialProfile ColdIron = MakeIronProfile();
    FMaterialProfile HotIron = MakeIronProfile();
    ColdIron.Temperature_K = 293.15f;
    HotIron.Temperature_K = 1200.f;
    TestTrue(TEXT("Hot iron is weaker than cold iron"), HotIron.GetEffectiveStrength() < ColdIron.GetEffectiveStrength());

    FMaterialProfile ColdStone = MakeStoneProfile();
    FMaterialProfile HotStone = MakeStoneProfile();
    ColdStone.Brittleness = 0.5f;
    HotStone.Brittleness = 0.5f;
    ColdStone.Temperature_K = 293.15f;
    HotStone.Temperature_K = 1200.f;
    TestTrue(TEXT("Cold stone is more brittle than hot stone"), ColdStone.GetEffectiveBrittleness() > HotStone.GetEffectiveBrittleness());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialProfilesTest, "Game.Materials.Profiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialProfilesTest::RunTest(const FString&)
{
    const FMaterialProfile Profiles[] = {
        MakeStoneProfile(), MakeIronProfile(), MakeWaterProfile(), MakeCopperProfile(), MakeWoodProfile(),
        MakeFleshProfile(), MakeCrystalProfile(), MakeAirProfile(), MakeIceProfile(), MakeLavaProfile(),
        MakeCharcoalProfile(), MakeGlassProfile(), MakeBoneProfile()
    };
    const FName ExpectedNames[] = {
        FName(TEXT("Stone")), FName(TEXT("Iron")), FName(TEXT("Water")), FName(TEXT("Copper")), FName(TEXT("Wood")),
        FName(TEXT("Flesh")), FName(TEXT("Crystal")), FName(TEXT("Air")), FName(TEXT("Ice")), FName(TEXT("Lava")),
        FName(TEXT("Charcoal")), FName(TEXT("Glass")), FName(TEXT("Bone"))
    };
    TestTrue(TEXT("All 13 profiles are covered"), UE_ARRAY_COUNT(Profiles) == 13);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Profiles); ++Index)
    {
        TestEqual(FString::Printf(TEXT("Profile %d name"), Index), Profiles[Index].MaterialName, ExpectedNames[Index]);
        TestTrue(FString::Printf(TEXT("Profile %d positive density"), Index), Profiles[Index].Density_kgm3 > 0.f);
        TestTrue(FString::Printf(TEXT("Profile %d positive heat capacity"), Index), Profiles[Index].HeatCapacity_JkgK > 0.f);
    }

    TestTrue(TEXT("Flesh properties"), FMath::IsNearlyEqual(Profiles[5].Density_kgm3, 1060.f) &&
        FMath::IsNearlyEqual(Profiles[5].HeatCapacity_JkgK, 3500.f) && Profiles[5].bIsFlammable);
    TestTrue(TEXT("Crystal properties"), FMath::IsNearlyEqual(Profiles[6].Density_kgm3, 2500.f) &&
        FMath::IsNearlyEqual(Profiles[6].HeatCapacity_JkgK, 700.f) && FMath::IsNearlyEqual(Profiles[6].DielectricStrength, 5.f));
    TestTrue(TEXT("Air is gas with specified properties"), Profiles[7].Phase == EMaterialPhase::Gas &&
        FMath::IsNearlyEqual(Profiles[7].Density_kgm3, 1.2f) && FMath::IsNearlyEqual(Profiles[7].HeatCapacity_JkgK, 1005.f));
    TestTrue(TEXT("Ice properties"), FMath::IsNearlyEqual(Profiles[8].MeltingPoint_K, 273.15f) &&
        FMath::IsNearlyEqual(Profiles[8].Brittleness, 0.05f));
    TestEqual(TEXT("Lava is liquid"), Profiles[9].Phase, EMaterialPhase::Liquid);
    TestFalse(TEXT("Charcoal is not flammable"), Profiles[10].bIsFlammable);
    TestTrue(TEXT("Glass properties"), FMath::IsNearlyEqual(Profiles[11].DielectricStrength, 10.f) &&
        FMath::IsNearlyEqual(Profiles[11].Brittleness, 0.05f));
    TestTrue(TEXT("Bone properties"), FMath::IsNearlyEqual(Profiles[12].Brittleness, 0.4f) && Profiles[12].bIsFlammable);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialDissipationTest, "Game.Materials.Dissipation", 
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialDissipationTest::RunTest(const FString&)
{
    UMaterialStateComponent* Component = NewObject<UMaterialStateComponent>();
    Component->Profile.ElectricalConductivity = 1.f;
    Component->ApplyHeat(1000.f - Component->Profile.Temperature_K);
    Component->UpdateThermal(60.f);
    TestTrue(TEXT("Heated material cools below 310K"), Component->Profile.Temperature_K < 310.f);
    TestTrue(TEXT("Temperature remains non-negative"), Component->Profile.Temperature_K >= 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialTransformTest, "Game.Materials.Transform",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialTransformTest::RunTest(const FString&)
{
    FMaterialProfile Wood = MakeWoodProfile();
    Wood.Temperature_K = 573.f;
    Wood.Phase = EMaterialPhase::Solid;
    TestFalse(TEXT("Wood has not transformed before five seconds"), ApplyMaterialTransform(Wood, 4.f));
    TestTrue(TEXT("Wood transforms after five seconds at temperature"), ApplyMaterialTransform(Wood, 1.f));
    TestEqual(TEXT("Wood becomes charcoal"), Wood.MaterialName, FName(TEXT("Charcoal")));
    TestTrue(TEXT("Charcoal density is reduced"), FMath::IsNearlyEqual(Wood.Density_kgm3, 180.f));
    TestFalse(TEXT("Charcoal is not flammable"), Wood.bIsFlammable);
    // F2b (LOG-17): прогресс per-body — холодное тело не наследует накопленное
    // время горячего (изоляция тел вместо процесс-глобального таймера).
    FMaterialProfile ColdWood = MakeWoodProfile();
    TestFalse(TEXT("cold body does not inherit hot body progress"), ApplyMaterialTransform(ColdWood, 10.f));
    TestEqual(TEXT("cold body stays wood"), ColdWood.MaterialName, FName(TEXT("Wood")));
    FMaterialProfile HotWood2 = MakeWoodProfile();
    HotWood2.Temperature_K = 573.f;
    TestFalse(TEXT("second hot body starts its own progress"), ApplyMaterialTransform(HotWood2, 4.f));
    TestTrue(TEXT("second hot body transforms on its own fifth second"), ApplyMaterialTransform(HotWood2, 1.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialThermalAccumulationTest, "Game.Materials.ThermalAccumulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialThermalAccumulationTest::RunTest(const FString&)
{
    UMaterialStateComponent* Component = NewObject<UMaterialStateComponent>();
    const float InitialTemperature = Component->Profile.Temperature_K;
    for (int32 Index = 0; Index < 5; ++Index)
        Component->ApplyHeat(100.f);
    TestTrue(TEXT("Five heat applications accumulate"), Component->Profile.Temperature_K > InitialTemperature + 499.f);
    return true;
}
#endif
