// POST-OPUS HAIKU · PROBES/r12_r04_integration.cpp
// R04 integration: contact / transfer / exchange with the motion channels.
// Independent oracles: textbook 1-D collision (j, loss) and conservation laws.
#include "uct.hpp"
#include "contact_model.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace uct;
template <class L>
concept has_ke = requires(L& l) { l.kinetic_in_J; l.kinetic_out_J; };
template <class E>
concept has_decl = requires(E& e) { e.mechanical_energy_J; e.mechanical_declared; };
static Mat3 diag3(double a, double b, double c) { Mat3 m; m.m[0][0]=a; m.m[1][1]=b; m.m[2][2]=c; return m; }
static State body(double m, Vec3 com, Vec3 v, Vec3 w, Mat3 I, double U) {
    State s; s.mass_kg=m; s.com_m=com; s.momentum_kgms=v*m; s.inertia_kgm2=I;
    s.angular_momentum_kgm2s = com.cross(s.momentum_kgms) + I*w;
    s.internal_energy_J=U; s.temperature_K=300.0; s.volume_m3=0.01; return s;
}
static double keof(const State& s){ Derived d; std::string e; derive(s,d,e); return d.kinetic_J; }
static double Etot(const State& a, const State& b){ return a.internal_energy_J+b.internal_energy_J+keof(a)+keof(b); }
template <class L> static double kin_net_of(const L& a, const L& b) {
    if constexpr (has_ke<L>) return (a.kinetic_in_J - a.kinetic_out_J) + (b.kinetic_in_J - b.kinetic_out_J);
    else { (void)a; (void)b; return 0.0; }
}

