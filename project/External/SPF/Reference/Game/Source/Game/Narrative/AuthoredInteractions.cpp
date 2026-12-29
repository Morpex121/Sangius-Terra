#include "AuthoredInteractions.h"
#include <algorithm>

namespace Narrative {
const std::vector<AuthoredDialogue>& GetAuthoredDialogues() {
    static const std::vector<AuthoredDialogue> entries = {
        {"SCHOLAR", "I see the rune pattern but cannot decipher it."},
        {"WARRIOR", "That magic is beyond my comprehension."},
        {"MERCHANT", "Such artifacts are valuable but dangerous."}
    };
    return entries;
}
std::string GetFallbackDialogue(const std::string& character_id) {
    const auto& entries = GetAuthoredDialogues();
    const auto it = std::find_if(entries.begin(), entries.end(), [&](const AuthoredDialogue& entry) { return entry.character_id == character_id; });
    return it == entries.end() ? std::string{} : it->text;
}
}
