// LOG-44 addendum (owner VFX direction): each school maps to a semantic Niagara so a
// cast reads as its meaning, and the impact VFX size scales with resonance (sqrt).

#include "Misc/AutomationTest.h"
#include "RuneSchoolVfx.h"
#include "NiagaraSystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSchoolVfxSemanticTest,
    "Game.Runes.SchoolVfxSemantic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSchoolVfxSemanticTest::RunTest(const FString& Parameters)
{
    UNiagaraSystem* Fire = RuneSchoolVfx::LoadSchoolSystem(EElement::Fire);
    TestNotNull(TEXT("Fire maps to a semantic system"), Fire);
    TestTrue(TEXT("Fire reads as fire"), Fire && Fire->GetName().Contains(TEXT("Fire")));

    UNiagaraSystem* Ice = RuneSchoolVfx::LoadSchoolSystem(EElement::Ice);
    TestNotNull(TEXT("Ice maps to a semantic system"), Ice);

    UNiagaraSystem* Life = RuneSchoolVfx::LoadSchoolSystem(EElement::Life);
    TestTrue(TEXT("Life reads as healing"), Life && Life->GetName().Contains(TEXT("Healing")));

    UNiagaraSystem* Death = RuneSchoolVfx::LoadSchoolSystem(EElement::Death);
    TestTrue(TEXT("Death reads as soul"), Death && Death->GetName().Contains(TEXT("Soul")));

    UNiagaraSystem* Motion = RuneSchoolVfx::LoadSchoolSystem(EElement::Motion);
    TestTrue(TEXT("Motion reads as air"), Motion && Motion->GetName().Contains(TEXT("Air")));

    TestNull(TEXT("None has no semantic burst"), RuneSchoolVfx::LoadSchoolSystem(EElement::None));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSchoolVfxScaleTest,
    "Game.Runes.SchoolVfxResonanceScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSchoolVfxScaleTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("R10 is the baseline scale 1.0"), FMath::IsNearlyEqual(RuneSchoolVfx::ResonanceScale(10.f), 1.f, 0.001f));
    TestTrue(TEXT("VFX grows with resonance"), RuneSchoolVfx::ResonanceScale(100.f) > RuneSchoolVfx::ResonanceScale(10.f));
    TestTrue(TEXT("VFX keeps growing (no cap)"), RuneSchoolVfx::ResonanceScale(400.f) > RuneSchoolVfx::ResonanceScale(100.f));
    TestTrue(TEXT("diminishing sqrt growth"),
        (RuneSchoolVfx::ResonanceScale(100.f) - RuneSchoolVfx::ResonanceScale(10.f)) >
        (RuneSchoolVfx::ResonanceScale(400.f) - RuneSchoolVfx::ResonanceScale(100.f)) * 0.5f);
    return true;
}