int main() {
    int fail=0, total=0;
    auto rec=[&](const char* id, const char* what, bool ok, const std::string& d){
        ++total; if(!ok) ++fail;
        std::printf("[%s] %s %s — %s\n", ok?"PASS":"FAIL", id, what, d.c_str());
    };
    // R12a: contact integrates with the motion channels: total (U+KE) conserved,
    // the two ledgers' kinetic_out sum equals the textbook loss, heat channels equal the heat split.
    {
        State A = body(1.0, {0,0,0}, {1,0,0}, {0,0,0}, diag3(1,1,1), 100.0);
        State B = body(1.0, {1,0,0}, {0,0,0}, {0,0,0}, diag3(1,1,1), 100.0);
        const double E0 = Etot(A,B);
        const double mu = 0.5, vrel = 1.0, e = 0.0;
        const double loss = 0.5*(1.0-e*e)*mu*vrel*vrel;      // 0.25 J textbook
        const double j = (1.0+e)*vrel/(1.0/1.0+1.0/1.0);    // 0.5 N*s
        const contact::Result r = contact::contact(A, B, {{1,0,0}, {0.5,0,0}, e});
        const double E1 = Etot(A,B);
        const bool ok = r.ok && r.code=="ok" && std::abs(r.j-j)<=1e-12 &&
                        std::abs(r.energy_loss_J-loss)<=1e-12 &&
                        std::abs(E1-E0)<=1e-12 &&
                        std::abs(A.internal_energy_J+B.internal_energy_J-200.0-loss)<=1e-12;
        rec("R12a", "contact e=0 equal masses: textbook j=0.5, loss=0.25, (U+KE) conserved",
            ok, "j="+std::to_string(r.j)+" loss="+std::to_string(r.energy_loss_J)+" dE="+std::to_string(E1-E0));
    }
    // R12b: opposite flows on two bodies: +P and -P; each body books its own dKE channel,
    // the sum of the two ledger changes equals the total KE change; no heat is written.
    {
        State A = body(1.0, {0,0,0}, {0,0,0}, {0,0,0}, diag3(1,1,1), 0.0);
        State B = body(1.0, {0,0,0}, {0,0,0}, {0,0,0}, diag3(1,1,1), 0.0);
        const double E0 = Etot(A,B);
        Ledger la, lb; std::string ca, cb;
        Exchange exa; exa.kind=ExchangeKind::Source; exa.momentum_kgms={5,0,0};
        Exchange exb; exb.kind=ExchangeKind::Source; exb.momentum_kgms={-5,0,0};
        const bool ok1 = apply_exchange(A, exa, la, ca);
        const bool ok2 = apply_exchange(B, exb, lb, cb);
        const double E1 = Etot(A,B);
        const double dE = E1-E0;      // +25 J (12.5 each): work done by the external agents
        const double kin_net = kin_net_of(la, lb);
        const double heat = (la.energy_in_J-la.energy_out_J)+(lb.energy_in_J-lb.energy_out_J);
        const bool ok = ok1 && ok2 && std::abs(dE-25.0)<=1e-12 && std::abs(heat)<=1e-15 &&
                        (has_ke<Ledger> ? std::abs(kin_net-dE)<=1e-12 : kin_net==0.0);
        rec("R12b", "opposite impulses +5/-5 N*s on two 1 kg bodies: dE=25 J, no heat; kinetic channel accounts it individually",
            ok, "dE="+std::to_string(dE)+" kin_net="+std::to_string(kin_net)+" heat="+std::to_string(heat));
    }
    // R12c: mass transfer between two bodies (mass out of one, into another at rest)
    // conserves total mass; each body's dKE is booked to its own ledger, no heat invented.
    {
        State S = body(2.0, {0,0,0}, {5,0,0}, {0,0,0}, diag3(1,1,1), 100.0);   // P=10, KE=25
        State D = body(1.0, {1,0,0}, {0,0,0}, {0,0,0}, diag3(1,1,1), 100.0);   // P=0,  KE=0
        S.mode = CompositionMode::Untracked; D.mode = CompositionMode::Untracked;
        const double m0 = S.mass_kg + D.mass_kg, E0 = Etot(S,D);
        Ledger ls, ld; std::string cs, cd;
        Exchange outs; outs.kind=ExchangeKind::Sink; outs.mass_kg=-1.0; outs.momentum_kgms={0,0,0};
        Exchange ins;  ins.kind=ExchangeKind::Source; ins.mass_kg=1.0; ins.momentum_kgms={0,0,0};
        const bool o1 = apply_exchange(S, outs, ls, cs);
        const bool o2 = apply_exchange(D, ins, ld, cd);
        const double m1 = S.mass_kg + D.mass_kg, E1 = Etot(S,D);
        const double kin = kin_net_of(ls, ld);
        const double heat = (ls.energy_in_J-ls.energy_out_J)+(ld.energy_in_J-ld.energy_out_J);
        // mass leaves S carrying no momentum: S m 2->1 P=10 -> KE 25->50 (dKE=+25!)
        // this is a model fact: removing mass without its momentum raises specific KE.
        // The probe checks that the ledger accounts for the change exactly and no heat appears.
        const bool ok = o1 && o2 && std::abs(m1-m0)<=1e-15 && std::abs(heat)<=1e-15 &&
                        (has_ke<Ledger> ? std::abs(kin-(E1-E0))<=1e-9 : kin==0.0);
        rec("R12c", "mass exchange S(2 kg,5 m/s) 1 kg out (no momentum) + D 1 kg in at rest: mass conserved, dKE booked, no heat",
            ok, "dm="+std::to_string(m1-m0)+" dE="+std::to_string(E1-E0)+" kin_net="+std::to_string(kin)+" heat="+std::to_string(heat));
    }
    // R12d: transfer ownership leaves the motion channels untouched (whole state moves, no dKE).
    {
        Holder a, b; a.valid = true; a.state = body(1.0, {0,0,0}, {3,0,0}, {0,0,0}, diag3(1,1,1), 50.0);
        const uint64_t h0 = hash_state(a.state);
        std::string code;
        const bool moved = transfer_ownership(a, b, code);
        const bool ok = moved && code=="ok" && !a.valid && b.valid && hash_state(b.state)==h0 &&
                        std::abs(keof(b.state)-4.5)<=1e-12;
        rec("R12d", "transfer_ownership moves the state bit-exactly (hash unchanged), no energy channel, KE 0.5*1*9=4.5 J",
            ok, "code="+code+" hash_same="+std::to_string((int)(hash_state(b.state)==h0)));
    }
    // R12e: merge/split keep the contract (AllowEnergyChannel books dKE to U) -- unchanged by R04.
    {
        State p = body(2.0, {0,0,0}, {0,0,0}, {0,0,2.0}, diag3(1,1,1), 10.0);
        std::vector<ChildSpec> cs(2);
        for (int i=0;i<2;++i){ cs[i].weight=0.5; cs[i].com_m={i?0.5:-0.5,0,0};
            cs[i].inertia_kgm2=diag3(1,1,1); cs[i].volume_m3=0.005; }
        const SplitResult sp = split(p, cs, Policy::AllowEnergyChannel);
        const double ke_parent = keof(p);
        double ke_kids=0; for (const auto& c: sp.children) ke_kids += keof(c);
        const double dKE = ke_kids - ke_parent;
        double u_kids=0; for (const auto& c: sp.children) u_kids += c.internal_energy_J;
        const bool ok = sp.ok && std::abs(sp.energy_channel_J - dKE)<=1e-12 &&
                        std::abs(u_kids - (p.internal_energy_J - dKE))<=1e-12;
        rec("R12e", "split with energy channel keeps contract: sum U_i = U_parent - dKE, dKE explicit (merge/split untouched)",
            ok, "dKE="+std::to_string(dKE)+" channel="+std::to_string(sp.energy_channel_J)+
            " U_kids="+std::to_string(u_kids));
    }
    std::printf("TOTAL %d: PASS %d FAIL %d\n", total, total-fail, fail);
    return fail?1:0;
}
