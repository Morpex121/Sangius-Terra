#pragma once

#include <string>

namespace sar {

std::string RunScenarioE();
std::string RunScenarioI();
std::string RunScenarioJ();
std::string RunBenchmark();
std::string AnalyzeTraceJson(const std::string& path);

} // namespace sar
