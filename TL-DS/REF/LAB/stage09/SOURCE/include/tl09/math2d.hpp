// tl09/math2d.hpp — minimal 2D math for the standalone 09_CHARACTER harness.
// SI units everywhere (m, kg, s, rad, N, N*s, J, kg*m^2).
// No UE headers. This is a synthetic harness, not gameplay code.
#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace tl09
{
    constexpr double kG0 = 9.81; // repository PhysicalUnits::StandardGravity (m/s^2)
    constexpr double kPi = 3.14159265358979323846;

    struct V2
    {
        double x = 0.0;
        double y = 0.0;
        V2() = default;
        V2(double X, double Y) : x(X), y(Y) {}
    };
    inline V2 operator+(V2 a, V2 b) { return V2(a.x + b.x, a.y + b.y); }
    inline V2 operator-(V2 a, V2 b) { return V2(a.x - b.x, a.y - b.y); }
    inline V2 operator*(V2 a, double s) { return V2(a.x * s, a.y * s); }
    inline V2 operator*(double s, V2 a) { return V2(a.x * s, a.y * s); }
    inline V2 operator-(V2 a) { return V2(-a.x, -a.y); }
    inline V2& operator+=(V2& a, V2 b) { a.x += b.x; a.y += b.y; return a; }
    inline V2& operator-=(V2& a, V2 b) { a.x -= b.x; a.y -= b.y; return a; }
    inline double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
    inline double cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }
    inline double crossSV(double a, V2 b) { return a * b.y; } // scalar x vector z-component helper (unused)
    inline double norm2(V2 a) { return dot(a, a); }
    inline double norm(V2 a) { return std::sqrt(norm2(a)); }
    inline V2 perp(V2 a) { return V2(-a.y, a.x); }
    inline V2 normalized(V2 a)
    {
        const double n = norm(a);
        if (!std::isfinite(n) || n <= 1e-300) return V2(0.0, 0.0);
        return a * (1.0 / n);
    }
    inline bool finite(double v) { return std::isfinite(v) != 0; }
    inline bool finite(V2 v) { return finite(v.x) && finite(v.y); }
    inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
    inline V2 clampNorm(V2 v, double maxLen)
    {
        const double n = norm(v);
        if (!finite(n) || maxLen <= 0.0) return V2(0.0, 0.0);
        return n > maxLen ? v * (maxLen / n) : v;
    }
    inline double wrapAngle(double a)
    {
        while (a > kPi) a -= 2.0 * kPi;
        while (a < -kPi) a += 2.0 * kPi;
        return a;
    }
}
