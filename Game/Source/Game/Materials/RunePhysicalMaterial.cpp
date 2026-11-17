#include "RunePhysicalMaterial.h"

URunePhysicalMaterial::URunePhysicalMaterial()
{
    // Default profile matches Stone
    Profile = MakeStoneProfile();
}
