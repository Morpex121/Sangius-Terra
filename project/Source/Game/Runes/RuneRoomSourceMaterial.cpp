#include "RuneRoomSourceMaterial.h"

namespace RuneRoomSourceMaterial
{
bool FRegistry::Begin(const FString& Asset, EMaterialType Material, FString& Error)
{
    bValid = false;
    AssetPath = Asset;
    FMemory::Memzero(Sections);
    if (Asset.IsEmpty() || Asset.Len() > 1024 ||
        (Material != EMaterialType::Wood && Material != EMaterialType::Metal && Material != EMaterialType::Stone))
    { Error = TEXT("explicit solid asset/material declaration required"); return false; }
    Declaration.Physical = Material == EMaterialType::Wood ? EPhysical::Wood :
        Material == EMaterialType::Metal ? EPhysical::Metal : EPhysical::Stone;
    Declaration.Profile = FRuneRoomMaterial::For(Material);
    Declaration.FractureId = uint32(Declaration.Physical);
    bValid = Declaration.Profile.Valid();
    if (!bValid) { Error = TEXT("invalid declared physical profile"); }
    return bValid;
}
bool FRegistry::DeclareSection(uint8 Section, FString& Error)
{
    if (!bValid) { Error = TEXT("registry has no declaration"); return false; }
    Sections[Section] = true;
    return true;
}
bool FRegistry::Resolve(uint8 Section, FDeclaration& Out) const
{
    if (!bValid || !Sections[Section]) { return false; }
    Out = Declaration;
    return true;
}
bool FRegistry::ExactlyMatches(const FRegistry& Other) const
{
    const auto ValidProfile = [](const FRuneRoomMaterial& P)
    {
        return P.Valid() && FMath::IsFinite(P.Density) && FMath::IsFinite(P.SpecificHeat) &&
            FMath::IsFinite(P.Conductivity) && FMath::IsFinite(P.Friction) &&
            FMath::IsFinite(P.Restitution) && FMath::IsFinite(P.FractureJ);
    };
    // Begin owns declaration validity. Do not impose new physical ranges here.
    if (!bValid || !Other.bValid || !AssetPath.Equals(Other.AssetPath, ESearchCase::CaseSensitive) ||
        !ValidProfile(Declaration.Profile) || !ValidProfile(Other.Declaration.Profile) ||
        Declaration.Physical != Other.Declaration.Physical || Declaration.FractureId != Other.Declaration.FractureId)
    { return false; }
    const auto& A = Declaration.Profile;
    const auto& B = Other.Declaration.Profile;
    if (A.Density != B.Density || A.SpecificHeat != B.SpecificHeat ||
        A.Conductivity != B.Conductivity || A.Friction != B.Friction ||
        A.Restitution != B.Restitution || A.FractureJ != B.FractureJ)
    { return false; }
    for (int32 I = 0; I < 256; ++I)
    { if (Sections[I] != Other.Sections[I]) { return false; } }
    return true;
}
uint16 FRegistry::PhysicalId(uint8 Section) const
{ return bValid && Sections[Section] ? uint16(Declaration.Physical) : 0; }
uint64 FRegistry::MappingHash() const
{
    uint64 H = 1469598103934665603ull;
    H = (H ^ RegistryVersion) * 1099511628211ull;
    for (int32 I = 0; I < 256; ++I)
    { H = (H ^ uint64(PhysicalId(uint8(I)))) * 1099511628211ull; }
    return H;
}
}
