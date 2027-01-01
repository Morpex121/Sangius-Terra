#include "uct.hpp"
#include "check.hpp"
#include <cmath>
#include <limits>
using namespace uct;
using std::to_string;
static State make_body(){
    State s; s.mass_kg=1;s.internal_energy_J=100;s.temperature_K=300;s.volume_m3=1;
    s.state_id=1; for(int i=0;i<3;++i)s.inertia_kgm2.m[i][i]=1;
    return s;
}
template<class X> static void energy(){
    constexpr bool B=requires(X e){e.mechanical_declared;e.mechanical_energy_J;};
    std::string err;X ex;ex.kind=ExchangeKind::Source;ex.momentum_kgms={10,0,0};
    Ledger l;auto s=make_body();bool ok=apply_exchange(s,ex,l,err);
    check(B?(!ok&&l.events==0&&s.momentum_kgms.x==0):(ok&&l.kinetic_in_J==50&&s.internal_energy_J==100),"C06",std::string(B?"B":"A")+" no declared work, 10Ns, "+err+" KE_in="+to_string(l.kinetic_in_J));
    if constexpr(B){ex.mechanical_declared=true;ex.mechanical_energy_J=50;}
    Ledger k;s=make_body();ok=apply_exchange(s,ex,k,err);
    check(ok&&k.kinetic_in_J==50&&k.energy_in_J==0&&s.internal_energy_J==100,"C07","10Ns -> 50J, heat unchanged");
    Ledger h;X d;d.kind=ExchangeKind::Source;d.momentum_kgms={1e-4,0,0};s=make_body();s.momentum_kgms={1e6,0,0};
    ok=apply_exchange(s,d,h,err);
    std::cout<<"INFO C-SCALE 1kg p0=1e6 dp=1e-4, undeclared accepted="<<ok<<" delta_K_J="<<h.kinetic_in_J<<"\n";
}
int main(){
    Mat3 a=Mat3::zero(),inv; Vec3 r;int rank=-1;
    a.m[0][0]=a.m[1][1]=a.m[0][1]=a.m[1][0]=1;a.m[2][2]=2;
    bool ok=pseudo_inverse_sym(a,1e-12,inv,r,rank);
    double maxe=0;
    for(int i=0;i<3;i++)for(int j=0;j<3;j++){
        double v=0;for(int u=0;u<3;u++)for(int k=0;k<3;k++)v+=a.m[i][u]*inv.m[u][k]*a.m[k][j];
        maxe=std::max(maxe,std::abs(v-a.m[i][j]));ok=ok&&std::isfinite(v);
    }
    check(ok&&rank==2&&maxe<1e-12,"C01","non-diagonal PSD, A A+ A = A, rank="+to_string(rank));
    ok=pseudo_inverse_sym(a,-1e-12,inv,r,rank);
    check(!ok,"C02","negative tolerance accepted="+to_string(ok));
    a.m[0][0]=std::numeric_limits<double>::quiet_NaN();ok=pseudo_inverse_sym(a,1e-12,inv,r,rank);
    check(!ok,"C03","NaN matrix accepted="+to_string(ok));
    ThermalModel tm{10,300};double T=-1,U=-1;std::string err;
    bool f=temperature_from_energy(tm,1,0,T,&err);ok=energy_from_temperature(tm,1,T,U,&err);
    check(f&&ok&&T==300&&U==0,"C04","U=0 -> T="+to_string(T)+" inverse="+to_string(ok)+" "+err);
    auto s=make_body(),t=s;s.mode=CompositionMode::Untracked;t.mode=CompositionMode::Unknown;
    Exchange e;e.kind=ExchangeKind::Source;e.mass_kg=1;Ledger l,m;
    bool same=hash_state(s)==hash_state(t);
    bool first=apply_exchange(s,e,l,err),second=apply_exchange(t,e,m,err);
    check(!same||first==second,"C05","full replay fingerprint? equal="+to_string(same)+" mass exchange accepted="+to_string(first)+"/"+to_string(second));
    energy<Exchange>();return report();
}
