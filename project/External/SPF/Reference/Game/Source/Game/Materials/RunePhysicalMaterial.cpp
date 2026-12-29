#include "RunePhysicalMaterial.h"

URunePhysicalMaterial::URunePhysicalMaterial()
{
    // Default profile matches Stone
    Profile = MakeStoneProfile();
    // 0C: pure geometry x density mass. UPhysicalMaterial defaults to 0.75
    // (PhysicalMaterial.cpp:48), which distorts every body mass (2700 -> ~375 kg).
    RaiseMassToPower = 1.0f;
}
