// tl09/si.cpp — Model A: sequential impulse rigid body solver (2D, SI).
#include "tl09/si.hpp"
#include <algorithm>
#include <cmath>

namespace tl09
{
    double SiWorld::totalMomentumX() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.x;
        return p;
    }
    double SiWorld::totalMomentumY() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.y;
        return p;
    }
    double SiWorld::totalAngularMomentum() const
    {
        double L = 0.0;
        for (const auto& b : bodies)
        {
            if (b.isStatic()) continue;
            L += b.inertia * b.omega + b.mass * cross(b.pos, b.vel);
        }
        return L;
    }
    double SiWorld::totalKineticEnergyJ() const
    {
        double e = 0.0;
        for (const auto& b : bodies) e += b.kineticEnergyJ();
        return e;
    }
    bool SiWorld::stateFinite() const
    {
        for (const auto& b : bodies)
        {
            if (!finite(b.pos) || !finite(b.vel) || !finite(b.angle) || !finite(b.omega)) return false;
            if (!(b.invMass >= 0.0) || !finite(b.invMass) || !(b.invInertia >= 0.0) || !finite(b.invInertia)) return false;
            if (!finite(b.mass) || !finite(b.inertia) || !finite(b.radius) || b.radius < 0.0) return false;
        }
        for (const auto& p : planes)
            if (!finite(p.point) || !finite(p.normal) || norm(p.normal) <= 1e-12) return false;
        for (const auto& j : joints)
        {
            if (j.a < 0 || j.a >= (int)bodies.size() || j.b < 0 || j.b >= (int)bodies.size()) return false;
            if (!finite(j.restLength) || !(j.maxForceN > 0.0) || !finite(j.maxForceN)) return false;
            if (!(j.stiffnessNPerM >= 0.0) || !(j.dampingNsPerM >= 0.0)) return false;
        }
        if (!finite(gravityY) || !finite(muDefault) || muDefault < 0.0 || !finite(restitutionDefault)
            || restitutionDefault < 0.0 || restitutionDefault > 1.0) return false;
        return true;
    }
    bool SiWorld::allFinite() const { return stateFinite(); }

    bool SiWorld::applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint)
    {
        if (bodyIndex < 0 || bodyIndex >= (int)bodies.size()) return false;
        if (!finite(impulseNs) || !finite(worldPoint)) return false;
        SiBody& b = bodies[bodyIndex];
        if (b.isStatic()) return false;
        const V2 r = worldPoint - b.pos;
        b.vel += impulseNs * b.invMass;
        b.omega += b.invInertia * cross(r, impulseNs);
        return finite(b.vel) && finite(b.omega);
    }

    static void applyImpulse(SiBody& b, V2 j, V2 r)
    {
        if (b.isStatic()) return;
        b.vel += j * b.invMass;
        b.omega += b.invInertia * cross(r, j);
    }

    static double pointEffMass(const SiBody& a, const SiBody& b, V2 rA, V2 rB, V2 n)
    {
        const double rAn = cross(rA, n);
        const double rBn = cross(rB, n);
        return a.invMass + b.invMass + rAn * rAn * a.invInertia + rBn * rBn * b.invInertia;
    }

    bool SiWorld::step(double dt)
    {
        if (!std::isfinite(dt) || !(dt > 0.0) || !stateFinite())
        {
            lastStats = SiStepStats{};
            lastStats.finite = false;
            return false;
        }
        const double keBefore = totalKineticEnergyJ();
        const double pxBefore = totalMomentumX();
        const double LBefore = totalAngularMomentum();

        // 1) integrate velocities (semi-implicit Euler)
        for (auto& b : bodies)
            if (!b.isStatic()) b.vel.y += gravityY * dt;

        // 2) contact detection
        contacts_.clear();
        for (int pi = 0; pi < (int)planes.size(); ++pi)
        {
            const auto& pl = planes[pi];
            const V2 nn = normalized(pl.normal);
            const double muP = perPlaneMu >= 0.0 ? perPlaneMu : muDefault;
            const double eP = perPlaneRestitution >= 0.0 ? perPlaneRestitution : restitutionDefault;
            for (int bi = 0; bi < (int)bodies.size(); ++bi)
            {
                const auto& b = bodies[bi];
                if (b.isStatic()) continue;
                const double signedDist = dot(b.pos - pl.point, nn) - b.radius;
                if (signedDist < 0.0)
                {
                    SiContact c;
                    c.a = bi;
                    c.b = -1;
                    c.plane = pi;
                    c.n = -nn; // from A (body) to B (plane)
                    c.point = b.pos - nn * b.radius;
                    c.pen = -signedDist;
                    c.mu = muP;
                    c.e = eP;
                    const V2 rA = c.point - b.pos;
                    const V2 vA = b.pointVelocity(rA);
                    const V2 vRel = -vA; // vB - vA, B static
                    c.vn0 = dot(vRel, c.n);
                    contacts_.push_back(c);
                }
            }
        }
        for (int i = 0; i < (int)bodies.size(); ++i)
        {
            for (int j = i + 1; j < (int)bodies.size(); ++j)
            {
                const auto& A = bodies[i];
                const auto& B = bodies[j];
                if (A.isStatic() && B.isStatic()) continue;
                const V2 d = B.pos - A.pos;
                const double dist = norm(d);
                const double rad = A.radius + B.radius;
                if (dist >= rad || !(dist > 1e-12)) continue;
                SiContact c;
                c.a = i;
                c.b = j;
                c.n = d * (1.0 / dist);
                c.pen = rad - dist;
                c.point = A.pos + c.n * (A.radius - 0.5 * c.pen);
                c.mu = muDefault;
                c.e = restitutionDefault;
                const V2 rA = c.point - A.pos;
                const V2 rB = c.point - B.pos;
                const V2 vRel = B.pointVelocity(rB) - A.pointVelocity(rA);
                c.vn0 = dot(vRel, c.n);
                contacts_.push_back(c);
            }
        }

        // 3) velocity iterations
        for (auto& j : joints) j.accImpulse = 0.0;
        lastStats.clamped = false;
        lastStats.jointMaxForceRatio = 0.0;
        lastStats.jointImpulseNs = 0.0;
        for (int it = 0; it < settings.iterations; ++it)
        {
            for (auto& c : contacts_)
            {
                SiBody& A = bodies[c.a];
                const bool hasB = c.b >= 0;
                SiBody& B = hasB ? bodies[c.b] : bodies[c.a];
                const V2 rA = c.point - A.pos;
                const V2 rB = hasB ? (c.point - B.pos) : V2(0.0, 0.0);
                const V2 vRel = (hasB ? B.pointVelocity(rB) : V2(0.0, 0.0)) - A.pointVelocity(rA);
                const double vn = dot(vRel, c.n);
                const double kN = pointEffMass(A, hasB ? B : SiBody{}, rA, rB, c.n);
                if (!(kN > 1e-300)) continue;
                const double target = (c.vn0 < -settings.restitutionThreshold) ? (-c.e * c.vn0) : 0.0;
                double j = -(vn - target) / kN;
                const double newAcc = std::max(0.0, c.accN + j);
                const double dj = newAcc - c.accN;
                c.accN = newAcc;
                if (dj != 0.0)
                {
                    if (hasB) applyImpulse(B, c.n * dj, rB);
                    applyImpulse(A, c.n * (-dj), rA);
                }
                if (settings.friction && c.mu > 0.0 && c.accN > 0.0)
                {
                    const V2 t = perp(c.n);
                    const V2 vRel2 = (hasB ? B.pointVelocity(rB) : V2(0.0, 0.0)) - A.pointVelocity(rA);
                    const double vt = dot(vRel2, t);
                    const double kT = pointEffMass(A, hasB ? B : SiBody{}, rA, rB, t);
                    if (!(kT > 1e-300)) continue;
                    const double jt = -vt / kT;
                    const double maxF = c.mu * c.accN;
                    const double newAccT = clampd(c.accT + jt, -maxF, maxF);
                    const double djt = newAccT - c.accT;
                    c.accT = newAccT;
                    if (djt != 0.0)
                    {
                        if (hasB) applyImpulse(B, t * djt, rB);
                        applyImpulse(A, t * (-djt), rA);
                    }
                }
            }
            // joints
            for (auto& j : joints)
            {
                SiBody& A = bodies[j.a];
                SiBody& B = bodies[j.b];
                const V2 pA = A.pos + j.localAnchorA;
                const V2 pB = B.pos + j.localAnchorB;
                const V2 d = pB - pA;
                const double len = norm(d);
                if (!(len > 1e-12)) continue;
                const V2 n = d * (1.0 / len);
                const double C = len - j.restLength;
                if (!j.bilateral && C < 0.0) continue;
                const V2 rA = pA - A.pos;
                const V2 rB = pB - B.pos;
                const V2 vRel = B.pointVelocity(rB) - A.pointVelocity(rA);
                const double cdot = dot(vRel, n);
                const double kN = pointEffMass(A, B, rA, rB, n);
                const double gamma = 1.0 / (dt * (j.dampingNsPerM + dt * j.stiffnessNPerM));
                const double bias = C * dt * j.stiffnessNPerM * gamma;
                const double mEff = 1.0 / (kN + gamma);
                const double jImp = -(cdot + bias) * mEff;
                const double maxImp = j.maxForceN * dt;
                const double accOld = j.accImpulse;
                const double accNew = clampd(accOld + jImp, j.bilateral ? -maxImp : 0.0, maxImp);
                const double dj = accNew - accOld;
                j.accImpulse = accNew;
                applyImpulse(B, n * dj, rB);
                applyImpulse(A, n * (-dj), rA);
                lastStats.clamped = lastStats.clamped || (std::fabs(accNew) >= maxImp * (1.0 - 1e-12));
                lastStats.jointMaxForceRatio = std::max(lastStats.jointMaxForceRatio, std::fabs(accNew) / maxImp);
            }
            // angle limits
            for (auto& lim : limits)
            {
                SiBody& A = bodies[lim.a];
                SiBody& B = bodies[lim.b];
                const double rel = wrapAngle(B.angle - A.angle);
                double viol = 0.0;
                if (rel > lim.maxAngle) viol = rel - lim.maxAngle;
                else if (rel < lim.minAngle) viol = rel - lim.minAngle;
                if (viol != 0.0)
                {
                    const double wRel = B.omega - A.omega;
                    // want wRel = -(beta/dt) * viol (dir sign of viol)
                    const double target = -(lim.beta / dt) * viol;
                    const double kAng = A.invInertia + B.invInertia;
                    if (kAng > 1e-300)
                    {
                        const double jA = (target - wRel) / kAng;
                        // braking only: impulse must oppose the violation direction
                        if ((viol > 0.0 && jA < 0.0) || (viol < 0.0 && jA > 0.0))
                        {
                            B.omega += jA * B.invInertia;
                            A.omega -= jA * A.invInertia;
                        }
                    }
                }
            }
        }

        for (const auto& j : joints) lastStats.jointImpulseNs += std::fabs(j.accImpulse);

        // 4) integrate positions
        for (auto& b : bodies)
        {
            if (b.isStatic()) continue;
            b.pos += b.vel * dt;
            b.angle += b.omega * dt;
        }

        // 5) nonlinear position correction
        if (settings.positionCorrection)
        {
            for (auto& c : contacts_)
            {
                SiBody& A = bodies[c.a];
                SiBody& B = (c.b >= 0) ? bodies[c.b] : bodies[c.a];
                const bool hasB = c.b >= 0;
                // recompute geometric penetration along the stored normal
                double penNow = 0.0;
                if (!hasB)
                {
                    const auto& pl = planes[c.plane];
                    const V2 nn = normalized(pl.normal);
                    penNow = -(dot(A.pos - pl.point, nn) - A.radius);
                }
                else
                {
                    penNow = (A.radius + B.radius) - norm(B.pos - A.pos);
                }
                const double corr = std::max(penNow - settings.slop, 0.0) * settings.beta;
                if (corr <= 0.0) continue;
                const double s = A.invMass + (hasB ? B.invMass : 0.0);
                if (!(s > 1e-300)) continue;
                A.pos -= c.n * (corr * A.invMass / s);
                if (hasB) B.pos += c.n * (corr * B.invMass / s);
            }
            for (auto& lim : limits)
            {
                SiBody& A = bodies[lim.a];
                SiBody& B = bodies[lim.b];
                const double rel = wrapAngle(B.angle - A.angle);
                double viol = 0.0;
                if (rel > lim.maxAngle) viol = rel - lim.maxAngle;
                else if (rel < lim.minAngle) viol = rel - lim.minAngle;
                if (viol != 0.0)
                {
                    const double k = A.invInertia + B.invInertia;
                    if (k > 1e-300)
                    {
                        if (rel > lim.maxAngle)
                        {
                            A.angle += viol * lim.beta * A.invInertia / k;
                            B.angle -= viol * lim.beta * B.invInertia / k;
                        }
                        else
                        {
                            A.angle += viol * lim.beta * A.invInertia / k;
                            B.angle -= viol * lim.beta * B.invInertia / k;
                        }
                    }
                }
            }
        }

        // 6) statistics
        lastStats.contacts = (int)contacts_.size();
        double maxPen = 0.0;
        for (const auto& c : contacts_) maxPen = std::max(maxPen, c.pen);
        lastStats.maxPenetrationM = maxPen;
        lastStats.keBeforeJ = keBefore;
        lastStats.keAfterJ = totalKineticEnergyJ();
        lastStats.momentumBeforeKgMs = pxBefore;
        lastStats.momentumAfterKgMs = totalMomentumX();
        lastStats.angularMomentumBeforeKgM2S = LBefore;
        lastStats.angularMomentumAfterKgM2S = totalAngularMomentum();
        lastStats.finite = stateFinite();
        return lastStats.finite;
    }
}
