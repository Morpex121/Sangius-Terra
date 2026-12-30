// Portable regression tests for the same headers as GameEditor. No UE assets.
#include "World/TerraExactWindow.h"
#include "World/TerraCellIndex.h"
#include "World/TerraWakeCascade.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>
#include <random>
#include <thread>
#include <array>
namespace TA=TerraActivity;
using Clock=std::chrono::steady_clock;
static double micros(Clock::time_point Start) { return std::chrono::duration<double,std::micro>(Clock::now()-Start).count(); }
struct Body {double x=0,y=0,z=0;bool live=false;};
static double d2(Body a,Body b)
{
    return (a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z);
}
int main()
{
    std::mt19937_64 rnd(31337);
    TA::FCellIndex idx;
    idx.Reset(32.);
    std::array<Body,64> p;
    for(int k=0;k<1000000;k++)
    {
        if(k%20000==0) { idx.Reset(32.);p={}; }
        const int i=int(rnd()%64);
        auto point=[&](){return Body{double(int(rnd()%401)-200),double(int(rnd()%100)-50),double(int(rnd()%129)-64),true};};
        if(k%11==0) { idx.Remove(i);p[i].live=false; }
        else { p[i]=point();assert(idx.Upsert(i,p[i].x,p[i].y,p[i].z)); }
        auto q=point();double r=k%5000?double(rnd()%32):1.e18;
        uint64_t a=0,b=0;
        for(int j=0;j<64;j++)if(p[j].live&&d2(q,p[j])<=r*r)a|=uint64_t(1)<<j;
        auto visit=[&](int j){assert(p[j].live);if(d2(q,p[j])<=r*r)b|=uint64_t(1)<<j;};
        if(!idx.Query(q.x,q.y,q.z,r,visit))for(int j=0;j<64;j++)if(p[j].live)visit(j);
        assert(a==b);
    }
    assert(!idx.Upsert(7,NAN,0.,0.) && !idx.Upsert(5,1.e250,0.,0.));
    assert(!idx.Query(1.e260,0.,0.,1.,[](int){}));
    std::printf("PASS sparse_oracle=1000000\n");
    double exact=0.,sort=0.;
    for(int t=0;t<4096;t++)
    {
        TA::FWindow<2048> h;
        assert(!h.Add(NAN)&&!h.Add(INFINITY)&&!h.Add(-1));
        const int n=1+t%2048;
        std::vector<float> v;
        for(int j=0;j<n;j++)
            v.push_back(j%97==0 ? 1.e21f : j%7==0 ? 33.3f : float(rnd()%200000)*.001f);
        const int rank=int(std::ceil(.95f*n))-1;
        auto before=Clock::now();
        for(float x:v)assert(h.Add(x));
        const float got=h.Select(rank);
        exact+=micros(before);
        before=Clock::now();
        std::sort(v.begin(),v.end());
        sort+=micros(before);
        assert(got==v[rank]);
    }
    std::printf("PASS windows=4096 max_error_ms=0 selection_us=%.4f sort_us=%.4f\n",exact/4096,sort/4096);
    std::array<std::vector<int>,4> incoming;
    std::vector<std::thread> producers;
    for(int i=0;i<4;i++) producers.emplace_back([&,i]{
        for(int n=0;n<250000;n++)incoming[i].push_back((i+n)%256);
    });
    for(auto& th:producers) th.join();
    for(unsigned cap:{0,1,2,3,64,512})
    {
        for(int epoch=1;epoch<=2;epoch++)
        {
            TA::FCascade g(cap,epoch);g.Resize(513);
            for(int i=0;i<511;i++) {g.Connect(i,i);g.Connect(i,(i+1)%512);g.Connect(i,(i+2)%512);}
            g.Connect(511,0);
            for(int i=0;i<4;i++)for(auto j:incoming[i])assert(g.Request(j,1u<<i,epoch));
            assert(!g.Request(512,255,epoch-1));
            int rounds=0;while(g.Backlog()){g.Drain(7);assert(++rounds<4096);}
            for(int i=0;i<512;i++)assert(g.Mask(i)==15);
            assert(!g.Mask(512));
        }
    }
    std::printf("PASS producers=4 requests=1000000 epochs=2 capacities=6\n");
    std::printf("layout,bodies,churn_percent,maint_us,query_us,dense_us,visited\n");
    for(int shape=0;shape<3;shape++)for(int n:{8192,131072})for(int churn:{0,1,10,100})
    {
        std::vector<Body> pts(n);
        auto point=[&](){const auto val=[&](double scale){return (double(rnd()%20001)-10000)*scale;};
            return Body{val(shape==1?.001:1.),val(shape? .001:1.),val(.01),true};};
        idx.Reset(100.);
        for(int i=0;i<n;++i){auto& a=pts[i];a=point();assert(idx.Upsert(i,a.x,a.y,a.z));}
        double up=0.,qs=0.,ds=0.;long long cnt=0;
        for(int t=0;t<6;t++)
        {
            auto start=Clock::now();
            for(int i=0;i<int(int64_t(n)*churn/100);++i){auto& a=pts[i];a=point();assert(idx.Upsert(i,a.x,a.y,a.z));}
            up+=micros(start);
            const Body q{double(10*t),0.,0.,true};
            using Result=std::vector<std::pair<double,int>>;
            Result fast,all;
            auto add=[&](Result& to,int j){double d=d2(q,pts[j]);if(d<=10000)to.emplace_back(d,j);};
            auto top=[](Result& v){auto k=std::min(v.size(),size_t(64));std::partial_sort(v.begin(),v.begin()+k,v.end());v.resize(k);};
            start=Clock::now();
            if(!idx.Query(q.x,q.y,q.z,100.,[&](int j){++cnt;add(fast,j);}))for(int j=0;j<n;j++){++cnt;add(fast,j);}
            top(fast);qs+=micros(start);start=Clock::now();
            for(int j=0;j<n;j++)add(all,j);top(all);ds+=micros(start);assert(fast==all);
        }
        std::printf("%d,%d,%d,%.5f,%.5f,%.5f,%lld\n",shape,n,churn,up/6,qs/6,ds/6,cnt/6);
    }
}
