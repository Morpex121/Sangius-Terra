#include "Central/TerraR3.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraR3Fresh, "Game.Central.R3Fresh", EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FTerraR3Fresh::RunTest(const FString&)
{
    auto P=MakeWaterProfile();
    P.Temperature_K=293.f;
    TestFalse(TEXT("invalid mass"),TerraR3::PrepareBasin(P,0.f));
    TestFalse(TEXT("nonfinite mass"),TerraR3::PrepareBasin(P,std::numeric_limits<float>::quiet_NaN()));
    P.MeltingPoint_K+=1.f;
    TestFalse(TEXT("wrong phase contract"),TerraR3::PrepareBasin(P,1.f));
    for (float Kg : {0.5f,1.f,2.f})
    {
        for (float K : {260.f,293.f,400.f})
        {
            P=MakeWaterProfile();
            P.Temperature_K=K;
            TestTrue(TEXT("fresh"),TerraR3::PrepareBasin(P,Kg));
            const double H=K<273 ? 2217.*K : 2217.*273+350016+4217.*FMath::Min(100.f,K-273.f)+(K>373 ? 2350080.+2067.*(K-373.) : 0.);
            TestTrue(TEXT("SI enthalpy"),FMath::Abs(P.InternalEnergy_J-H*Kg)<=1.);
            TestTrue(TEXT("phase"),P.Phase==(K<273 ? EMaterialPhase::Solid : K>373 ? EMaterialPhase::Gas : EMaterialPhase::Liquid));
            TestTrue(TEXT("fraction"),P.SolidFraction==(K<273 ? 1.f : 0.f));
            const float E=P.InternalEnergy_J;
            TestTrue(TEXT("idempotent"),TerraR3::PrepareBasin(P,Kg) && E==P.InternalEnergy_J);
            AddInfo(FString::Printf(TEXT("R3_FRESH kg=%g K=%g H=%.10g phase=%d solid=%g"),Kg,K,E,int32(P.Phase),P.SolidFraction));
        }
    }
    return true;
}
#endif
