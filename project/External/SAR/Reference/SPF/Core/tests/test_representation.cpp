#include "spf/RepresentationMapping.h"

#include <iostream>
#include <string>

int main()
{
    const spf::FPrototypeReport Report = spf::RunRepresentationPrototypeScenarios();
    int Passed = 0;
    int Failed = 0;
    for (const spf::FPrototypeCheck& Check : Report.Checks)
    {
        std::cout << (Check.bPass ? "PASS " : "FAIL ") << Check.Name << " :: " << Check.Detail << "\n";
        if (Check.bPass) ++Passed; else ++Failed;
    }
    std::cout << "benchmark residency_us_per_tick=" << Report.BenchmarkResidencyUsPerTick
              << " dirty_us_per_call=" << Report.BenchmarkDirtyWorkUsPerCall
              << " peak_support=" << Report.PeakObservedSupportChunks << "\n";
    std::cout << (Failed == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return Failed == 0 ? 0 : 1;
}
