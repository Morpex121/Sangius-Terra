// harness.cpp — 09_CHARACTER standalone comparison harness.
// Runs synthetic scenarios across three contact/grip models:
//   A) si   — rigid bodies, sequential impulses
//   B) xpbd — rigid-body XPBD (substeps, compliance, positional friction)
//   C) lcp  — impulse constraints, assembled boxed LCP + PGS, complementarity residual
// Emits JSON to stdout for the independent Python oracle (TESTS/oracle.py).
// This is a synthetic CPU harness, NOT Unreal Engine gameplay.
#include "tl09/grip.hpp"
#include "tl09/lcp.hpp"
#include "tl09/si.hpp"
#include "tl09/xpbd.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace tl09;

// ------------------------- tiny JSON emitter -------------------------
struct Obj
{
    std::string buf;
    bool first = true;
    void sep()
    {
        if (!first) buf += ",";
        first = false;
        buf += "\"";
        return;
    }
    void key(const char* k)
    {
        if (!first) buf += ",";
        first = false;
        buf += "\"";
        buf += k;
        buf += "\":";
    }
    void kv(const char* k, double v)
    {
        key(k);
        char tmp[64];
        std::snprintf(tmp, sizeof(tmp), "%.17g", v);
        buf += tmp;
    }
    void kv(const char* k, int v)
    {
        key(k);
        buf += std::to_string(v);
    }
    void kv(const char* k, bool v)
    {
        key(k);
        buf += v ? "true" : "false";
    }
    void kv(const char* k, const char* v)
    {
        key(k);
        buf += "\"";
        buf += v;
        buf += "\"";
    }
    void kraw(const char* k, const std::string& json)
    {
        key(k);
        buf += json;
    }
};

static std::string num(double v)
{
    char tmp[64];
    std::snprintf(tmp, sizeof(tmp), "%.17g", v);
    return tmp;
}
static std::string numArr(const std::vector<double>& xs)
{
    std::string s = "[";
    for (size_t i = 0; i < xs.size(); ++i)
    {
        if (i) s += ",";
        s += num(xs[i]);
    }
    s += "]";
    return s;
}

// ------------------------- model setup helpers -------------------------
struct BodyInit
{
    double mass = 1.0;
    double radius = 0.1;
    V2 pos;
    V2 vel;
    double angle = 0.0;
    double omega = 0.0;
    bool staticBody = false;
};

static double inertiaDisc(double m, double r) { return 0.5 * m * r * r; }

static void addBodySi(SiWorld& w, const BodyInit& b)
{
    SiBody o;
    o.mass = b.staticBody ? 0.0 : b.mass;
    o.invMass = b.staticBody ? 0.0 : 1.0 / b.mass;
    o.inertia = b.staticBody ? 0.0 : inertiaDisc(b.mass, b.radius);
    o.invInertia = b.staticBody ? 0.0 : 1.0 / o.inertia;
    if (b.staticBody)
    {
        o.mass = 0.0;
        o.inertia = 0.0;
    }
    o.radius = b.radius;
    o.pos = b.pos;
    o.vel = b.vel;
    o.angle = b.angle;
    o.omega = b.omega;
    w.bodies.push_back(o);
}
static void addBodyX(XpbdWorld& w, const BodyInit& b)
{
    XBody o;
    o.mass = b.staticBody ? 0.0 : b.mass;
    o.invMass = b.staticBody ? 0.0 : 1.0 / b.mass;
    o.inertia = b.staticBody ? 0.0 : inertiaDisc(b.mass, b.radius);
    o.invInertia = b.staticBody ? 0.0 : 1.0 / o.inertia;
    o.radius = b.radius;
    o.pos = b.pos;
    o.prevPos = b.pos;
    o.vel = b.vel;
    o.angle = b.angle;
    o.prevAngle = b.angle;
    o.omega = b.omega;
    w.bodies.push_back(o);
}
static void addBodyL(LcpWorld& w, const BodyInit& b)
{
    LcpBody o;
    o.mass = b.staticBody ? 0.0 : b.mass;
    o.invMass = b.staticBody ? 0.0 : 1.0 / b.mass;
    o.inertia = b.staticBody ? 0.0 : inertiaDisc(b.mass, b.radius);
    o.invInertia = b.staticBody ? 0.0 : 1.0 / o.inertia;
    o.radius = b.radius;
    o.pos = b.pos;
    o.vel = b.vel;
    o.angle = b.angle;
    o.omega = b.omega;
    w.bodies.push_back(o);
}

// ------------------------- 1D collision -------------------------
struct CollisionOut
{
    double v1 = 0.0, v2 = 0.0;
    double momentumResidual = 0.0;
    double keBefore = 0.0, keAfter = 0.0;
    double impulse = 0.0;
    bool finite = true;
};

static CollisionOut runCollisionSi(double m1, double m2, double v1, double v2, double e, double dt, int steps)
{
    SiWorld w;
    w.gravityY = 0.0;
    w.restitutionDefault = e;
    w.muDefault = 0.0;
    w.settings.iterations = 60;
    w.settings.beta = 0.4;
    w.settings.slop = 1e-6;
    addBodySi(w, BodyInit{m1, 0.5, V2(0.0, 0.0), V2(v1, 0.0)});
    addBodySi(w, BodyInit{m2, 0.5, V2(2.0, 0.0), V2(v2, 0.0)});
    CollisionOut o;
    o.keBefore = w.totalKineticEnergyJ();
    for (int i = 0; i < steps; ++i)
    {
        if (!w.step(dt)) { o.finite = false; break; }
    }
    o.v1 = w.bodies[0].vel.x;
    o.v2 = w.bodies[1].vel.x;
    o.momentumResidual = (m1 * o.v1 + m2 * o.v2) - (m1 * v1 + m2 * v2);
    o.keAfter = w.totalKineticEnergyJ();
    o.impulse = m1 * (v1 - o.v1);
    return o;
}

static CollisionOut runCollisionLcp(double m1, double m2, double v1, double v2, double e, double dt, int steps)
{
    LcpWorld w;
    w.gravityY = 0.0;
    w.restitutionDefault = e;
    w.muDefault = 0.0;
    w.settings.iterations = 300;
    w.settings.beta = 0.3;
    w.settings.slop = 1e-6;
    addBodyL(w, BodyInit{m1, 0.5, V2(0.0, 0.0), V2(v1, 0.0)});
    addBodyL(w, BodyInit{m2, 0.5, V2(2.0, 0.0), V2(v2, 0.0)});
    CollisionOut o;
    o.keBefore = w.totalKineticEnergyJ();
    for (int i = 0; i < steps; ++i)
    {
        if (!w.step(dt)) { o.finite = false; break; }
    }
    o.v1 = w.bodies[0].vel.x;
    o.v2 = w.bodies[1].vel.x;
    o.momentumResidual = (m1 * o.v1 + m2 * o.v2) - (m1 * v1 + m2 * v2);
    o.keAfter = w.totalKineticEnergyJ();
    o.impulse = m1 * (v1 - o.v1);
    return o;
}

static CollisionOut runCollisionXpbd(double m1, double m2, double v1, double v2, double e, double dt, int steps)
{
    XpbdWorld w;
    w.gravityY = 0.0;
    w.restitutionDefault = e;
    w.muDefault = 0.0;
    w.settings.substeps = 8;
    w.settings.iterations = 2;
    addBodyX(w, BodyInit{m1, 0.5, V2(0.0, 0.0), V2(v1, 0.0)});
    addBodyX(w, BodyInit{m2, 0.5, V2(2.0, 0.0), V2(v2, 0.0)});
    CollisionOut o;
    o.keBefore = w.totalKineticEnergyJ();
    for (int i = 0; i < steps; ++i)
    {
        if (!w.step(dt)) { o.finite = false; break; }
    }
    o.v1 = w.bodies[0].vel.x;
    o.v2 = w.bodies[1].vel.x;
    o.momentumResidual = (m1 * o.v1 + m2 * o.v2) - (m1 * v1 + m2 * v2);
    o.keAfter = w.totalKineticEnergyJ();
    o.impulse = m1 * (v1 - o.v1);
    return o;
}

