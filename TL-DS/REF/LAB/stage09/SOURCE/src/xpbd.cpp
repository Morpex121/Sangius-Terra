// tl09/xpbd.cpp — Model B: XPBD rigid bodies (2D), SI units.
#include "tl09/xpbd.hpp"
#include <algorithm>
#include <cmath>

namespace tl09
{
    double XpbdWorld::totalMomentumX() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.x;
        return p;
    }
    double XpbdWorld::totalMomentumY() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.y;
        return p;
    }
    double XpbdWorld::totalAngularMomentum() const
    {
        double L = 0.0;
        for (const auto& b : bodies)
        {
            if (b.isStatic()) continue;
            L += b.inertia * b.omega + b.mass * cross(b.pos, b.vel);
        }
        return L;
    }
    double XpbdWorld::totalKineticEnergyJ() const
    {
        double e = 0.0;
        for (const auto& b : bodies) e += b.kineticEnergyJ();
        return e;
    }
    bool XpbdWorld::stateFinite() const
    {
        for (const auto& b : bodies)
        {
            if (!finite(b.pos) || !finite(b.prevPos) || !finite(b.vel) || !finite(b.angle)
                || !finite(b.prevAngle) || !finite(b.omega)) return false;
            if (!(b.invMass >= 0.0) || !finite(b.invMass) || !(b.invInertia >= 0.0) || !finite(b.invInertia)) return false;
            if (!finite(b.mass) || !finite(b.inertia) || !finite(b.radius) || b.radius < 0.0) return false;
        }
        for (const auto& p : planes)
            if (!finite(p.point) || !finite(p.normal) || norm(p.normal) <= 1e-12) return false;
        for (const auto& c : constraints)
        {
            if (c.a < 0 || c.a >= (int)bodies.size() || c.b < 0 || c.b >= (int)bodies.size()) return false;
            if (!finite(c.restLength) || !(c.compliance >= 0.0) || !(c.maxForceN > 0.0) || !finite(c.maxForceN)) return false;
        }
        if (!finite(gravityY) || !finite(muDefault) || muDefault < 0.0 || !finite(restitutionDefault)
            || restitutionDefault < 0.0 || restitutionDefault > 1.0) return false;
        if (settings.substeps < 1 || settings.substeps > 1024 || settings.iterations < 1 || settings.iterations > 1024) return false;
        return true;
    }

    bool XpbdWorld::applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint)
    {
        if (bodyIndex < 0 || bodyIndex >= (int)bodies.size()) return false;
        if (!finite(impulseNs) || !finite(worldPoint)) return false;
        XBody& b = bodies[bodyIndex];
        if (b.isStatic()) return false;
        const V2 r = worldPoint - b.pos;
        b.vel += impulseNs * b.invMass;
        b.omega += b.invInertia * cross(r, impulseNs);
        return finite(b.vel) && finite(b.omega);
    }

    struct XContact
    {
        int a = -1;
        int b = -1;    // -1 for static plane
        int plane = -1;
        V2 n;          // from A to B (or plane normal for plane)
        V2 point;
        double pen = 0.0;
        double lambdaN = 0.0;
        double lambdaT = 0.0;
        double vnPre = 0.0;
        double mu = 0.0;
    };

    bool XpbdWorld::step(double dt)
    {
        if (!std::isfinite(dt) || !(dt > 0.0) || !stateFinite())
        {
            lastStats = XpbdStepStats{};
            lastStats.finite = false;
            return false;
        }
        const double keBefore = totalKineticEnergyJ();
        const double pxBefore = totalMomentumX();
        const double LBefore = totalAngularMomentum();
        const int sub = settings.substeps;
        const double h = dt / static_cast<double>(sub);
        const double invH2 = 1.0 / (h * h);

        double maxPenAll = 0.0;
        int contactsLast = 0;
        bool clampedAny = false;
        double maxRatio = 0.0;
        double jointImpulse = 0.0;

        for (int s = 0; s < sub; ++s)
        {
            // prediction
            for (auto& b : bodies)
            {
                b.prevPos = b.pos;
                b.prevAngle = b.angle;
                if (b.isStatic()) continue;
                b.vel.y += gravityY * h;
                b.pos += b.vel * h;
                b.angle += b.omega * h;
            }
            // detect plane contacts
            std::vector<XContact> contacts;
            for (size_t pi = 0; pi < planes.size(); ++pi)
            {
                const V2 nn = normalized(planes[pi].normal);
                for (int bi = 0; bi < (int)bodies.size(); ++bi)
                {
                    XBody& b = bodies[bi];
                    if (b.isStatic()) continue;
                    const double signedDist = dot(b.pos - planes[pi].point, nn) - b.radius;
                    if (signedDist < 0.0)
                    {
                        XContact c;
                        c.a = bi;
                        c.plane = (int)pi;
                        c.n = nn;
                        c.pen = -signedDist;
                        const V2 r = -nn * b.radius;
                        c.point = b.pos + r;
                        c.mu = muDefault;
                        // approach velocity along the outward normal: negative = approaching
                        c.vnPre = dot(b.pointVelocity(r), nn);
                        contacts.push_back(c);
                    }
                }
            }
            for (int i = 0; i < (int)bodies.size(); ++i)
            {
                for (int j = i + 1; j < (int)bodies.size(); ++j)
                {
                    XBody& A = bodies[i];
                    XBody& B = bodies[j];
                    if (A.isStatic() && B.isStatic()) continue;
                    const V2 d = B.pos - A.pos;
                    const double dist = norm(d);
                    const double rad = A.radius + B.radius;
                    if (!(dist < rad) || !(dist > 1e-12)) continue;
                    XContact c;
                    c.a = i; c.b = j;
                    c.n = d * (1.0 / dist);
                    c.pen = rad - dist;
                    c.point = A.pos + c.n * (A.radius - 0.5 * c.pen);
                    c.mu = muDefault;
                    const V2 rA = c.point - A.pos;
                    const V2 rB = c.point - B.pos;
                    // approach velocity along n (A->B): negative = approaching
                    c.vnPre = dot(B.pointVelocity(rB) - A.pointVelocity(rA), c.n);
                    contacts.push_back(c);
                }
            }
            contactsLast = (int)contacts.size();
            double maxPen = 0.0;
            for (const auto& c : contacts) maxPen = std::max(maxPen, c.pen);
            maxPenAll = std::max(maxPenAll, maxPen);

            // reset lambdas
            for (auto& c : constraints) { c.lambda = 0.0; c.maxForceRatio = 0.0; }
            for (auto& l : limits) l.lambda = 0.0;

            // position solve iterations
            for (int it = 0; it < settings.iterations; ++it)
            {
                for (auto& c : contacts)
                {
                    XBody& A = bodies[c.a];
                    const bool hasB = c.b >= 0;
                    XBody& B = hasB ? bodies[c.b] : bodies[c.a];
                    const V2 rA = c.point - A.pos;
                    const V2 rB = hasB ? (c.point - B.pos) : V2(0.0, 0.0);
                    const double rAn = cross(rA, c.n);
                    const double rBn = hasB ? cross(rB, c.n) : 0.0;
                    const double w = A.invMass + (hasB ? B.invMass : 0.0)
                        + rAn * rAn * A.invInertia + (hasB ? rBn * rBn * B.invInertia : 0.0);
                    if (!(w > 1e-300)) continue;
                    double C;
                    if (!hasB)
                    {
                        C = dot(A.pos - planes[c.plane].point, c.n) - A.radius;
                    }
                    else
                    {
                        C = norm(B.pos - A.pos) - (A.radius + B.radius);
                    }
                    if (C >= 0.0) continue;
                    const double dLambda = (-C) / w;
                    c.lambdaN += dLambda;
                    // plane: grad_A = +n (rA = contact point), sphere pair: grad_A = -n
                    if (!hasB)
                    {
                        A.pos += c.n * (dLambda * A.invMass);
                        A.angle += dLambda * rAn * A.invInertia;
                    }
                    else
                    {
                        A.pos -= c.n * (dLambda * A.invMass);
                        A.angle -= dLambda * rAn * A.invInertia;
                        B.pos += c.n * (dLambda * B.invMass);
                        B.angle += dLambda * rBn * B.invInertia;
                    }
                    // positional friction (plane contacts only: tangent plane is well defined)
                    if (!hasB && c.mu > 0.0 && dLambda > 0.0)
                    {
                        const V2 t = perp(c.n);
                        const V2 dp = A.pos - A.prevPos;
                        const double dtheta = A.angle - A.prevAngle;
                        const V2 rotDisp(-dtheta * rA.y, dtheta * rA.x);
                        const double dpTan = dot(dp + rotDisp, t);
                        const double rt = cross(rA, t);
                        const double wt = A.invMass + rt * rt * A.invInertia;
                        if (wt > 1e-300)
                        {
                            double dLambdaT = -dpTan / wt;
                            const double maxT = c.mu * c.lambdaN;
                            const double newT = clampd(c.lambdaT + dLambdaT, -maxT, maxT);
                            dLambdaT = newT - c.lambdaT;
                            c.lambdaT = newT;
                            A.pos += t * (dLambdaT * A.invMass);
                            A.angle += dLambdaT * rt * A.invInertia;
                        }
                    }
                }
                for (auto& con : constraints)
                {
                    XBody& A = bodies[con.a];
                    XBody& B = bodies[con.b];
                    const V2 pA = A.pos + con.offsetA;
                    const V2 pB = B.pos + con.offsetB;
                    V2 d = pB - pA;
                    double len = norm(d);
                    if (!(len > 1e-12)) continue;
                    const V2 n = d * (1.0 / len);
                    const double C = len - con.restLength;
                    if (!con.bilateral && C < 0.0) continue;
                    const V2 rA = pA - A.pos;
                    const V2 rB = pB - B.pos;
                    const double rAn = cross(rA, n);
                    const double rBn = cross(rB, n);
                    const double w = A.invMass + B.invMass + rAn * rAn * A.invInertia + rBn * rBn * B.invInertia;
                    const double alpha = con.compliance * invH2;
                    const double denom = w + alpha;
                    if (!(denom > 1e-300)) continue;
                    double dLambda = (-C - alpha * con.lambda) / denom;
                    double newLambda = con.lambda + dLambda;
                    const double maxLambda = con.maxForceN * h * h;
                    if (con.bilateral)
                    {
                        if (newLambda > maxLambda || newLambda < -maxLambda)
                        {
                            clampedAny = true;
                            newLambda = clampd(newLambda, -maxLambda, maxLambda);
                        }
                    }
                    else
                    {
                        if (newLambda > maxLambda)
                        {
                            clampedAny = true;
                            newLambda = maxLambda;
                        }
                        if (newLambda < 0.0) newLambda = 0.0;
                    }
                    dLambda = newLambda - con.lambda;
                    con.lambda = newLambda;
                    con.maxForceRatio = std::max(con.maxForceRatio, std::fabs(newLambda) / maxLambda);
                    maxRatio = std::max(maxRatio, std::fabs(newLambda) / maxLambda);
                    jointImpulse += std::fabs(dLambda) / h;
                    A.pos -= n * (dLambda * A.invMass);
                    A.angle -= dLambda * rAn * A.invInertia;
                    B.pos += n * (dLambda * B.invMass);
                    B.angle += dLambda * rBn * B.invInertia;
                }
                for (auto& lim : limits)
                {
                    XBody& A = bodies[lim.a];
                    XBody& B = bodies[lim.b];
                    const double rel = wrapAngle(B.angle - A.angle);
                    double viol = 0.0;
                    if (rel > lim.maxAngle) viol = rel - lim.maxAngle;
                    else if (rel < lim.minAngle) viol = rel - lim.minAngle;
                    if (viol == 0.0) continue;
                    const double w = A.invInertia + B.invInertia;
                    if (!(w > 1e-300)) continue;
                    const double alpha = lim.compliance * invH2;
                    const double dLambda = (-viol - alpha * lim.lambda) / (w + alpha);
                    lim.lambda += dLambda;
                    // lambda sign: violation > 0 (upper) -> dLambda negative
                    A.angle -= dLambda * A.invInertia;
                    B.angle += dLambda * B.invInertia;
                }
            }

            // velocity update from positions
            for (auto& b : bodies)
            {
                if (b.isStatic()) continue;
                b.vel = (b.pos - b.prevPos) * (1.0 / h);
                b.omega = (b.angle - b.prevAngle) / h;
            }

            // restitution at velocity level
            // NOTE: for a plane contact the normal n points along the plane normal
            // (free space), so the relative normal velocity at the contact is
            // dot(v_contact, n) with v_contact = v_A + omega x rA.
            // For a sphere pair the normal points from A to B, and the approach
            // velocity is dot(v_B - v_A, n) (negative = approaching).
            if (restitutionDefault > 0.0)
            {
                for (const auto& c : contacts)
                {
                    if (c.vnPre >= -settings.restitutionThreshold) continue;
                    XBody& A = bodies[c.a];
                    const bool hasB = c.b >= 0;
                    XBody& B = hasB ? bodies[c.b] : bodies[c.a];
                    const V2 rA = c.point - A.pos;
                    const V2 rB = hasB ? (c.point - B.pos) : V2(0.0, 0.0);
                    // approach velocity along c.n, negative = approaching
                    const double vn = hasB
                        ? dot(B.pointVelocity(rB) - A.pointVelocity(rA), c.n)
                        : dot(A.pointVelocity(rA), c.n);
                    const double target = -restitutionDefault * c.vnPre; // positive
                    if (vn < target)
                    {
                        const double rAn = cross(rA, c.n);
                        const double rBn = hasB ? cross(rB, c.n) : 0.0;
                        const double k = A.invMass + (hasB ? B.invMass : 0.0)
                            + rAn * rAn * A.invInertia + (hasB ? rBn * rBn * B.invInertia : 0.0);
                        if (k > 1e-300)
                        {
                            const double j = (target - vn) / k;
                            if (hasB)
                            {
                                B.vel += c.n * (j * B.invMass);
                                B.omega += j * rBn * B.invInertia;
                                A.vel -= c.n * (j * A.invMass);
                                A.omega -= j * rAn * A.invInertia;
                            }
                            else
                            {
                                A.vel += c.n * (j * A.invMass);
                                A.omega += j * rAn * A.invInertia;
                            }
                        }
                    }
                }
            }
            // optional velocity-level friction impulse (complement to positional friction)
            if (settings.velocityFriction && muDefault > 0.0)
            {
                for (const auto& c : contacts)
                {
                    if (c.b >= 0) continue; // sphere-sphere handled by positional part only
                    XBody& b = bodies[c.a];
                    const V2 r = c.point - b.pos;
                    const V2 t = perp(c.n);
                    const V2 vp = b.pointVelocity(r);
                    const double vt = dot(vp, t);
                    if (std::fabs(vt) < 1e-14) continue;
                    const double rt = cross(r, t);
                    const double k = b.invMass + rt * rt * b.invInertia;
                    if (!(k > 1e-300)) continue;
                    // Coulomb bound on the velocity-level friction impulse:
                    // total application-time impulse limited by mu * N * h (N*s).
                    const double maxJ = muDefault * std::max(0.0, c.lambdaN / h);
                    if (!(maxJ > 0.0)) continue;
                    const double j = clampd(-vt / k, -maxJ, maxJ);
                    b.vel += t * (j * b.invMass);
                    b.omega += j * rt * b.invInertia;
                }
            }
        }

        lastStats.contacts = contactsLast;
        lastStats.maxPenetrationM = maxPenAll;
        lastStats.keBeforeJ = keBefore;
        lastStats.keAfterJ = totalKineticEnergyJ();
        lastStats.momentumBeforeKgMs = pxBefore;
        lastStats.momentumAfterKgMs = totalMomentumX();
        lastStats.angularMomentumBeforeKgM2S = LBefore;
        lastStats.angularMomentumAfterKgM2S = totalAngularMomentum();
        lastStats.jointMaxForceRatio = maxRatio;
        lastStats.jointImpulseNs = jointImpulse;
        lastStats.clamped = clampedAny;
        lastStats.finite = stateFinite();
        return lastStats.finite;
    }
}
