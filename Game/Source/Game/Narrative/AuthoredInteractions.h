#pragma once
#include <string>
#include <vector>

namespace Narrative {
struct AuthoredDialogue { std::string character_id; std::string text; };
const std::vector<AuthoredDialogue>& GetAuthoredDialogues();
std::string GetFallbackDialogue(const std::string& character_id);
}
