// tl09/xpbd.hpp — Model B: extended position based dynamics (XPBD, 2D rigid
// bodies with orientation), substeps, compliance, positional friction and
// velocity-level restitution, per Müller et al. XPBD formulation.
#pragma once
#include "tl09/math2d.hpp"
#include <vector>

namespace tl09
{
    struct XBody
    {
        double mass = 1.0;
        double invMass = 1.0;
        double inertia = 1.0;
        double invInertia = 1.0;
        double radius = 0.0;
        V2 pos;
        V2 prevPos;
        V2 vel;
        double angle = 0.0;
        double prevAngle = 0.0;
        double omega = 0.0;
        bool isStatic() const { return invMass == 0.0; }
        double kineticEnergyJ() const
        {
            if (isStatic()) return 0.0;
            return 0.5 * mass * norm2(vel) + 0.5 * inertia * omega * omega;
        }
        V2 pointVelocity(V2 r) const { return V2(vel.x - omega * r.y, vel.y + omega * r.x); }
    };

    struct XPlane
    {
        V2 point;
        V2 normal;
    };

    struct XDistanceConstraint
    {
        int a = -1;
        int b = -1;
        V2 offsetA = V2(0.0, 0.0); // world offsets from center (updated by caller when needed)
        V2 offsetB = V2(0.0, 0.0);
        double restLength = 0.0;
        double compliance = 0.0;   // m/N  (inverse stiffness)
        double maxForceN = 1.0e30;
        bool bilateral = true;
        double lambda = 0.0;       // per substep accumulator (force * h^2)
        double maxForceRatio = 0.0;
    };

    struct XAngleLimit
    {
        int a = -1;
        int b = -1;
        double minAngle = -3.14159265358979323846;
        double maxAngle = 3.14159265358979323846;
        double compliance = 0.0;   // rad / (N*m)
        double lambda = 0.0;
    };

    struct XpbdSettings
    {
        int substeps = 8;
        int iterations = 1;
        double friction = 0.0;
        double restitution = 0.0;
        double restitutionThreshold = 1e-6;
        bool velocityFriction = true;
    };

    struct XpbdStepStats
    {
        int contacts = 0;
        double maxPenetrationM = 0.0;
        double keBeforeJ = 0.0;
        double keAfterJ = 0.0;
        double momentumBeforeKgMs = 0.0;
        double momentumAfterKgMs = 0.0;
        double angularMomentumBeforeKgM2S = 0.0;
        double angularMomentumAfterKgM2S = 0.0;
        double jointMaxForceRatio = 0.0;
        double jointImpulseNs = 0.0; // sum over substeps of |lambda|/h (N*s)
        bool clamped = false;
        bool finite = true;
    };

    class XpbdWorld
    {
    public:
        std::vector<XBody> bodies;
        std::vector<XPlane> planes;
        std::vector<XDistanceConstraint> constraints;
        std::vector<XAngleLimit> limits;
        XpbdSettings settings;
        double gravityY = -kG0;
        double muDefault = 0.0;
        double restitutionDefault = 0.0;
        XpbdStepStats lastStats;
        double totalMomentumX() const;
        double totalMomentumY() const;
        double totalAngularMomentum() const;
        double totalKineticEnergyJ() const;
        bool stateFinite() const;
        bool step(double dt);
        bool applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint);
    };
}
