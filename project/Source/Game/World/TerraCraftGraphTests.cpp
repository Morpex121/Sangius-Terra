#include "Misc/AutomationTest.h"
#include "World/TerraCraftGraph.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCraftGraphTest,"Game.World.TerraCraftGraph",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraCraftGraphTest::RunTest(const FString&)
{
    using namespace TerraCraft;
    double Shift=6.;
    TestTrue(TEXT("frozen yard"),StationInterval(Shift,0.,1.)==0. && Shift==6.);
    TestTrue(TEXT("slow yard leaves trip in world time"),StationInterval(Shift,.5,1.5)==1.5 && Shift==3.);
    TestTrue(TEXT("fast hand work"),StationInterval(Shift,2.,8.)==6. && Shift==0.);
    const auto& Plan=Yard();
    if(!TestTrue(TEXT("two stages"),Plan.Network.Processes.size()==2)) return false;
    TestTrue(TEXT("screen before pack"),Plan.Network.Processes.front().Id=="screen" && Plan.OutputKgS==.25);
    FRecipe R;
    TestTrue(TEXT("co-product balance"),Compile({{"sort","ore",2.,{{"stone",.75},{"metal",.25}}}},
        "ore","metal",R) && R.OutputKgS==.5);
    TestFalse(TEXT("cycle"),Compile({{"a","y",1.,{{"x",1.}}},{"b","x",1.,{{"y",1.}}},
        {"c","ore",1.,{{"metal",1.}}}},"ore","metal",R));
    TestFalse(TEXT("undeclared feed"),Compile({{"a","unknown",1.,{{"metal",1.}}}},"ore","metal",R));
    TestFalse(TEXT("duplicate id"),Compile({{"a","ore",1.,{{"x",1.}}},
        {"a","x",1.,{{"metal",1.}}}},"ore","metal",R));
    TestFalse(TEXT("mass gain"),Compile({{"a","ore",1.,{{"metal",1.1}}}},"ore","metal",R));
    TestTrue(TEXT("failure keeps existing recipe"),R.OutputKgS==.5 && R.Network.Processes.size()==1);
    return true;
}
#endif
