// tl09/lcp.hpp — Model C: impulse constraints assembled as a velocity-level
// boxed LCP (A = J M^-1 J^T), projected Gauss-Seidel, complementarity
// residual diagnostics, Coulomb friction bounds -mu*lambda_n <= lambda_t <= mu*lambda_n.
#pragma once
#include "tl09/math2d.hpp"
#include <vector>

namespace tl09
{
    struct LcpBody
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

    struct LcpPlane
    {
        V2 point;
        V2 normal;
    };

    struct LcpDistanceJoint
    {
        int a = -1;
        int b = -1;
        V2 anchorA;
        V2 anchorB;
        double restLength = 0.0;
        double maxForceN = 1.0e30;
        double beta = 0.2;
        bool bilateral = true;
    };

    struct LcpAngleLimit
    {
        int a = -1;
        int b = -1;
        double minAngle = -3.14159265358979323846;
        double maxAngle = 3.14159265358979323846;
        double beta = 0.25;
    };

    struct LcpSettings
    {
        int iterations = 300;
        double beta = 0.3;
        double slop = 1e-5;
        double restitutionThreshold = 1e-6;
        bool positionCorrection = true;
    };

    struct LcpStepStats
    {
        int contacts = 0;
        int rows = 0;
        double maxPenetrationM = 0.0;
        double complementarityResidual = 0.0;
        double keBeforeJ = 0.0;
        double keAfterJ = 0.0;
        double momentumBeforeKgMs = 0.0;
        double momentumAfterKgMs = 0.0;
        double angularMomentumBeforeKgM2S = 0.0;
        double angularMomentumAfterKgM2S = 0.0;
        double jointMaxForceRatio = 0.0;
        double jointImpulseNs = 0.0; // sum of |lambda| over joint rows this step
        bool clamped = false;
        bool finite = true;
    };

    class LcpWorld
    {
    public:
        std::vector<LcpBody> bodies;
        std::vector<LcpPlane> planes;
        std::vector<LcpDistanceJoint> joints;
        std::vector<LcpAngleLimit> limits;
        LcpSettings settings;
        double gravityY = -kG0;
        double muDefault = 0.0;
        double restitutionDefault = 0.0;
        LcpStepStats lastStats;
        double totalMomentumX() const;
        double totalMomentumY() const;
        double totalAngularMomentum() const;
        double totalKineticEnergyJ() const;
        bool stateFinite() const;
        bool step(double dt);
        bool applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint);
    };
}
