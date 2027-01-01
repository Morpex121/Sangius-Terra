// Test-only contract. Isolated 0.5 kg parcel, no volume work. Constant pV offset
// ignored, so dU=dH. No other rune channels are converted to SI or persisted here.
#include "rune_engine.hpp"
#include "multiphysics.hpp"
#include "persist_store.hpp"
#include "check.hpp"
#include <cmath>
static bool near(double a,double b){return std::isfinite(a)&&std::abs(a-b)<1e-8;}
int main(int argc,char**argv){
    if(argc!=2)return 2;
    const auto water=mp::make_materials().at("Water");
    double mass=.5;
    if(std::string(argv[1])=="save"){
        need(std::filesystem::create_directory("water"),"empty workspace");
        double r=10; rune::FieldState f;f.ch[rune::Ch_temperature]=263;
        auto cast=rune::ApplyChain(f,{{rune::FindRune("Fehu"),1.}},r);
        const double T=f.ch[rune::Ch_temperature];
        check(cast.accepted&&near(T,363)&&near(r,11),"P01","Fehu thermal channel, 263 K -> 363 K");
        const double start=mass*mp::phase_enthalpy(water,263),end=mass*mp::phase_enthalpy(water,T);
        const double required=mass*(10*2217.+350016.+90*4217.);
        check(near(end-start,required)&&near(required,375858)&&near(mp::phase_temperature(water,end/mass),363),
              "P02","0.5 kg Water, external heat required 375858 J including fusion");
        const double hm=mp::phase_enthalpy(water,273)+.5*water.L_fusion;
        const double mid=mp::phase_temperature(water,hm);
        check(near(mid,273)&&near(hm-mp::phase_enthalpy(water,mid),175008),"P03","T alone cannot reconstruct 50% melt, missing 175008 J/kg");
        h6::Body b;b.owner=h6::owner_index("Systems");b.id="parcel";b.mass_kg=mass;b.internal_energy_J=end;
        b.temperature_K=T;b.solid_fraction=0;b.composition={{"Water",mass}};
        h6::MutableWorld w;bool dup=false;
        need(w.BeginTransaction()&&w.SetReplay(1,"heat1",&dup)&&!dup&&w.UpsertBody(b)&&w.CommitTransaction(),"txn");
        auto c=w.Capture();need(c.ok(),"capture");auto enc=h6::serialize_snapshot(*c.snapshot);
        check(enc.ok&&h6::FileStore("water").commit(*c.snapshot,enc.payload).ok(),"P04","published parcel");
    }else if(std::string(argv[1])=="load"){
        auto l=h6::FileStore("water").load();need(l.status==h6::LoadStatus::Ok,"load");
        auto b=l.state.bodies.at("parcel");
        check(b.mass_kg==mass&&b.composition.size()==1&&b.composition[0].first=="Water"&&b.composition[0].second==mass&&
              near(b.internal_energy_J-mass*2217*263,375858)&&near(b.solid_fraction,0)&&
              near(mp::phase_temperature(water,b.internal_energy_J/mass),363)&&near(b.temperature_K,363),"P05","new process recovers U, T, mass and composition");
        h6::MutableWorld w(l.state);bool dup=false;need(w.BeginTransaction(),"resume");bool ok=w.SetReplay(1,"heat1",&dup);w.Rollback();
        check(ok&&dup,"P06","repeated thermal event rejected by adapter");
    }else return 2;
    return report();
}