static std::string collisionJson(const CollisionOut& o)
{
    Obj ob;
    ob.kv("v1", o.v1);
    ob.kv("v2", o.v2);
    ob.kv("J", o.impulse);
    ob.kv("momentum_residual", o.momentumResidual);
    ob.kv("ke_before", o.keBefore);
    ob.kv("ke_after", o.keAfter);
    ob.kv("finite", o.finite);
    return "{" + ob.buf + "}";
}

// ------------------------- slope / friction -------------------------
struct SlopeOut
{
    double s = 0.0;     // displacement along downhill tangent
    double v = 0.0;     // speed along downhill tangent
    double maxPen = 0.0;
    bool finite = true;
};

static SlopeOut runSlope(const char* model, double thetaRad, double mu, double dt, double T, double g)
{
    const V2 n(std::sin(thetaRad), std::cos(thetaRad));
    const V2 t(std::cos(thetaRad), -std::sin(thetaRad));
    const double r = 0.1;
    const double m = 2.0;
    const V2 start = n * r;
    const int steps = (int)std::llround(T / dt);
    SlopeOut o;
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.gravityY = -g;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.iterations = 60;
        addBodySi(w, BodyInit{m, r, start, V2(0.0, 0.0)});
        SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = n;
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        const V2 d = w.bodies[0].pos - start;
        o.s = dot(d, t);
        o.v = dot(w.bodies[0].vel, t);
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.gravityY = -g;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.iterations = 300;
        addBodyL(w, BodyInit{m, r, start, V2(0.0, 0.0)});
        LcpPlane pl; pl.point = V2(0.0, 0.0); pl.normal = n;
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        const V2 d = w.bodies[0].pos - start;
        o.s = dot(d, t);
        o.v = dot(w.bodies[0].vel, t);
    }
    else
    {
        XpbdWorld w;
        w.gravityY = -g;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        w.settings.velocityFriction = false; // positional friction only in XPBD model
        addBodyX(w, BodyInit{m, r, start, V2(0.0, 0.0)});
        XPlane pl; pl.point = V2(0.0, 0.0); pl.normal = n;
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        const V2 d = w.bodies[0].pos - start;
        o.s = dot(d, t);
        o.v = dot(w.bodies[0].vel, t);
    }
    return o;
}

// ------------------------- friction spin (sliding disc) -------------------------
struct SpinOut
{
    double vx = 0.0, omega = 0.0, y = 0.0;
    double maxPen = 0.0;
    bool finite = true;
};

static SpinOut runSpin(const char* model, double dt, double T, double mu, double v0, double r, double m)
{
    const int steps = (int)std::llround(T / dt);
    SpinOut o;
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.iterations = 80;
        addBodySi(w, BodyInit{m, r, V2(0.0, r), V2(v0, 0.0)});
        SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        o.vx = w.bodies[0].vel.x;
        o.omega = w.bodies[0].omega;
        o.y = w.bodies[0].pos.y;
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.iterations = 300;
        addBodyL(w, BodyInit{m, r, V2(0.0, r), V2(v0, 0.0)});
        LcpPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        o.vx = w.bodies[0].vel.x;
        o.omega = w.bodies[0].omega;
        o.y = w.bodies[0].pos.y;
    }
    else
    {
        XpbdWorld w;
        w.muDefault = mu;
        w.restitutionDefault = 0.0;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        w.settings.velocityFriction = false;
        addBodyX(w, BodyInit{m, r, V2(0.0, r), V2(v0, 0.0)});
        XPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxPen = std::max(o.maxPen, w.lastStats.maxPenetrationM);
        }
        o.vx = w.bodies[0].vel.x;
        o.omega = w.bodies[0].omega;
        o.y = w.bodies[0].pos.y;
    }
    return o;
}

// ------------------------- bounce sequence -------------------------
struct BounceOut
{
    std::vector<double> apexTime;
    std::vector<double> apexHeight; // center height above ground
    bool finite = true;
};

static BounceOut runBounce(const char* model, double e, double y0, double r, double m, double dt, double T, double g)
{
    const int steps = (int)std::llround(T / dt);
    BounceOut o;
    std::vector<double> ys;
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.gravityY = -g;
        w.muDefault = 0.0;
        w.restitutionDefault = e;
        w.settings.iterations = 40;
        addBodySi(w, BodyInit{m, r, V2(0.0, y0), V2(0.0, 0.0)});
        SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } ys.push_back(w.bodies[0].pos.y); }
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.gravityY = -g;
        w.muDefault = 0.0;
        w.restitutionDefault = e;
        w.settings.iterations = 200;
        addBodyL(w, BodyInit{m, r, V2(0.0, y0), V2(0.0, 0.0)});
        LcpPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } ys.push_back(w.bodies[0].pos.y); }
    }
    else
    {
        XpbdWorld w;
        w.gravityY = -g;
        w.muDefault = 0.0;
        w.restitutionDefault = e;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        addBodyX(w, BodyInit{m, r, V2(0.0, y0), V2(0.0, 0.0)});
        XPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
        w.planes.push_back(pl);
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } ys.push_back(w.bodies[0].pos.y); }
    }
    // detect local maxima strictly after the first contact (y <= r + 0.01)
    bool landed = false;
    for (size_t i = 1; i + 1 < ys.size(); ++i)
    {
        if (ys[i] <= r + 0.01) landed = true;
        if (landed && ys[i] > ys[i - 1] && ys[i] >= ys[i + 1])
        {
            o.apexTime.push_back((double)(i + 1) * dt);
            o.apexHeight.push_back(ys[i]);
        }
    }
    return o;
}

// ------------------------- joint limit -------------------------
struct LimitOut
{
    double maxAngle = 0.0;
    double finalOmega = 0.0;
    double finalAngle = 0.0;
    double keBefore = 0.0, keAfter = 0.0;
    bool finite = true;
};

static LimitOut runLimit(const char* model, double dt, double T, double omega0, double lim)
{
    const int steps = (int)std::llround(T / dt);
    LimitOut o;
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        addBodySi(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodySi(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, omega0});
        SiAngleLimit al; al.a = 0; al.b = 1; al.minAngle = -lim; al.maxAngle = lim; al.beta = 0.3;
        w.limits.push_back(al);
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxAngle = std::max(o.maxAngle, std::abs(w.bodies[1].angle));
        }
        o.finalOmega = w.bodies[1].omega;
        o.finalAngle = w.bodies[1].angle;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        addBodyL(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodyL(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, omega0});
        LcpAngleLimit al; al.a = 0; al.b = 1; al.minAngle = -lim; al.maxAngle = lim; al.beta = 0.3;
        w.limits.push_back(al);
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxAngle = std::max(o.maxAngle, std::abs(w.bodies[1].angle));
        }
        o.finalOmega = w.bodies[1].omega;
        o.finalAngle = w.bodies[1].angle;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else
    {
        XpbdWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        addBodyX(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodyX(w, BodyInit{1.0, 0.1, V2(0.0, 0.0), V2(0.0, 0.0), 0.0, omega0});
        XAngleLimit al; al.a = 0; al.b = 1; al.minAngle = -lim; al.maxAngle = lim; al.compliance = 0.0;
        w.limits.push_back(al);
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.maxAngle = std::max(o.maxAngle, std::abs(w.bodies[1].angle));
        }
        o.finalOmega = w.bodies[1].omega;
        o.finalAngle = w.bodies[1].angle;
        o.keAfter = w.totalKineticEnergyJ();
    }
    return o;
}

// ------------------------- grip hold / clamp / recoil -------------------------
struct GripOut
{
    double tensionN = 0.0;
    double finalVy = 0.0;
    double finalY = 0.0;
    double clampRatio = 0.0;
    bool clamped = false;
    double momentumResidual = 0.0;
    double keBefore = 0.0, keAfter = 0.0;
    bool finite = true;
};

