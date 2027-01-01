// Laboratory adapter only. No UE, no claim of a native kinematics schema.
// Kinematics are encoded explicitly for one planar body, with no spin.
#include "rune_engine.hpp"
#include "tl09/si.hpp"
#include "uct.hpp"
#include "persist_store.hpp"
#include "world_remote.hpp"
#include "check.hpp"
#include <sstream>
#include <iomanip>
#include <cmath>
static bool near(double x,double y){return std::isfinite(x)&&std::abs(x-y)<1e-8;}
int main(){
    need(std::filesystem::create_directory("singlecast"),"new scratch directory");
    const int id=rune::FindRune("Raidho");need(id>=0,"canonical Raidho");
    double resonance=10; rune::FieldState f;auto cast=rune::ApplyChain(f,{{id,1.}},resonance);
    check(cast.accepted&&near(resonance,11)&&near(f.vx,10)&&!f.vy&&!f.vz,"B01","Raidho, dv=(10,0,0) m/s, R=11");
    tl09::SiWorld sw;tl09::SiBody player;player.mass=80;player.invMass=1./player.mass;player.radius=.4;
    sw.gravityY=0;sw.bodies.push_back(player);tl09::V2 impulse(player.mass*f.vx,player.mass*f.vy);
    bool ok=sw.applyImpulseAtPoint(0,impulse,player.pos);
    check(ok&&near(sw.totalMomentumX(),800)&&near(sw.totalKineticEnergyJ(),4000)&&near(sw.bodies[0].omega,0),"B02","09 planar body 80kg, COM, 800 Ns, 4000 J");
    uct::State s; s.mass_kg=player.mass;s.internal_energy_J=100;s.temperature_K=300;s.volume_m3=.08;
    for(int i=0;i<3;i++)s.inertia_kgm2.m[i][i]=1;
    uct::Exchange ex;ex.kind=uct::ExchangeKind::Source;ex.momentum_kgms={impulse.x,impulse.y,0};
    uct::Ledger ledger;std::string code;
    ok=uct::apply_exchange(s,ex,ledger,code);
    check(ok&&near(s.momentum_kgms.x,sw.totalMomentumX())&&near(ledger.kinetic_in_J,sw.totalKineticEnergyJ())
        &&ledger.energy_in_J==0&&s.internal_energy_J==100,"B03","A mechanical channel matches 09, U unchanged");
    w7::WorldRegions wr(17);w7::WorldObject o;o.id=42;o.region=3;o.qty=1;
    need(wr.add_object(o),"07");auto old=wr.canonical();
    check(wr.deactivate(3)&&wr.remote_object_count()==1&&wr.activate(3)&&wr.live_object_count()==1&&wr.canonical()==old,"B04","07 region round trip (identity only)");
    h6::MutableWorld world("audit","lab");h6::Body body;body.id="player42";body.owner=h6::owner_index("Systems");
    body.mass_kg=s.mass_kg;body.internal_energy_J=s.internal_energy_J;body.temperature_K=s.temperature_K;
    std::ostringstream aux;aux<<std::setprecision(17)<<"X1 player42 "<<s.momentum_kgms.x<<" "<<resonance;
    bool dup=false;
    need(world.BeginTransaction()&&world.SetReplay(1,"cast42",&dup)&&!dup&&world.UpsertBody(body)
        &&world.SetOwnerPart(body.owner,aux.str())&&world.CommitTransaction(),"06 commit");
    auto c=world.Capture();need(c.ok(),"capture");
    {h6::FileStore disk("singlecast");auto r=disk.commit(*c.snapshot,h6::serialize_snapshot(*c.snapshot).payload);need(r.ok(),"publish");}
    auto loaded=h6::FileStore("singlecast").load();std::string why;
    check(loaded.status==h6::LoadStatus::Ok&&h6::state_equal(loaded.state,world.CommittedCopy(),why),"B05","06 full snapshot, reopen, compare");
    need(loaded.ok(),"load");
    std::istringstream part(loaded.state.owner_parts[body.owner]);std::string version,idRead;double p=0,r=0;
    part>>version>>idRead>>p>>r;
    need(bool(part)&&version=="X1"&&idRead==body.id,"extension");
    const auto& b=loaded.state.bodies.at(idRead);tl09::SiBody hydrated;
    hydrated.mass=b.mass_kg;hydrated.invMass=1./b.mass_kg;hydrated.vel.x=p/b.mass_kg;
    check(near(hydrated.vel.x,10)&&near(hydrated.kineticEnergyJ(),4000)&&near(r,11)&&b.internal_energy_J==100,
          "B06","via explicit test-only Systems/X1 extension, recovered v=10m/s, KE=4000J, U=100J");
    h6::MutableWorld resumed(loaded.state);
    need(resumed.BeginTransaction(),"resume");dup=false;ok=resumed.SetReplay(1,"cast42",&dup);resumed.Rollback();
    check(ok&&dup&&h6::state_equal(loaded.state,resumed.CommittedCopy(),why),"B07","replayed cast blocked before impulse, rolled back empty transaction");
    return report();
}
