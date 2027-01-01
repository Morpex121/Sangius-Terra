// tl09/lcp.cpp — Model C: assembled impulse-constraint LCP solver (2D, SI).
#include "tl09/lcp.hpp"
#include <algorithm>
#include <cmath>

namespace tl09
{
    double LcpWorld::totalMomentumX() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.x;
        return p;
    }
    double LcpWorld::totalMomentumY() const
    {
        double p = 0.0;
        for (const auto& b : bodies) if (!b.isStatic()) p += b.mass * b.vel.y;
        return p;
    }
    double LcpWorld::totalAngularMomentum() const
    {
        double L = 0.0;
        for (const auto& b : bodies)
        {
            if (b.isStatic()) continue;
            L += b.inertia * b.omega + b.mass * cross(b.pos, b.vel);
        }
        return L;
    }
    double LcpWorld::totalKineticEnergyJ() const
    {
        double e = 0.0;
        for (const auto& b : bodies) e += b.kineticEnergyJ();
        return e;
    }
    bool LcpWorld::stateFinite() const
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
            if (!finite(j.restLength) || !(j.maxForceN > 0.0) || !finite(j.maxForceN) || !(j.beta >= 0.0)) return false;
        }
        if (!finite(gravityY) || !finite(muDefault) || muDefault < 0.0 || !finite(restitutionDefault)
            || restitutionDefault < 0.0 || restitutionDefault > 1.0) return false;
        if (settings.iterations < 1 || settings.iterations > 100000) return false;
        return true;
    }

    bool LcpWorld::applyImpulseAtPoint(int bodyIndex, V2 impulseNs, V2 worldPoint)
    {
        if (bodyIndex < 0 || bodyIndex >= (int)bodies.size()) return false;
        if (!finite(impulseNs) || !finite(worldPoint)) return false;
        LcpBody& b = bodies[bodyIndex];
        if (b.isStatic()) return false;
        const V2 r = worldPoint - b.pos;
        b.vel += impulseNs * b.invMass;
        b.omega += b.invInertia * cross(r, impulseNs);
        return finite(b.vel) && finite(b.omega);
    }

    namespace
    {
        struct RowEnt { int body; int dof; double coeff; }; // dof: 0 vx, 1 vy, 2 omega
        struct Row
        {
            RowEnt ent[8];
            int n = 0;
            double b = 0.0;
            double lo = -1.0e300;
            double hi = 1.0e300;
            double lambda = 0.0;
            double diag = 0.0;
            int frictionPartner = -1; // normal row index for friction rows
            bool friction = false;
        };
        struct LcpContact
        {
            int a = -1;
            int b = -1;
            int plane = -1;
            V2 n;
            V2 point;
            double pen = 0.0;
            double mu = 0.0;
        };
        inline void addEntry(Row& r, int body, int dof, double coeff)
        {
            if (r.n < 8) { r.ent[r.n].body = body; r.ent[r.n].dof = dof; r.ent[r.n].coeff = coeff; ++r.n; }
        }
        inline void addPointRow(Row& r, int a, int b, V2 dir, V2 rA, V2 rB)
        {
            addEntry(r, a, 0, -dir.x);
            addEntry(r, a, 1, -dir.y);
            addEntry(r, a, 2, -cross(rA, dir));
            if (b >= 0)
            {
                addEntry(r, b, 0, dir.x);
                addEntry(r, b, 1, dir.y);
                addEntry(r, b, 2, cross(rB, dir));
            }
        }
        inline double rowApply(const Row& r, const std::vector<LcpBody>& bodies)
        {
            double v = 0.0;
            for (int k = 0; k < r.n; ++k)
            {
                const LcpBody& bd = bodies[r.ent[k].body];
                switch (r.ent[k].dof)
                {
                case 0: v += r.ent[k].coeff * bd.vel.x; break;
                case 1: v += r.ent[k].coeff * bd.vel.y; break;
                default: v += r.ent[k].coeff * bd.omega; break;
                }
            }
            return v;
        }
        inline void rowApplyImpulse(const Row& r, double lambda, std::vector<LcpBody>& bodies)
        {
            for (int k = 0; k < r.n; ++k)
            {
                LcpBody& bd = bodies[r.ent[k].body];
                const double j = r.ent[k].coeff * lambda;
                switch (r.ent[k].dof)
                {
                case 0: bd.vel.x += bd.invMass * j; break;
                case 1: bd.vel.y += bd.invMass * j; break;
                default: bd.omega += bd.invInertia * j; break;
                }
            }
        }
        inline double rowDot(const Row& x, const Row& y, const std::vector<LcpBody>& bodies)
        {
            double s = 0.0;
            for (int i = 0; i < x.n; ++i)
            {
                for (int k = 0; k < y.n; ++k)
                {
                    if (x.ent[i].body != y.ent[k].body) continue;
                    const LcpBody& bd = bodies[x.ent[i].body];
                    if (x.ent[i].dof == y.ent[k].dof)
                    {
                        const double inv = (x.ent[i].dof == 2) ? bd.invInertia : bd.invMass;
                        s += x.ent[i].coeff * y.ent[k].coeff * inv;
                    }
                }
            }
            return s;
        }
    }

    bool LcpWorld::step(double dt)
    {
        if (!std::isfinite(dt) || !(dt > 0.0) || !stateFinite())
        {
            lastStats = LcpStepStats{};
            lastStats.finite = false;
            return false;
        }
        const double keBefore = totalKineticEnergyJ();
        const double pxBefore = totalMomentumX();
        const double LBefore = totalAngularMomentum();

        // 1) gravity
        for (auto& b : bodies)
            if (!b.isStatic()) b.vel.y += gravityY * dt;

        // 2) contacts
        std::vector<LcpContact> contacts;
        for (int pi = 0; pi < (int)planes.size(); ++pi)
        {
            const V2 nn = normalized(planes[pi].normal);
            for (int bi = 0; bi < (int)bodies.size(); ++bi)
            {
                const auto& b = bodies[bi];
                if (b.isStatic()) continue;
                const double signedDist = dot(b.pos - planes[pi].point, nn) - b.radius;
                if (signedDist < 0.0)
                {
                    LcpContact c;
                    c.a = bi; c.b = -1; c.plane = pi;
                    c.n = -nn; // from A to B (plane)
                    c.point = b.pos - nn * b.radius;
                    c.pen = -signedDist;
                    c.mu = muDefault;
                    contacts.push_back(c);
                }
            }
        }
        for (int i = 0; i < (int)bodies.size(); ++i)
            for (int j = i + 1; j < (int)bodies.size(); ++j)
            {
                const auto& A = bodies[i];
                const auto& B = bodies[j];
                if (A.isStatic() && B.isStatic()) continue;
                const V2 d = B.pos - A.pos;
                const double dist = norm(d);
                const double rad = A.radius + B.radius;
                if (dist >= rad || !(dist > 1e-12)) continue;
                LcpContact c;
                c.a = i; c.b = j;
                c.n = d * (1.0 / dist);
                c.pen = rad - dist;
                c.point = A.pos + c.n * (A.radius - 0.5 * c.pen);
                c.mu = muDefault;
                contacts.push_back(c);
            }

        // 3) build rows
        std::vector<Row> rows;
        rows.reserve(contacts.size() * 2 + joints.size() + limits.size() * 2);
        std::vector<int> normalRowOf(contacts.size(), -1);
        std::vector<int> jointRowIdx(joints.size(), -1);
        for (size_t ci = 0; ci < contacts.size(); ++ci)
        {
            const auto& c = contacts[ci];
            const auto& A = bodies[c.a];
            const bool hasB = c.b >= 0;
            const V2 rA = c.point - A.pos;
            const V2 rB = hasB ? (c.point - bodies[c.b].pos) : V2(0.0, 0.0);
            const V2 vRel = (hasB ? bodies[c.b].pointVelocity(rB) : V2(0.0, 0.0)) - A.pointVelocity(rA);
            const double vn0 = dot(vRel, c.n);
            Row rn;
            addPointRow(rn, c.a, c.b, c.n, rA, rB);
            const double target = (vn0 < -settings.restitutionThreshold) ? (-restitutionDefault * vn0) : 0.0;
            rn.b = vn0 - target;
            rn.lo = 0.0;
            rn.hi = 1.0e300;
            normalRowOf[ci] = (int)rows.size();
            rows.push_back(rn);
            if (c.mu > 0.0)
            {
                const V2 t = perp(c.n);
                Row rt;
                addPointRow(rt, c.a, c.b, t, rA, rB);
                rt.b = dot(vRel, t);
                rt.friction = true;
                rt.frictionPartner = (int)rows.size() - 1;
                rt.lo = 0.0;
                rt.hi = 0.0;
                rows.push_back(rt);
            }
        }
        for (size_t jidx = 0; jidx < joints.size(); ++jidx)
        {
            auto& j = joints[jidx];
            const auto& A = bodies[j.a];
            const auto& B = bodies[j.b];
            const V2 pA = A.pos + j.anchorA;
            const V2 pB = B.pos + j.anchorB;
            V2 d = pB - pA;
            const double len = norm(d);
            if (!(len > 1e-12)) continue;
            const V2 n = d * (1.0 / len);
            const double C = len - j.restLength;
            const V2 rA = pA - A.pos;
            const V2 rB = pB - B.pos;
            const V2 vRel = B.pointVelocity(rB) - A.pointVelocity(rA);
            const double cdot = dot(vRel, n);
            Row r;
            addPointRow(r, j.a, j.b, n, rA, rB);
            r.b = cdot + j.beta * C / dt;
            const double maxImp = j.maxForceN * dt;
            r.lo = j.bilateral ? -maxImp : 0.0;
            r.hi = maxImp;
            jointRowIdx[jidx] = (int)rows.size();
            rows.push_back(r);
        }
        for (auto& lim : limits)
        {
            const auto& A = bodies[lim.a];
            const auto& B = bodies[lim.b];
            const double rel = wrapAngle(B.angle - A.angle);
            double viol = 0.0;
            double sign = 1.0;
            if (rel > lim.maxAngle) { viol = rel - lim.maxAngle; sign = 1.0; }
            else if (rel < lim.minAngle) { viol = lim.minAngle - rel; sign = -1.0; }
            if (viol == 0.0) continue;
            Row r;
            addEntry(r, lim.b, 2, sign);
            addEntry(r, lim.a, 2, -sign);
            r.b = sign * (B.omega - A.omega) + lim.beta * viol / dt;
            r.lo = -1.0e300;
            r.hi = 0.0;
            rows.push_back(r);
        }

        // 4) assemble A and PGS
        const int nRows = (int)rows.size();
        std::vector<double> A(static_cast<size_t>(nRows) * nRows, 0.0);
        for (int i = 0; i < nRows; ++i)
            for (int j = 0; j < nRows; ++j)
                A[(size_t)i * nRows + j] = rowDot(rows[i], rows[j], bodies);
        for (int i = 0; i < nRows; ++i)
        {
            rows[i].diag = A[(size_t)i * nRows + i];
            if (!(rows[i].diag > 1e-300) || !finite(rows[i].diag)) rows[i].diag = 1.0;
        }
        for (int it = 0; it < settings.iterations; ++it)
        {
            for (int i = 0; i < nRows; ++i)
            {
                Row& r = rows[i];
                double w = r.b;
                const double* Ai = &A[(size_t)i * nRows];
                for (int j = 0; j < nRows; ++j) w += Ai[j] * rows[j].lambda;
                if (r.friction)
                {
                    const int partner = r.frictionPartner;
                    const double mu = muDefault;
                    const double maxF = mu * std::max(0.0, rows[partner].lambda);
                    r.lo = -maxF;
                    r.hi = maxF;
                }
                const double candidate = r.lambda - w / r.diag;
                const double clamped = clampd(candidate, r.lo, r.hi);
                r.lambda = clamped;
            }
        }
        // complementarity residual
        double residual = 0.0;
        for (int i = 0; i < nRows; ++i)
        {
            const Row& r = rows[i];
            double w = r.b;
            const double* Ai = &A[(size_t)i * nRows];
            for (int j = 0; j < nRows; ++j) w += Ai[j] * rows[j].lambda;
            const double candidate = clampd(r.lambda - w / r.diag, r.lo, r.hi);
            residual = std::max(residual, std::fabs(r.lambda - candidate));
        }

        // 5) apply impulses
        double maxRatio = 0.0;
        bool clampedAny = false;
        for (int i = 0; i < nRows; ++i)
        {
            rowApplyImpulse(rows[i], rows[i].lambda, bodies);
        }
        double jointImpulse = 0.0;
        for (size_t jidx = 0; jidx < joints.size(); ++jidx)
        {
            const int rowIdx = jointRowIdx[jidx];
            if (rowIdx >= 0)
            {
                const double maxImp = joints[jidx].maxForceN * dt;
                const double ratio = std::fabs(rows[rowIdx].lambda) / maxImp;
                maxRatio = std::max(maxRatio, ratio);
                jointImpulse += std::fabs(rows[rowIdx].lambda);
                if (ratio >= 1.0 - 1e-12) clampedAny = true;
            }
        }

        // 6) integrate positions
        for (auto& b : bodies)
        {
            if (b.isStatic()) continue;
            b.pos += b.vel * dt;
            b.angle += b.omega * dt;
        }

        // 7) position correction
        if (settings.positionCorrection)
        {
            for (auto& c : contacts)
            {
                LcpBody& A = bodies[c.a];
                const bool hasB = c.b >= 0;
                LcpBody& B = hasB ? bodies[c.b] : bodies[c.a];
                double penNow = 0.0;
                if (!hasB)
                {
                    const V2 nn = normalized(planes[c.plane].normal);
                    penNow = -(dot(A.pos - planes[c.plane].point, nn) - A.radius);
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
                LcpBody& A = bodies[lim.a];
                LcpBody& B = bodies[lim.b];
                const double rel = wrapAngle(B.angle - A.angle);
                double viol = 0.0;
                if (rel > lim.maxAngle) viol = rel - lim.maxAngle;
                else if (rel < lim.minAngle) viol = rel - lim.minAngle;
                if (viol != 0.0)
                {
                    const double k = A.invInertia + B.invInertia;
                    if (k > 1e-300)
                    {
                        A.angle += viol * lim.beta * A.invInertia / k;
                        B.angle -= viol * lim.beta * B.invInertia / k;
                    }
                }
            }
        }

        // 8) stats
        lastStats.contacts = (int)contacts.size();
        lastStats.rows = nRows;
        double maxPen = 0.0;
        for (const auto& c : contacts) maxPen = std::max(maxPen, c.pen);
        lastStats.maxPenetrationM = maxPen;
        lastStats.complementarityResidual = residual;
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
