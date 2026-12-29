// Explicit test consumer. Never exchange STL objects or allocations with Unreal.
#include <spf/PublicApi.h>
#include <spf/MaterialCsv.h>
#include <cmath>
#include <cstring>

extern "C" __declspec(dllexport) int CentralCopperV1(
    const char* catalog, const char* id, double* densityKgM3) noexcept {
    if (!catalog || !id || !densityKgM3) return 1;
    if (std::strcmp(id, "Copper")) return 2;
    try {
        spf::MaterialRecord row;
        std::string error;
        if (!spf::LoadMaterialById(catalog, id, row, error) || row.Id != id) return 3;
        if (!std::isfinite(row.Density) || row.Density <= 0) return 4;
        *densityKgM3 = row.Density;
        return 0;
    } catch (...) {
        return 5;
    }
}

