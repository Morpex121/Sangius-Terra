// MAT-R3: реакции и преобразования определяются типизированными способностями
// FMaterialProfile, а не строковым именем материала; тепло реакции добавляется
// ровно один раз через энтальпийную модель.

#include "MaterialProfile.h"
#include "MaterialTransform.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialReactionDataOxidationTest, "Game.Materials.ReactionData.OxidationUsesCapability",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialReactionDataOxidationTest::RunTest(const FString&)
{
    // Произвольное имя + способность к окислению -> окисление работает.
    FMaterialProfile Custom;
    Custom.MaterialName = TEXT("StarfallSteel");
    Custom.bCanOxidize = true;
    Custom.ElectricalConductivity = 1.f;

    // LOG-17/Arrhenius rebalance: прирост = k(T)*dt (Ea=0 -> дефолт окисления).
    const float Dt = ChemTuning::ReactionAnchorStepSeconds;
    const float Expected = ChemTuning::ArrheniusRate(ChemTuning::OxidationPreExponential_PerSecond,
        ChemTuning::OxidationActivationEnergy_Jmol, 700.f) * Dt;
    MaterialReactions::ApplyOxidation(Custom, 700.f, 0.5f, Dt);
    TestTrue(TEXT("custom material with capability oxidizes at Arrhenius rate"),
        FMath::IsNearlyEqual(Custom.OxidationLevel, Expected, 1e-5f));
    TestTrue(TEXT("oxidation lowers conductivity"), Custom.ElectricalConductivity < 1.f);

    // Ниже температурного порога и без порога энтропии способность не срабатывает.
    FMaterialProfile Cold = Custom;
    Cold.OxidationLevel = 0.f;
    MaterialReactions::ApplyOxidation(Cold, ChemTuning::MetalOxidationTemperatureK, 1.f, Dt);
    TestEqual(TEXT("strict temperature threshold kept"), Cold.OxidationLevel, 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialReactionDataIronNameTest, "Game.Materials.ReactionData.IronNameAloneDoesNotOxidize",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialReactionDataIronNameTest::RunTest(const FString&)
{
    // Имя "Iron" без способности не должно ни окисляться, ни ржаветь.
    FMaterialProfile FakeIron;
    FakeIron.MaterialName = TEXT("Iron");
    FakeIron.Temperature_K = 700.f;

    MaterialReactions::ApplyOxidation(FakeIron, 700.f, 1.f, ChemTuning::ReactionAnchorStepSeconds);
    TestEqual(TEXT("iron name without capability does not oxidize"), FakeIron.OxidationLevel, 0.f);
    TestFalse(TEXT("iron name without capability does not rust"),
        ApplyMaterialTransform(FakeIron, 1.f, 0.9f));
    TestEqual(TEXT("material stays iron"), FakeIron.MaterialName, FName(TEXT("Iron")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialReactionDataContactHeatTest, "Game.Materials.ReactionData.ContactHeatAddsEnergyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialReactionDataContactHeatTest::RunTest(const FString&)
{
    // LOG-17/Arrhenius rebalance: событие реакции наступает, когда интеграл
    // progress += k(T)*dt достигает 1; тепло добавляется РОВНО один раз на
    // потреблённую массу события. Проверка сильнее старого пина +25K/вызов:
    // половина шага не даёт тепла, два половинных = одно событие, масса масштабирует
    // энергию линейно, сохранение энергии через обратную энтальпию сохранено.
    FMaterialProfile Wood = MakeWoodProfile();
    FMaterialProfile Air = MakeAirProfile();
    Wood.Temperature_K = 500.f;

    const float Rate = ChemTuning::ArrheniusRate(ChemTuning::CombustionPreExponential_PerSecond,
        ChemTuning::PyrolysisActivationEnergy_Jmol, 500.f);
    TestTrue(TEXT("combustion rate positive above ignition anchor"), Rate > 0.f);
    const float EventDt = 1.f / Rate; // dt ровно одного события при 500 K
    const float H0 = Wood.EnthalpyJPerKgAtTemperature(500.f);
    const float H1 = Wood.EnthalpyJPerKgAtTemperature(500.f + ChemTuning::WoodBurnTemperatureDelta);

    // Половина шага интеграции: прогресс накоплен, события и тепла НЕТ.
    TestFalse(TEXT("half step accumulates progress without a reaction event"),
        MaterialReactions::ApplyContactReaction(Wood, Air, 500.f, 1.f, 1.f, 1.f, EventDt * 0.5f));
    TestTrue(TEXT("no energy added before the event"),
        FMath::IsNearlyEqual(Wood.InternalEnergy_J, 0.f, 1e-3f));
    TestTrue(TEXT("temperature unchanged before the event"),
        FMath::IsNearlyEqual(Wood.Temperature_K, 500.f, 0.01f));

    // Вторая половина завершает ровно ОДНО событие: одна порция тепла.
    TestTrue(TEXT("second half step completes exactly one event"),
        MaterialReactions::ApplyContactReaction(Wood, Air, 500.f, 1.f, 1.f, 1.f, EventDt * 0.5f));
    TestTrue(TEXT("temperature raised by exactly one delta"),
        FMath::IsNearlyEqual(Wood.Temperature_K, 500.f + ChemTuning::WoodBurnTemperatureDelta, 0.01f));
    TestTrue(TEXT("energy added exactly once per consumed mass"),
        FMath::IsNearlyEqual(Wood.InternalEnergy_J, H1, 1.f));
    TestTrue(TEXT("energy delta equals enthalpy difference"),
        FMath::IsNearlyEqual(Wood.InternalEnergy_J - H0, H1 - H0, 1.f));

    // Согласованность Temperature/Phase/InternalEnergy через обратную функцию
    // (сохранение энергии — assert сохранён).
    float OutTemperature = 0.f;
    EMaterialPhase OutPhase = EMaterialPhase::Solid;
    Wood.GetStateFromEnthalpy(Wood.InternalEnergy_J, OutTemperature, OutPhase);
    TestTrue(TEXT("temperature consistent with internal energy"),
        FMath::IsNearlyEqual(OutTemperature, Wood.Temperature_K, 0.01f));
    TestEqual(TEXT("phase consistent with internal energy"), OutPhase, Wood.Phase);

    // Полное событие добавляет ещё одну порцию, а не удваивает предыдущую.
    TestTrue(TEXT("full step reacts again"),
        MaterialReactions::ApplyContactReaction(Wood, Air, Wood.Temperature_K, 1.f, 1.f, 1.f, EventDt));
    TestTrue(TEXT("second event adds one more delta"),
        FMath::IsNearlyEqual(Wood.Temperature_K, 500.f + 2.f * ChemTuning::WoodBurnTemperatureDelta, 0.01f));
    TestTrue(TEXT("second energy is not doubled"),
        FMath::IsNearlyEqual(Wood.InternalEnergy_J, Wood.EnthalpyJPerKgAtTemperature(Wood.Temperature_K), 1.f));

    // Масса: энергия события пропорциональна потреблённой массе (ровно один раз).
    FMaterialProfile HeavyWood = MakeWoodProfile();
    FMaterialProfile HeavyAir = MakeAirProfile();
    HeavyWood.Temperature_K = 500.f;
    TestTrue(TEXT("heavy wood reacts"),
        MaterialReactions::ApplyContactReaction(HeavyWood, HeavyAir, 500.f, 1.f, 2.f, 2.f, EventDt));
    TestTrue(TEXT("double mass releases double energy exactly once"),
        FMath::IsNearlyEqual(HeavyWood.InternalEnergy_J, 2.f * H1, 2.f));
    TestTrue(TEXT("heavy wood temperature still one delta"),
        FMath::IsNearlyEqual(HeavyWood.Temperature_K, 500.f + ChemTuning::WoodBurnTemperatureDelta, 0.01f));
    return true;
}
#endif
