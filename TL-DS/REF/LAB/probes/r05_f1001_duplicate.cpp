// POST-OPUS HAIKU · PROBES/r05_f1001_duplicate.cpp
// F-10-01: refused duplicate add_object() must not change canonical()/digest() or create regions.
// Independent oracle: Python re-derives the expected canonical string before/after the refusal.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <conv> -I <s11_src> PROBES/r05_f1001_duplicate.cpp -o r05
#include "world_remote.hpp"
#include <cstdio>
#include <string>
int main() {
    w7::WorldRegions wr(778);
    w7::WorldObject o; o.id = 42; o.region = 10; o.qty = 1;
    const bool first = wr.add_object(o);
    const std::string d1 = wr.canonical();
    const w7::u64 h1 = wr.digest();
    const size_t n1 = wr.regions().size();
    std::string why;
    o.region = 11;
    const bool second = wr.add_object(o, &why);
    const std::string d2 = wr.canonical();
    const w7::u64 h2 = wr.digest();
    const size_t n2 = wr.regions().size();
    std::printf("F1001 first=%d second=%d why=%s objects=%d regions_before=%zu regions_after=%zu canonical_changed=%d digest_before=%016llx digest_after=%016llx digest_changed=%d\n",
                (int)first, (int)second, why.c_str(), wr.object_count(), n1, n2,
                (int)(d1 != d2), (unsigned long long)h1, (unsigned long long)h2, (int)(h1 != h2));
    std::printf("CANON_BEFORE %s\n", d1.c_str());
    std::printf("CANON_AFTER %s\n", d2.c_str());
    std::printf("F1001 verdict=%s\n",
                (first && !second && why == "DUPLICATE_OBJECT" && n1 == n2 && d1 == d2 && h1 == h2)
                    ? "GREEN" : "DEFECT_REPRODUCED");
    return 0;
}
