// tl09/si.hpp — Model A: rigid bodies with sequential impulses (Gauss-Seidel
// on velocities), accumulated normal/tangent impulses, Coulomb friction and
// nonlinear position correction. 2D, SI units. Synthetic harness only.
#pragma once
#include "tl09/math2d.hpp"
#include <vector>

namespace tl09
{
    struct SiBody
    {
        double mass = 1.0;
        double invMass = 1.0;
        double inertia = 1.0;
        double invInertia = 1.0;
        double radius = 0.0;
        V2 pos;
        V2 vel;
        double angle = 0.0;
        double omega = 0.0;
        bool isStatic() const { return invMass == 0.0; }
        double kineticEnergyJ() const
        {
            if (isStatic()) return 0.0;
            return 0.5 * mass * norm2(vel) + 0.5 * inertia * omega * omega;
        }
        V2 pointVelocity(V2 r) const { return V2(vel.x - omega * r.y, vel.y + omega * r.x); }
    };

    struct SiPlane
    {
        V2 point;
        V2 normal; // unit normal pointing into free space
    };

    struct SiDistanceJoint
    {
        int a = -1;
        int b = -1;
        V2 localAnchorA; // world offsets relative to body center (kept as world arms)
        V2 localAnchorB;
        double restLength = 0.0;
        double stiffnessNPerM = 1.0e6;
        double dampingNsPerM = 1.0e4;
        double maxForceN = 1.0e30;
        bool bilateral = true;
        double accImpulse = 0.0; // accumulated within a step (reset in step())
    };

    struct SiAngleLimit
    {
        int a = -1;
        int b = -1;
        double minAngle = -3.14159265358979323846;
        double maxAngle = 3.14159265358979323846;
        double beta = 0.3;
    };

    struct SiSettings
    {
        int iterations = 40;
        double beta = 0.4;             // positional correction fraction
        double slop = 1e-5;            // m
        double restitutionThreshold = 1e-6; // m/s
        bool positionCorrection = true;
        bool friction = true;
    };

    struct SiContact
    {
        int a = -1;
        int b = -1; // -1 = static plane
        int plane = -1;
        V2 n;       // unit normal from A to B
        V2 point;
        double pen = 0.0;
        double mu = 0.0;
        double e = 0.0;
        double accN = 0.0;
        double accT = 0.0;
        double vn0 = 0.0;
    };

    struct SiStepStats
    {
        int contacts = 0;
        double maxPenetrationM = 0.0;
        double keBeforeJ = 0.0;
        double keAfterJ = 0.0;
        double momentumBeforeKgMs = 0.0; // x-component
        double momentumAfterKgMs = 0.0;
        double angularMomentumBeforeKgM2S = 0.0;
        double angularMomentumAfterKgM2S = 0.0;
        double jointMaxForceRatio = 0.0;
        double jointImpulseNs = 0.0; // sum of |accumulated joint impulse| this step
        bool clamped = false;
        bool finite = true;
    };

    class SiWorld
    {
    public:
        std::vector<SiBody> bodies;
        std::vector<SiPlane> planes;
        std::vector<SiDistanceJoint> joints;
        std::vector<SiAngleLimit> limits;
        SiSettings settings;
        double gravityY = -kG0;
        double muDefault = 0.0;
        double restitutionDefault = 0.0;
        double perPlaneMu = -1.0;      // >=0 overrides contact mu
        double perPlaneRestitution = -1.0;
        SiStepStats lastStats;
        double totalMomentumX() const;
        double totalMomentumY() const;
        double totalAngularMomentum() const;
        double totalKineticEnergyJ() const;
        bool stateFinite() const;
        bool allFinite() const;
        // Fail-closed: returns false and leaves state untouched on invalid dt/state.
        bool step(double dt);
        // Single impulse application at a world point (for strike/magic scenarios).
        bool applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint);

    private:
        std::vector<SiContact> contacts_;
    };
}