static GripOut runGripHold(const char* model, double mObj, double dt, double T, double maxForceN)
{
    const int steps = (int)std::llround(T / dt);
    GripOut o;
    // anchor body 0 static at (0,1.0), body 1 = object at (0,0.0) with radius 0.1, rest length 1.0
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.gravityY = -kG0;
        w.muDefault = 0.0;
        addBodySi(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodySi(w, BodyInit{mObj, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        SiDistanceJoint j;
        j.a = 0; j.b = 1; j.localAnchorA = V2(0.0, 0.0); j.localAnchorB = V2(0.0, 0.0);
        j.restLength = 1.0; j.stiffnessNPerM = 1.0e7; j.dampingNsPerM = 5.0e4;
        j.maxForceN = maxForceN; j.bilateral = true;
        w.joints.push_back(j);
        o.keBefore = w.totalKineticEnergyJ();
        double tensionSum = 0.0; int tensionCount = 0;
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            if (i >= steps - 10)
            {
                tensionSum += std::fabs(w.lastStats.jointImpulseNs) / dt;
                tensionCount++;
            }
            o.clamped = o.clamped || w.lastStats.clamped;
            o.clampRatio = std::max(o.clampRatio, w.lastStats.jointMaxForceRatio);
        }
        o.tensionN = tensionCount ? tensionSum / tensionCount : 0.0;
        o.finalVy = w.bodies[1].vel.y;
        o.finalY = w.bodies[1].pos.y;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.gravityY = -kG0;
        w.muDefault = 0.0;
        addBodyL(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodyL(w, BodyInit{mObj, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        LcpDistanceJoint j;
        j.a = 0; j.b = 1; j.anchorA = V2(0.0, 0.0); j.anchorB = V2(0.0, 0.0);
        j.restLength = 1.0; j.maxForceN = maxForceN; j.beta = 0.3; j.bilateral = true;
        w.joints.push_back(j);
        o.keBefore = w.totalKineticEnergyJ();
        double tSum = 0.0; int tCnt = 0;
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.clamped = o.clamped || w.lastStats.clamped;
            o.clampRatio = std::max(o.clampRatio, w.lastStats.jointMaxForceRatio);
            if (i >= steps - 10) { tSum += w.lastStats.jointImpulseNs / dt; tCnt++; }
        }
        o.tensionN = tCnt ? tSum / tCnt : 0.0;
        o.finalVy = w.bodies[1].vel.y;
        o.finalY = w.bodies[1].pos.y;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else
    {
        XpbdWorld w;
        w.gravityY = -kG0;
        w.muDefault = 0.0;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        addBodyX(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
        addBodyX(w, BodyInit{mObj, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        XDistanceConstraint c;
        c.a = 0; c.b = 1; c.offsetA = V2(0.0, 0.0); c.offsetB = V2(0.0, 0.0);
        c.restLength = 1.0; c.compliance = 1.0e-7; c.maxForceN = maxForceN; c.bilateral = true;
        w.constraints.push_back(c);
        o.keBefore = w.totalKineticEnergyJ();
        double tSum = 0.0; int tCnt = 0;
        for (int i = 0; i < steps; ++i)
        {
            if (!w.step(dt)) { o.finite = false; break; }
            o.clamped = o.clamped || w.lastStats.clamped;
            o.clampRatio = std::max(o.clampRatio, w.lastStats.jointMaxForceRatio);
            if (i >= steps - 10) { tSum += w.lastStats.jointImpulseNs / dt; tCnt++; }
        }
        o.tensionN = tCnt ? tSum / tCnt : 0.0;
        o.finalVy = w.bodies[1].vel.y;
        o.finalY = w.bodies[1].pos.y;
        o.keAfter = w.totalKineticEnergyJ();
    }
    return o;
}

// recoil (secondary impulse) test: two free bodies linked by grip, impulse applied to object
struct RecoilOut
{
    double momentumBefore = 0.0, momentumAfter = 0.0;
    double playerVx = 0.0, objectVx = 0.0;
    double keBefore = 0.0, keAfter = 0.0;
    bool finite = true;
};

static RecoilOut runRecoil(const char* model, double mPlayer, double mObject, double impulse, double dt, double T)
{
    const int steps = (int)std::llround(T / dt);
    RecoilOut o;
    if (std::string(model) == "si")
    {
        SiWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        addBodySi(w, BodyInit{mPlayer, 0.3, V2(-1.0, 0.0), V2(0.0, 0.0)});
        addBodySi(w, BodyInit{mObject, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        SiDistanceJoint j;
        j.a = 0; j.b = 1; j.localAnchorA = V2(0.0, 0.0); j.localAnchorB = V2(0.0, 0.0);
        j.restLength = 1.0; j.stiffnessNPerM = 1.0e7; j.dampingNsPerM = 5.0e4;
        j.maxForceN = 1.0e12; j.bilateral = true;
        w.joints.push_back(j);
        w.applyImpulseAtPoint(1, V2(impulse, 0.0), V2(0.0, 0.0));
        o.momentumBefore = w.totalMomentumX();
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } }
        o.momentumAfter = w.totalMomentumX();
        o.playerVx = w.bodies[0].vel.x;
        o.objectVx = w.bodies[1].vel.x;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else if (std::string(model) == "lcp")
    {
        LcpWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        addBodyL(w, BodyInit{mPlayer, 0.3, V2(-1.0, 0.0), V2(0.0, 0.0)});
        addBodyL(w, BodyInit{mObject, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        LcpDistanceJoint j;
        j.a = 0; j.b = 1; j.anchorA = V2(0.0, 0.0); j.anchorB = V2(0.0, 0.0);
        j.restLength = 1.0; j.maxForceN = 1.0e12; j.beta = 0.3; j.bilateral = true;
        w.joints.push_back(j);
        w.applyImpulseAtPoint(1, V2(impulse, 0.0), V2(0.0, 0.0));
        o.momentumBefore = w.totalMomentumX();
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } }
        o.momentumAfter = w.totalMomentumX();
        o.playerVx = w.bodies[0].vel.x;
        o.objectVx = w.bodies[1].vel.x;
        o.keAfter = w.totalKineticEnergyJ();
    }
    else
    {
        XpbdWorld w;
        w.gravityY = 0.0;
        w.muDefault = 0.0;
        w.settings.substeps = 8;
        w.settings.iterations = 2;
        addBodyX(w, BodyInit{mPlayer, 0.3, V2(-1.0, 0.0), V2(0.0, 0.0)});
        addBodyX(w, BodyInit{mObject, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
        XDistanceConstraint c;
        c.a = 0; c.b = 1; c.offsetA = V2(0.0, 0.0); c.offsetB = V2(0.0, 0.0);
        c.restLength = 1.0; c.compliance = 1.0e-8; c.maxForceN = 1.0e12; c.bilateral = true;
        w.constraints.push_back(c);
        w.applyImpulseAtPoint(1, V2(impulse, 0.0), V2(0.0, 0.0));
        o.momentumBefore = w.totalMomentumX();
        o.keBefore = w.totalKineticEnergyJ();
        for (int i = 0; i < steps; ++i) { if (!w.step(dt)) { o.finite = false; break; } }
        o.momentumAfter = w.totalMomentumX();
        o.playerVx = w.bodies[0].vel.x;
        o.objectVx = w.bodies[1].vel.x;
        o.keAfter = w.totalKineticEnergyJ();
    }
    return o;
}

int main(int argc, char** argv)
{
    const std::string which = (argc > 1) ? argv[1] : "all";
    Obj root;
    if (which == "all" || which == "collision")
    {
        // 1) F11 fixture: m1=2, m2=1, v1=5, v2=-3, e=0.8
        const double dt = 1.0 / 240.0;
        const int steps = 120;
        Obj cases;
        {
            Obj o;
            o.kraw("si", collisionJson(runCollisionSi(2.0, 1.0, 5.0, -3.0, 0.8, dt, steps)));
            o.kraw("lcp", collisionJson(runCollisionLcp(2.0, 1.0, 5.0, -3.0, 0.8, dt, steps)));
            o.kraw("xpbd", collisionJson(runCollisionXpbd(2.0, 1.0, 5.0, -3.0, 0.8, dt, steps)));
            cases.kraw("fixture_F11_e0.8", "{" + o.buf + "}");
        }
        // 2) mass ratio x restitution matrix (si + lcp)
        {
            Obj matrix;
            const double ratios[] = {1.0, 10.0, 1000.0, 1000000.0};
            const double es[] = {0.0, 0.5, 0.8, 1.0};
            for (double ratio : ratios)
            {
                for (double e : es)
                {
                    char name[96];
                    std::snprintf(name, sizeof(name), "ratio_%g_e_%g", ratio, e);
                    Obj o;
                    o.kraw("si", collisionJson(runCollisionSi(ratio, 1.0, 5.0, -3.0, e, dt, steps)));
                    o.kraw("lcp", collisionJson(runCollisionLcp(ratio, 1.0, 5.0, -3.0, e, dt, steps)));
                    matrix.kraw(name, "{" + o.buf + "}");
                }
            }
            cases.kraw("mass_ratio_matrix", "{" + matrix.buf + "}");
        }
        root.kraw("collision", "{" + cases.buf + "}");
    }
    if (which == "all" || which == "friction")
    {
        Obj f;
        {
            // sliding on 30 deg incline, mu=0.2
            Obj o;
            const double dt = 1.0 / 480.0;
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                SlopeOut s = runSlope(model, 30.0 * kPi / 180.0, 0.2, dt, 0.5, kG0);
                Obj r;
                r.kv("s", s.s); r.kv("v", s.v); r.kv("max_pen", s.maxPen); r.kv("finite", s.finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            f.kraw("incline_30deg_mu0.2", "{" + o.buf + "}");
        }
        {
            // static on 20 deg incline, mu=0.5 (tan20=0.364 < 0.5)
            Obj o;
            const double dt = 1.0 / 480.0;
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                SlopeOut s = runSlope(model, 20.0 * kPi / 180.0, 0.5, dt, 0.5, kG0);
                Obj r;
                r.kv("s", s.s); r.kv("v", s.v); r.kv("max_pen", s.maxPen); r.kv("finite", s.finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            f.kraw("incline_20deg_mu0.5_static", "{" + o.buf + "}");
        }
        {
            // sliding disc with friction-induced spin, t=0.2 s
            Obj o;
            const double dt = 1.0 / 480.0;
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                SpinOut s = runSpin(model, dt, 0.2, 0.5, 5.0, 0.1, 2.0);
                Obj r;
                r.kv("vx", s.vx); r.kv("omega", s.omega); r.kv("y", s.y); r.kv("max_pen", s.maxPen); r.kv("finite", s.finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            f.kraw("sliding_disc_spin_t0.2", "{" + o.buf + "}");
        }
        root.kraw("friction", "{" + f.buf + "}");
    }
    if (which == "all" || which == "bounce")
    {
        Obj o;
        const double dt = 1.0 / 480.0;
        for (const char* model : {"si", "lcp", "xpbd"})
        {
            BounceOut b = runBounce(model, 0.5, 1.0, 0.1, 1.0, dt, 2.0, kG0);
            Obj r;
            r.kraw("apex_time", numArr(b.apexTime));
            r.kraw("apex_height", numArr(b.apexHeight));
            r.kv("finite", b.finite);
            o.kraw(model, "{" + r.buf + "}");
        }
        root.kraw("bounce_e0.5", "{" + o.buf + "}");
    }
    if (which == "all" || which == "grip")
    {
        Obj g;
        {
            Obj o;
            std::vector<double> strains = {0.0, 0.01, 0.05, 0.1, 0.2, 0.3, 0.4, 0.5};
            std::vector<double> forces;
            for (double s : strains) forces.push_back(gripForceN(s));
            o.kraw("strains", numArr(strains));
            o.kraw("forces", numArr(forces));
            o.kv("F_analytic_0.1", gripForceN(0.1));
            o.kv("F_max_0.5", gripForceN(0.5));
            // inverse at the reference point
            const double f01 = gripForceN(0.1);
            o.kv("inv_at_F0.1", gripStrain(f01));
            o.kv("inv_at_Fmax", gripStrain(gripForceN(0.5)));
            o.kv("inv_at_0.5Fmax", gripStrain(0.5 * gripForceN(0.5)));
            o.kv("reject_above_max", gripStrain(gripForceN(0.5) * (1.0 + 1e-9)));
            o.kv("reject_negative_force", gripStrain(-1.0));
            o.kv("reject_negative_strain", gripForceN(-1.0));
            o.kv("reject_strain_above_range", gripForceN(0.5000001));
            o.kv("reject_nan_strain", gripForceN(std::nan("")));
            o.kv("reject_inf_strain", gripForceN(std::numeric_limits<double>::infinity()));
            g.kraw("constitutive", "{" + o.buf + "}");
        }
        {
            // layered PK1 and energy at uniaxial F(1.1) and shear gamma=0.1
            GripLayer layers[3];
            defaultGripLayers(layers);
            const double stretch = 1.1, lateral = 1.0 / std::sqrt(stretch);
            const double F1[3][3] = {{stretch, 0, 0}, {0, lateral, 0}, {0, 0, lateral}};
            GripEval ev1;
            evaluateLayered(layers, 3, F1, ev1);
            const double F2[3][3] = {{1.0, 0.1, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
            GripEval ev2;
            evaluateLayered(layers, 3, F2, ev2);
            Obj o;
            o.kv("uniaxial_det", ev1.detF);
            o.kv("uniaxial_energy", ev1.energyDensityJPerM3);
            o.kv("uniaxial_P00", ev1.pk1[0][0]);
            o.kv("uniaxial_P11", ev1.pk1[1][1]);
            o.kv("uniaxial_P22", ev1.pk1[2][2]);
            o.kv("uniaxial_I4", ev1.fiberI4);
            o.kv("shear_det", ev2.detF);
            o.kv("shear_energy", ev2.energyDensityJPerM3);
            o.kv("shear_P01", ev2.pk1[0][1]);
            o.kv("shear_P10", ev2.pk1[1][0]);
            o.kv("shear_P00", ev2.pk1[0][0]);
            o.kv("shear_P11", ev2.pk1[1][1]);
            g.kraw("layered_state", "{" + o.buf + "}");
        }
        {
            // hold: 40 kg and 20000 kg at Fmax = gripForceN(0.5)
            Obj o;
            const double Fmax = gripForceN(0.5);
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                GripOut a = runGripHold(model, 40.0, 1.0 / 240.0, 2.0, Fmax);
                Obj ra;
                ra.kv("tension_N", a.tensionN); ra.kv("final_vy", a.finalVy); ra.kv("final_y", a.finalY);
                ra.kv("clamp_ratio", a.clampRatio); ra.kv("clamped", a.clamped); ra.kv("finite", a.finite);
                o.kraw((std::string("hold40_") + model).c_str(), "{" + ra.buf + "}");
                GripOut b = runGripHold(model, 20000.0, 1.0 / 240.0, 1.0, Fmax);
                Obj rb;
                rb.kv("tension_N", b.tensionN); rb.kv("final_vy", b.finalVy); rb.kv("final_y", b.finalY);
                rb.kv("clamp_ratio", b.clampRatio); rb.kv("clamped", b.clamped); rb.kv("finite", b.finite);
                o.kraw((std::string("hold20000_") + model).c_str(), "{" + rb.buf + "}");
            }
            g.kraw("hold_and_clamp", "{" + o.buf + "}");
        }
        {
            Obj o;
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                RecoilOut r = runRecoil(model, 80.0, 40.0, 50.0, 1.0 / 240.0, 0.5);
                Obj rr;
                rr.kv("momentum_before", r.momentumBefore);
                rr.kv("momentum_after", r.momentumAfter);
                rr.kv("player_vx", r.playerVx);
                rr.kv("object_vx", r.objectVx);
                rr.kv("ke_before", r.keBefore);
                rr.kv("ke_after", r.keAfter);
                rr.kv("finite", r.finite);
                o.kraw(model, "{" + rr.buf + "}");
            }
            g.kraw("recoil_secondary_impulse", "{" + o.buf + "}");
        }
        root.kraw("grip", "{" + g.buf + "}");
    }
    if (which == "all" || which == "limit")
    {
        Obj o;
        const double dt = 1.0 / 480.0;
        for (const char* model : {"si", "lcp", "xpbd"})
        {
            LimitOut l = runLimit(model, dt, 1.0, 3.0, 0.5);
            Obj r;
            r.kv("max_angle", l.maxAngle);
            r.kv("final_angle", l.finalAngle);
            r.kv("final_omega", l.finalOmega);
            r.kv("ke_before", l.keBefore);
            r.kv("ke_after", l.keAfter);
            r.kv("finite", l.finite);
            o.kraw(model, "{" + r.buf + "}");
        }
        root.kraw("joint_limit", "{" + o.buf + "}");
    }
    if (which == "all" || which == "stack")
    {
        Obj o;
        const double dt = 1.0 / 240.0;
        const int steps = 480;
        for (const char* model : {"si", "lcp", "xpbd"})
        {
            double maxPen = 0.0;
            double keEnd = 0.0, keMax = 0.0;
            double maxSpeed = 0.0;
            bool finite = true;
            int bodiesN = 4;
            if (std::string(model) == "si")
            {
                SiWorld w;
                w.gravityY = -kG0;
                w.muDefault = 0.5;
                w.restitutionDefault = 0.0;
                w.settings.iterations = 60;
                addBodySi(w, BodyInit{1.0, 0.2, V2(0.0, 0.2), V2(0.0, 0.0)});
                addBodySi(w, BodyInit{1.0, 0.2, V2(0.01, 0.6), V2(0.0, 0.0)});
                addBodySi(w, BodyInit{1.0, 0.2, V2(-0.008, 1.0), V2(0.0, 0.0)});
                addBodySi(w, BodyInit{1.0, 0.2, V2(0.005, 1.4), V2(0.0, 0.0)});
                SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
                w.planes.push_back(pl);
                for (int i = 0; i < steps; ++i)
                {
                    if (!w.step(dt)) { finite = false; break; }
                    maxPen = std::max(maxPen, w.lastStats.maxPenetrationM);
                    keMax = std::max(keMax, w.lastStats.keAfterJ);
                    for (auto& b : w.bodies) maxSpeed = std::max(maxSpeed, norm(b.vel));
                }
                keEnd = w.totalKineticEnergyJ();
            }
            else if (std::string(model) == "lcp")
            {
                LcpWorld w;
                w.gravityY = -kG0;
                w.muDefault = 0.5;
                w.restitutionDefault = 0.0;
                w.settings.iterations = 400;
                addBodyL(w, BodyInit{1.0, 0.2, V2(0.0, 0.2), V2(0.0, 0.0)});
                addBodyL(w, BodyInit{1.0, 0.2, V2(0.01, 0.6), V2(0.0, 0.0)});
                addBodyL(w, BodyInit{1.0, 0.2, V2(-0.008, 1.0), V2(0.0, 0.0)});
                addBodyL(w, BodyInit{1.0, 0.2, V2(0.005, 1.4), V2(0.0, 0.0)});
                LcpPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
                w.planes.push_back(pl);
                for (int i = 0; i < steps; ++i)
                {
                    if (!w.step(dt)) { finite = false; break; }
                    maxPen = std::max(maxPen, w.lastStats.maxPenetrationM);
                    keMax = std::max(keMax, w.lastStats.keAfterJ);
                    for (auto& b : w.bodies) maxSpeed = std::max(maxSpeed, norm(b.vel));
                }
                keEnd = w.totalKineticEnergyJ();
            }
            else
            {
                XpbdWorld w;
                w.gravityY = -kG0;
                w.muDefault = 0.5;
                w.restitutionDefault = 0.0;
                w.settings.substeps = 8;
                w.settings.iterations = 2;
                w.settings.velocityFriction = false;
                addBodyX(w, BodyInit{1.0, 0.2, V2(0.0, 0.2), V2(0.0, 0.0)});
                addBodyX(w, BodyInit{1.0, 0.2, V2(0.01, 0.6), V2(0.0, 0.0)});
                addBodyX(w, BodyInit{1.0, 0.2, V2(-0.008, 1.0), V2(0.0, 0.0)});
                addBodyX(w, BodyInit{1.0, 0.2, V2(0.005, 1.4), V2(0.0, 0.0)});
                XPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
                w.planes.push_back(pl);
                for (int i = 0; i < steps; ++i)
                {
                    if (!w.step(dt)) { finite = false; break; }
                    maxPen = std::max(maxPen, w.lastStats.maxPenetrationM);
                    keMax = std::max(keMax, w.lastStats.keAfterJ);
                    for (auto& b : w.bodies) maxSpeed = std::max(maxSpeed, norm(b.vel));
                }
                keEnd = w.totalKineticEnergyJ();
            }
            Obj r;
            r.kv("max_penetration", maxPen);
            r.kv("ke_end", keEnd);
            r.kv("ke_max", keMax);
            r.kv("max_speed", maxSpeed);
            r.kv("bodies", bodiesN);
            r.kv("finite", finite);
            o.kraw(model, "{" + r.buf + "}");
        }
        root.kraw("stack4", "{" + o.buf + "}");
    }
    if (which == "all" || which == "variable_dt")
    {
        // collision outcome must be dt-independent (velocity-level solve)
        Obj o;
        auto runWithPattern = [](const char* model, int pattern, double seed) -> CollisionOut
        {
            // build dt sequence for 0.5 s total
            uint64_t st = (uint64_t)seed;
            auto nextRand = [&]() { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st; };
            std::vector<double> dts;
            double acc = 0.0;
            int k = 0;
            while (acc < 0.5 - 1e-12)
            {
                double d;
                if (pattern == 0) d = 1.0 / 240.0;
                else if (pattern == 1) d = (k % 2 == 0) ? (1.0 / 480.0) : (1.0 / 120.0);
                else
                {
                    const double u = (double)(nextRand() & 0xFFFFFF) / (double)0x1000000;
                    d = (1.0 / 480.0) + u * (1.0 / 60.0 - 1.0 / 480.0);
                }
                if (acc + d > 0.5) d = 0.5 - acc;
                if (d <= 0.0) break;
                dts.push_back(d);
                acc += d;
                ++k;
            }
            CollisionOut out;
            if (std::string(model) == "si")
            {
                SiWorld w; w.gravityY = 0.0; w.restitutionDefault = 0.8; w.muDefault = 0.0; w.settings.iterations = 60;
                addBodySi(w, BodyInit{2.0, 0.5, V2(0.0, 0.0), V2(5.0, 0.0)});
                addBodySi(w, BodyInit{1.0, 0.5, V2(2.0, 0.0), V2(-3.0, 0.0)});
                out.keBefore = w.totalKineticEnergyJ();
                for (double d : dts) { if (!w.step(d)) { out.finite = false; break; } }
                out.v1 = w.bodies[0].vel.x; out.v2 = w.bodies[1].vel.x;
                out.momentumResidual = (2.0 * out.v1 + 1.0 * out.v2) - (2.0 * 5.0 + 1.0 * -3.0);
                out.keAfter = w.totalKineticEnergyJ();
                out.impulse = 2.0 * (5.0 - out.v1);
            }
            else if (std::string(model) == "lcp")
            {
                LcpWorld w; w.gravityY = 0.0; w.restitutionDefault = 0.8; w.muDefault = 0.0; w.settings.iterations = 300;
                addBodyL(w, BodyInit{2.0, 0.5, V2(0.0, 0.0), V2(5.0, 0.0)});
                addBodyL(w, BodyInit{1.0, 0.5, V2(2.0, 0.0), V2(-3.0, 0.0)});
                out.keBefore = w.totalKineticEnergyJ();
                for (double d : dts) { if (!w.step(d)) { out.finite = false; break; } }
                out.v1 = w.bodies[0].vel.x; out.v2 = w.bodies[1].vel.x;
                out.momentumResidual = (2.0 * out.v1 + 1.0 * out.v2) - (2.0 * 5.0 + 1.0 * -3.0);
                out.keAfter = w.totalKineticEnergyJ();
                out.impulse = 2.0 * (5.0 - out.v1);
            }
            else
            {
                XpbdWorld w; w.gravityY = 0.0; w.restitutionDefault = 0.8; w.muDefault = 0.0;
                w.settings.substeps = 8; w.settings.iterations = 2;
                addBodyX(w, BodyInit{2.0, 0.5, V2(0.0, 0.0), V2(5.0, 0.0)});
                addBodyX(w, BodyInit{1.0, 0.5, V2(2.0, 0.0), V2(-3.0, 0.0)});
                out.keBefore = w.totalKineticEnergyJ();
                for (double d : dts) { if (!w.step(d)) { out.finite = false; break; } }
                out.v1 = w.bodies[0].vel.x; out.v2 = w.bodies[1].vel.x;
                out.momentumResidual = (2.0 * out.v1 + 1.0 * out.v2) - (2.0 * 5.0 + 1.0 * -3.0);
                out.keAfter = w.totalKineticEnergyJ();
                out.impulse = 2.0 * (5.0 - out.v1);
            }
            return out;
        };
        for (const char* model : {"si", "lcp", "xpbd"})
        {
            Obj r;
            for (int pattern = 0; pattern < 3; ++pattern)
            {
                CollisionOut c = runWithPattern(model, pattern, 20261231.0 + pattern);
                const char* pn = (pattern == 0) ? "constant_1_240" : (pattern == 1 ? "alternating_1_480_1_120" : "seeded_jitter");
                Obj cr;
                cr.kv("v1", c.v1); cr.kv("v2", c.v2); cr.kv("J", c.impulse);
                cr.kv("momentum_residual", c.momentumResidual);
                cr.kv("ke_before", c.keBefore); cr.kv("ke_after", c.keAfter);
                cr.kv("finite", c.finite);
                r.kraw(pn, "{" + cr.buf + "}");
            }
            o.kraw(model, "{" + r.buf + "}");
        }
        root.kraw("variable_dt", "{" + o.buf + "}");
    }
    if (which == "all" || which == "edge")
    {
        Obj e;
        // invalid dt / invalid state -> fail closed, state unchanged
        {
            SiWorld w; w.gravityY = -kG0; w.muDefault = 0.3;
            addBodySi(w, BodyInit{1.0, 0.1, V2(0.0, 0.5), V2(0.0, 0.0)});
            SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
            w.planes.push_back(pl);
            const V2 pos0 = w.bodies[0].pos;
            bool r1 = w.step(0.0);
            bool r2 = w.step(-0.01);
            bool r3 = w.step(std::nan(""));
            bool r4 = w.step(std::numeric_limits<double>::infinity());
            const bool unchanged = (w.bodies[0].pos.x == pos0.x && w.bodies[0].pos.y == pos0.y);
            bool r5 = w.step(1.0 / 240.0);
            // NaN injection
            w.bodies[0].pos.y = std::nan("");
            bool r6 = w.step(1.0 / 240.0);
            Obj o;
            o.kv("si_dt_zero_rejected", r1 == false);
            o.kv("si_dt_negative_rejected", r2 == false);
            o.kv("si_dt_nan_rejected", r3 == false);
            o.kv("si_dt_inf_rejected", r4 == false);
            o.kv("si_state_unchanged_after_reject", unchanged);
            o.kv("si_valid_step_ok", r5 == true);
            o.kv("si_nan_state_rejected", r6 == false);
            e.kraw("si_invalid", "{" + o.buf + "}");
        }
        {
            // negative mass / restitution>1 / negative mu rejected
            SiWorld w;
            SiBody b; b.mass = -1.0; b.invMass = -1.0; b.inertia = 1.0; b.invInertia = 1.0; b.radius = 0.1;
            w.bodies.push_back(b);
            bool negMass = w.step(1.0 / 240.0);
            SiWorld w2;
            addBodySi(w2, BodyInit{1.0, 0.1, V2(0.0, 1.0), V2(0.0, 0.0)});
            w2.restitutionDefault = 1.5;
            bool badRest = w2.step(1.0 / 240.0);
            SiWorld w3;
            addBodySi(w3, BodyInit{1.0, 0.1, V2(0.0, 1.0), V2(0.0, 0.0)});
            w3.muDefault = -0.1;
            bool badMu = w3.step(1.0 / 240.0);
            Obj o;
            o.kv("negative_mass_rejected", negMass == false);
            o.kv("restitution_gt_one_rejected", badRest == false);
            o.kv("negative_mu_rejected", badMu == false);
            e.kraw("si_bad_params", "{" + o.buf + "}");
        }
        {
            // huge mass and deep penetration remain finite
            SiWorld w;
            w.gravityY = -kG0;
            w.muDefault = 0.5;
            addBodySi(w, BodyInit{1.0e300, 0.1, V2(0.0, -1000.0), V2(0.0, 0.0)});
            SiPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
            w.planes.push_back(pl);
            bool ok = true;
            for (int i = 0; i < 5; ++i) ok = ok && w.step(1.0 / 60.0);
            Obj o;
            o.kv("huge_mass_deep_pen_finite", ok && w.stateFinite());
            o.kv("huge_mass_y_finite", tl09::finite(w.bodies[0].pos.y));
            // zero mass body is treated as static, must not produce NaN
            SiWorld w0;
            addBodySi(w0, BodyInit{1.0, 0.1, V2(0.0, 1.0), V2(0.0, 0.0)});
            SiBody z; z.mass = 0.0; z.invMass = 0.0; z.inertia = 0.0; z.invInertia = 0.0; z.radius = 0.1; z.pos = V2(1.0, 1.0);
            w0.bodies.push_back(z);
            bool okz = w0.step(1.0 / 240.0);
            o.kv("zero_mass_static_ok", okz && w0.stateFinite());
            // invalid impulse application
            o.kv("apply_impulse_bad_index_rejected", w.applyImpulseAtPoint(99, V2(1.0, 0.0), V2(0.0, 0.0)) == false);
            o.kv("apply_impulse_nan_rejected", w.applyImpulseAtPoint(0, V2(std::nan(""), 0.0), V2(0.0, 0.0)) == false);
            e.kraw("si_extremes", "{" + o.buf + "}");
        }
        {
            // XPBD and LCP fail-closed checks
            XpbdWorld wx;
            wx.gravityY = -kG0;
            addBodyX(wx, BodyInit{1.0, 0.1, V2(0.0, 0.5), V2(0.0, 0.0)});
            XPlane pl; pl.point = V2(0.0, 0.0); pl.normal = V2(0.0, 1.0);
            wx.planes.push_back(pl);
            const bool xReject = (wx.step(std::nan("")) == false) && (wx.step(-1.0) == false) && (wx.step(0.0) == false);
            const bool xOk = wx.step(1.0 / 240.0);
            LcpWorld wl;
            wl.gravityY = -kG0;
            addBodyL(wl, BodyInit{1.0, 0.1, V2(0.0, 0.5), V2(0.0, 0.0)});
            LcpPlane pl2; pl2.point = V2(0.0, 0.0); pl2.normal = V2(0.0, 1.0);
            wl.planes.push_back(pl2);
            const bool lReject = (wl.step(std::numeric_limits<double>::infinity()) == false) && (wl.step(0.0) == false);
            const bool lOk = wl.step(1.0 / 240.0);
            Obj o;
            o.kv("xpbd_invalid_rejected", xReject);
            o.kv("xpbd_valid_ok", xOk);
            o.kv("lcp_invalid_rejected", lReject);
            o.kv("lcp_valid_ok", lOk);
            e.kraw("xpbd_lcp_invalid", "{" + o.buf + "}");
        }
        root.kraw("edge_cases", "{" + e.buf + "}");
    }

    if (which == "all" || which == "arena")
    {
        // 09_CHARACTER arena scenarios.  Synthetic arithmetic only: these are
        // NOT Unreal Engine gameplay and NOT a UE acceptance test.
        Obj A;

        // (1) MOVE WITH LOAD: combined mass M = m0 + m_load, a' = a0*m0/M,
        //     jump velocity v' = v0*m0/M, COM shift = d*m_load/M, torque arm^2/I.
        {
            Obj o;
            const double m0 = 80.0, mLoad = 40.0, M = m0 + mLoad;
            const double a0 = 6.0, v0 = 5.2, d = 0.35;
            o.kv("m0", m0); o.kv("m_load", mLoad); o.kv("M_total", M);
            o.kv("a_prime_analytic", a0 * m0 / M);
            o.kv("v_jump_prime_analytic", v0 * m0 / M);
            o.kv("com_shift_analytic", d * mLoad / M);
            // measured through the models: apply the same impulse J to the pair
            // linked by a rigid joint and read the common velocity.
            const double J = 50.0;
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                double vCommon = 0.0, finite = 1.0;
                if (std::string(model) == "si")
                {
                    SiWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodySi(w, BodyInit{m0, 0.3, V2(-0.5, 0.0), V2(0.0, 0.0)});
                    addBodySi(w, BodyInit{mLoad, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    SiDistanceJoint j; j.a = 0; j.b = 1; j.restLength = 0.5;
                    j.stiffnessNPerM = 1.0e8; j.dampingNsPerM = 5.0e5; j.maxForceN = 1e12; j.bilateral = true;
                    w.joints.push_back(j);
                    w.applyImpulseAtPoint(0, V2(J, 0.0), V2(-0.5, 0.0));
                    for (int i = 0; i < 240; ++i) if (!w.step(1.0 / 240.0)) { finite = 0.0; break; }
                    vCommon = w.bodies[1].vel.x;
                    finite = finite * (w.stateFinite() ? 1.0 : 0.0);
                }
                else if (std::string(model) == "lcp")
                {
                    LcpWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodyL(w, BodyInit{m0, 0.3, V2(-0.5, 0.0), V2(0.0, 0.0)});
                    addBodyL(w, BodyInit{mLoad, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    LcpDistanceJoint j; j.a = 0; j.b = 1; j.restLength = 0.5; j.maxForceN = 1e12; j.bilateral = true;
                    w.joints.push_back(j);
                    w.applyImpulseAtPoint(0, V2(J, 0.0), V2(-0.5, 0.0));
                    for (int i = 0; i < 240; ++i) if (!w.step(1.0 / 240.0)) { finite = 0.0; break; }
                    vCommon = w.bodies[1].vel.x;
                    finite = finite * (w.stateFinite() ? 1.0 : 0.0);
                }
                else
                {
                    XpbdWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    w.settings.substeps = 8; w.settings.iterations = 4;
                    addBodyX(w, BodyInit{m0, 0.3, V2(-0.5, 0.0), V2(0.0, 0.0)});
                    addBodyX(w, BodyInit{mLoad, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    XDistanceConstraint c; c.a = 0; c.b = 1; c.restLength = 0.5;
                    c.compliance = 1.0e-9; c.maxForceN = 1e12; c.bilateral = true;
                    w.constraints.push_back(c);
                    w.applyImpulseAtPoint(0, V2(J, 0.0), V2(-0.5, 0.0));
                    for (int i = 0; i < 240; ++i) if (!w.step(1.0 / 240.0)) { finite = 0.0; break; }
                    vCommon = w.bodies[1].vel.x;
                    finite = finite * (w.stateFinite() ? 1.0 : 0.0);
                }
                char key[64];
                std::snprintf(key, sizeof(key), "%s_common_v", model);
                o.kv(key, vCommon);
                std::snprintf(key, sizeof(key), "%s_finite", model);
                o.kv(key, finite == 1.0);
            }
            o.kv("impulse_J", J);
            A.kraw("move_with_load", "{" + o.buf + "}");
        }

        // (2) GRASP + RELEASE: hold a 40 kg object with the grip limit, then
        //     release it and let it fall ballistically for 0.25 s.
        //     Analytic drop: y = y0 + vy0*t - g t^2 / 2.
        {
            Obj o;
            const double m = 40.0, dt = 1.0 / 240.0;
            const double tDrop = 0.25;
            const int stepsDrop = (int)std::llround(tDrop / dt);
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                double yAtRelease = 0.0, vyAtRelease = 0.0, yFinal = 0.0;
                bool finite = true;
                if (std::string(model) == "si")
                {
                    SiWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    addBodySi(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodySi(w, BodyInit{m, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    SiDistanceJoint j; j.a = 0; j.b = 1; j.restLength = 1.0;
                    j.stiffnessNPerM = 1.0e7; j.dampingNsPerM = 5.0e4;
                    j.maxForceN = 1.0e5; j.bilateral = true;
                    w.joints.push_back(j);
                    for (int i = 0; i < 120; ++i) finite = finite && w.step(dt);
                    yAtRelease = w.bodies[1].pos.y; vyAtRelease = w.bodies[1].vel.y;
                    w.joints.clear(); // release: no grip force afterwards
                    for (int i = 0; i < stepsDrop; ++i) finite = finite && w.step(dt);
                    yFinal = w.bodies[1].pos.y;
                }
                else if (std::string(model) == "lcp")
                {
                    LcpWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    addBodyL(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodyL(w, BodyInit{m, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    LcpDistanceJoint j; j.a = 0; j.b = 1; j.restLength = 1.0; j.maxForceN = 1.0e5;
                    j.bilateral = true; w.joints.push_back(j);
                    for (int i = 0; i < 120; ++i) finite = finite && w.step(dt);
                    yAtRelease = w.bodies[1].pos.y; vyAtRelease = w.bodies[1].vel.y;
                    w.joints.clear();
                    for (int i = 0; i < stepsDrop; ++i) finite = finite && w.step(dt);
                    yFinal = w.bodies[1].pos.y;
                }
                else
                {
                    XpbdWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    w.settings.substeps = 8; w.settings.iterations = 2;
                    addBodyX(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodyX(w, BodyInit{m, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                    XDistanceConstraint c; c.a = 0; c.b = 1; c.restLength = 1.0;
                    c.compliance = 1.0e-7; c.maxForceN = 1.0e5; c.bilateral = true;
                    w.constraints.push_back(c);
                    for (int i = 0; i < 120; ++i) finite = finite && w.step(dt);
                    yAtRelease = w.bodies[1].pos.y; vyAtRelease = w.bodies[1].vel.y;
                    w.constraints.clear();
                    for (int i = 0; i < stepsDrop; ++i) finite = finite && w.step(dt);
                    yFinal = w.bodies[1].pos.y;
                }
                const double yAnalytic = yAtRelease + vyAtRelease * tDrop - 0.5 * kG0 * tDrop * tDrop;
                Obj r;
                r.kv("y_release", yAtRelease); r.kv("vy_release", vyAtRelease);
                r.kv("y_final", yFinal); r.kv("y_analytic", yAnalytic);
                r.kv("finite", finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            o.kv("t_drop", tDrop);
            A.kraw("grasp_release", "{" + o.buf + "}");
        }

        // (3) STRIKE: off-centre impulse -> linear + angular response.
        //     v = J/m, omega = (r x J)/I with I = 1/2 m R^2 (disc).
        {
            Obj o;
            const double m = 4.0, R = 0.25, J = 12.0, armY = -0.25;
            const double I = 0.5 * m * R * R;
            o.kv("v_analytic", J / m);
            // cross(r, J) = r.x*J.y - r.y*J.x = -armY*J  (armY=-0.25, J=+12 -> +3 N*m*s)
            o.kv("omega_analytic", (-armY * J) / I);
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                double vx = 0.0, om = 0.0; bool finite = true;
                if (std::string(model) == "si")
                {
                    SiWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodySi(w, BodyInit{m, R, V2(0.0, 0.0), V2(0.0, 0.0)});
                    finite = w.applyImpulseAtPoint(0, V2(J, 0.0), V2(0.0, armY));
                    vx = w.bodies[0].vel.x; om = w.bodies[0].omega;
                }
                else if (std::string(model) == "lcp")
                {
                    LcpWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodyL(w, BodyInit{m, R, V2(0.0, 0.0), V2(0.0, 0.0)});
                    finite = w.applyImpulseAtPoint(0, V2(J, 0.0), V2(0.0, armY));
                    vx = w.bodies[0].vel.x; om = w.bodies[0].omega;
                }
                else
                {
                    XpbdWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodyX(w, BodyInit{m, R, V2(0.0, 0.0), V2(0.0, 0.0)});
                    finite = w.applyImpulseAtPoint(0, V2(J, 0.0), V2(0.0, armY));
                    vx = w.bodies[0].vel.x; om = w.bodies[0].omega;
                }
                Obj r;
                r.kv("vx", vx); r.kv("omega", om); r.kv("finite", finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            o.kv("m", m); o.kv("R", R); o.kv("J", J); o.kv("arm_y", armY);
            o.kv("I_analytic", I);
            A.kraw("strike_offcentre", "{" + o.buf + "}");
        }

        // (4) MAGIC: constant force field applied for T seconds (no gravity).
        //     Impulse form and force-over-time form must agree: J = F*T,
        //     v = F*T/m, s = F*T^2/(2m).
        {
            Obj o;
            const double m = 3.0, F = 9.0, T = 0.5, dt = 1.0 / 480.0;
            const int steps = (int)std::llround(T / dt);
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                double vx = 0.0, s = 0.0; bool finite = true;
                if (std::string(model) == "si")
                {
                    SiWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodySi(w, BodyInit{m, 0.2, V2(0.0, 0.0), V2(0.0, 0.0)});
                    for (int i = 0; i < steps; ++i)
                    {
                        w.applyImpulseAtPoint(0, V2(F * dt, 0.0), V2(0.0, 0.0));
                        finite = finite && w.step(dt);
                    }
                    vx = w.bodies[0].vel.x; s = w.bodies[0].pos.x;
                }
                else if (std::string(model) == "lcp")
                {
                    LcpWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    addBodyL(w, BodyInit{m, 0.2, V2(0.0, 0.0), V2(0.0, 0.0)});
                    for (int i = 0; i < steps; ++i)
                    {
                        w.applyImpulseAtPoint(0, V2(F * dt, 0.0), V2(0.0, 0.0));
                        finite = finite && w.step(dt);
                    }
                    vx = w.bodies[0].vel.x; s = w.bodies[0].pos.x;
                }
                else
                {
                    XpbdWorld w; w.gravityY = 0.0; w.muDefault = 0.0;
                    w.settings.substeps = 8; w.settings.iterations = 2;
                    addBodyX(w, BodyInit{m, 0.2, V2(0.0, 0.0), V2(0.0, 0.0)});
                    for (int i = 0; i < steps; ++i)
                    {
                        w.applyImpulseAtPoint(0, V2(F * dt, 0.0), V2(0.0, 0.0));
                        finite = finite && w.step(dt);
                    }
                    vx = w.bodies[0].vel.x; s = w.bodies[0].pos.x;
                }
                Obj r;
                r.kv("vx", vx); r.kv("s", s); r.kv("finite", finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            o.kv("m", m); o.kv("F", F); o.kv("T", T);
            o.kv("J_total", F * T);
            o.kv("v_analytic", F * T / m);
            o.kv("s_analytic", F * T * T / (2.0 * m));
            A.kraw("magic_constant_force", "{" + o.buf + "}");
        }

        // (5) ENVIRONMENT DESTRUCTION: a support body is removed and the block
        //     above falls.  Free fall from rest: y(t) = y0 - g t^2 / 2, and the
        //     impact speed must equal sqrt(2 g h) when it reaches its rest height.
        {
            Obj o;
            const double dt = 1.0 / 480.0, T = 0.5;
            const int steps = (int)std::llround(T / dt);
            for (const char* model : {"si", "lcp", "xpbd"})
            {
                double y0 = 0.0, yT = 0.0, vyT = 0.0; bool finite = true;
                if (std::string(model) == "si")
                {
                    SiWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    // support (static) then removed, block starts exactly on top
                    addBodySi(w, BodyInit{1.0, 0.25, V2(0.0, 0.25), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodySi(w, BodyInit{10.0, 0.25, V2(0.0, 0.751), V2(0.0, 0.0)});
                    y0 = w.bodies[1].pos.y;
                    w.bodies.erase(w.bodies.begin()); // destroy the support
                    for (int i = 0; i < steps; ++i) finite = finite && w.step(dt);
                    yT = w.bodies[0].pos.y; vyT = w.bodies[0].vel.y;
                }
                else if (std::string(model) == "lcp")
                {
                    LcpWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    addBodyL(w, BodyInit{1.0, 0.25, V2(0.0, 0.25), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodyL(w, BodyInit{10.0, 0.25, V2(0.0, 0.751), V2(0.0, 0.0)});
                    y0 = w.bodies[1].pos.y;
                    w.bodies.erase(w.bodies.begin());
                    for (int i = 0; i < steps; ++i) finite = finite && w.step(dt);
                    yT = w.bodies[0].pos.y; vyT = w.bodies[0].vel.y;
                }
                else
                {
                    XpbdWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                    w.settings.substeps = 8; w.settings.iterations = 2;
                    addBodyX(w, BodyInit{1.0, 0.25, V2(0.0, 0.25), V2(0.0, 0.0), 0.0, 0.0, true});
                    addBodyX(w, BodyInit{10.0, 0.25, V2(0.0, 0.751), V2(0.0, 0.0)});
                    y0 = w.bodies[1].pos.y;
                    w.bodies.erase(w.bodies.begin());
                    for (int i = 0; i < steps; ++i) finite = finite && w.step(dt);
                    yT = w.bodies[0].pos.y; vyT = w.bodies[0].vel.y;
                }
                Obj r;
                r.kv("y0", y0); r.kv("y_T", yT); r.kv("vy_T", vyT);
                r.kv("y_analytic", y0 - 0.5 * kG0 * T * T);
                r.kv("vy_analytic", -kG0 * T);
                r.kv("finite", finite);
                o.kraw(model, "{" + r.buf + "}");
            }
            o.kv("T", T);
            A.kraw("env_support_removed", "{" + o.buf + "}");
        }

        // (6) XPBD clamp convergence sweep (mass ratio 20000/40, compliance
        //     sweep) - documents why the XPBD clamp velocity deviates at the
        //     default compliance; see LIMITATIONS.md.
        {
            Obj o;
            const double mHeavy = 20000.0, mHold = 40.0, dt = 1.0 / 240.0, T = 1.0;
            const int steps = (int)std::llround(T / dt);
            const double Fmax = gripForceN(0.5);
            o.kv("Fmax_N", Fmax);
            o.kv("m_heavy", mHeavy);
            o.kv("m_hold", mHold);
            for (double comp : {1.0e-7, 1.0e-8, 1.0e-9})
            {
                XpbdWorld w; w.gravityY = -kG0; w.muDefault = 0.0;
                w.settings.substeps = 8; w.settings.iterations = 2;
                addBodyX(w, BodyInit{1.0, 0.05, V2(0.0, 1.0), V2(0.0, 0.0), 0.0, 0.0, true});
                addBodyX(w, BodyInit{mHeavy, 0.1, V2(0.0, 0.0), V2(0.0, 0.0)});
                XDistanceConstraint c; c.a = 0; c.b = 1; c.restLength = 1.0;
                c.compliance = comp; c.maxForceN = Fmax; c.bilateral = true;
                w.constraints.push_back(c);
                bool finite = true;
                for (int i = 0; i < steps; ++i) finite = finite && w.step(dt);
                char key[64];
                std::snprintf(key, sizeof(key), "compliance_%.0e_vy", comp);
                o.kv(key, w.bodies[1].vel.y);
                std::snprintf(key, sizeof(key), "compliance_%.0e_finite", comp);
                o.kv(key, finite);
            }
            o.kv("a_slide_analytic", kG0 - Fmax / mHeavy);
            o.kv("v_slide_analytic", -(kG0 - Fmax / mHeavy) * T);
            A.kraw("xpbd_clamp_compliance_sweep", "{" + o.buf + "}");
        }

        root.kraw("arena", "{" + A.buf + "}");
    }
    std::printf("{%s}\n", root.buf.c_str());
    return 0;
}
