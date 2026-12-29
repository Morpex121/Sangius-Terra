#pragma once

#include "CoreMinimal.h"
#include "RunePhysicsRoomSI.h"

namespace RuneRoomSourceMaterial
{
constexpr uint32 RegistryVersion = 1;
enum class EPhysical : uint16 { Wood = 1, Metal = 2, Stone = 3 };
struct FDeclaration
{
    EPhysical Physical = EPhysical::Stone;
    FRuneRoomMaterial Profile;
    uint32 FractureId = 0;
};
class FRegistry
{
public:
    bool Begin(const FString& Asset, EMaterialType Material, FString& Error);
    bool DeclareSection(uint8 Section, FString& Error);
    bool Resolve(uint8 Section, FDeclaration& Out) const;
    uint64 MappingHash() const;
    // Admission equality, not a cache digest: provenance, presence and full declaration.
    bool ExactlyMatches(const FRegistry& Other) const;
    uint16 PhysicalId(uint8 Section) const;
    const FString& SourceAsset() const { return AssetPath; }
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FRegistryBindingTestAccess;
#endif
    FString AssetPath;
    FDeclaration Declaration;
    bool Sections[256] = {};
    bool bValid = false;
};
}
