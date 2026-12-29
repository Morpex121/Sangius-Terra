// SPF-MATERIAL-FUNCTIONS-1: single deterministic property-function evaluator
// with a versioned JSON extension layer. Does not modify the canonical catalog.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace spf
{
struct FPropertyRequest
{
    std::string MaterialId;
    std::string FunctionId;
    std::string Property;
    std::string Unit;
    std::map<std::string, std::string> State;
};

struct FPropertyResult
{
    std::string Status; // OK | OUT_OF_RANGE | MISSING_STATE_VARIABLE | DATA_MISSING | INVALID_STATE
    std::string ErrorCode;
    std::string ErrorMessage;
    std::string FunctionId;
    std::string MaterialId;
    std::string Property;
    std::string Kind;
    std::string Unit;
    bool bHasValue = false;
    double Value = 0.0;
    bool bClamped = false;
    bool bOutOfRange = false;
    std::string InterpolationPolicy;
    std::string ExtrapolationPolicy;
    std::string Weighting;
    std::string Uncertainty;
    std::string ProvenanceSource;
    std::string SchemaVersion;
    std::string ExtensionVersion;
    std::vector<std::string> Warnings;
};

class PropertyExtension
{
public:
    PropertyExtension();
    ~PropertyExtension();
    PropertyExtension(const PropertyExtension&) = delete;
    PropertyExtension& operator=(const PropertyExtension&) = delete;
    PropertyExtension(PropertyExtension&&) noexcept;
    PropertyExtension& operator=(PropertyExtension&&) noexcept;

    bool Load(const std::string& Path, std::string& OutError);
    bool IsLoaded() const;
    const std::string& SchemaVersion() const;
    const std::string& ExtensionVersion() const;
    bool HasFunction(const std::string& FunctionId) const;
    std::vector<std::string> FunctionIds() const;

    bool Evaluate(const std::string& CatalogCsv, const FPropertyRequest& Request,
        FPropertyResult& Out, std::string& OutError) const;

    bool EvaluateImplicitConstant(const std::string& CatalogCsv, const std::string& MaterialId,
        const std::string& Property, const std::string& Unit,
        const std::map<std::string, std::string>& State,
        FPropertyResult& Out, std::string& OutError) const;

private:
    struct Impl;
    std::unique_ptr<Impl> Impl_;
};
} // namespace spf
