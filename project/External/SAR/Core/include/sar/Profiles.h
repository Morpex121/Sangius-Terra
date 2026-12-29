// Resource-specific profiles. Values are parameters of the standalone model;
// terralab_33ms mirrors historical TerraLab targets/caps (read-only reference).
#pragma once

#include "sar/Types.h"

#include <string>
#include <vector>

namespace sar {

std::vector<std::string> ProfileNames();
bool MakeProfile(const std::string& name, BudgetEnvelope& out);

} // namespace sar
