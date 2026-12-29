// SPF-MATTER-SEPARATION-BACKEND-BOUNDARY-1 optional Shewchuk predicates.c probe.
// Verifies orient3d exact-sign classification against independent exact oracle provided by harness;
// does NOT claim exact intersection construction/caps/volume transfer.
#include <cfenv>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

extern "C" {
void exactinit();
double orient3d(double* pa, double* pb, double* pc, double* pd);
double orient3dfast(double* pa, double* pb, double* pc, double* pd);
}

static const char* SignStr(double V)
{
    if (V > 0) return "POS";
    if (V < 0) return "NEG";
    return "ZERO";
}

int main()
{
    exactinit();
    bool bFastMathMacro = false;
#ifdef __FAST_MATH__
    bFastMathMacro = true;
#endif
    bool bFastFmaMacro = false;
#ifdef __FP_FAST_FMA
    bFastFmaMacro = true;
#endif
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        if (Line.empty()) continue;
        std::istringstream S(Line);
        std::string Kw, Id;
        if (!(S >> Kw >> Id)) continue;
        if (Kw == "ENV")
        {
            std::fenv_t Env;
            std::fegetenv(&Env);
            std::cout << "{\"id\":\"ENV\",\"probe\":\"SHEWCHUK_PREDICATES_C\",\"ieee754\":"
                      << (std::numeric_limits<double>::is_iec559 ? "true" : "false")
                      << ",\"double_digits\":" << std::numeric_limits<double>::digits
                      << ",\"fast_math_macro\":" << (bFastMathMacro ? "true" : "false")
                      << ",\"fp_fast_fma_macro\":" << (bFastFmaMacro ? "true" : "false")
                      << ",\"fma_available_at_compile\":"
#ifdef FP_FAST_FMA
                      << "true"
#else
                      << "false"
#endif
                      << ",\"rounding_mode\":" << std::fegetround()
                      << ",\"exactinit_called\":true}\n";
            std::cout.flush();
            continue;
        }
        double A[3], B[3], C[3], D[3];
        if (!(S >> A[0] >> A[1] >> A[2] >> B[0] >> B[1] >> B[2] >> C[0] >> C[1] >> C[2] >> D[0] >> D[1] >> D[2]))
        {
            std::cout << "{\"id\":\"" << Id << "\",\"status\":\"BAD_CASE\"}\n";
            continue;
        }
        double R = orient3d(A, B, C, D);
        double F = orient3dfast(A, B, C, D);
        std::cout << "{\"id\":\"" << Id << "\",\"orient3d\":" << std::setprecision(17) << R
                  << ",\"orient3d_sign\":\"" << SignStr(R) << "\",\"orient3dfast\":" << F
                  << ",\"orient3dfast_sign\":\"" << SignStr(F) << "\"}\n";
        std::cout.flush();
    }
    return 0;
}
