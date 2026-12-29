// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate F: full-path measurements (3 sizes, densities,
// mixed materials, single/controlled multithread, stage costs). CPU-only offline.
#include "vp_common.hpp"
#include "vp_simd.hpp"
#include <atomic>
#include <functional>
#include <immintrin.h>
#include <thread>
using namespace avp;
static constexpr int kSamples = 20, kWarmup = 5;
static constexpr double PI = 3.14159265358979323846;

// ---- thermal grid (periodic 1D diffusion-like update) ----
static Stats e2e_thermal(int N, int steps, int threads, bool f32) {
    std::vector<double> T(N), Tn(N);
    std::vector<float> F(N), Fn(N);
    for (int i = 0; i < N; ++i) { double v = 293.0 + std::sin(2*PI*i/N); T[i] = v; F[i] = float(v); }
    const double alpha = 0.002, dt = 1.0/60.0; const float af = float(alpha), dtf = float(dt);
    return measure_impl([&](uint64_t) {
        if (!f32) {
            if (threads <= 1) {
                for (int s = 0; s < steps; ++s) {
                    for (int i = 0; i < N; ++i) { int l=(i-1+N)%N, r=(i+1)%N; Tn[i] = T[i] + alpha*dt*(T[l]-2*T[i]+T[r]); }
                    T.swap(Tn);
                }
            } else {
                std::vector<int> lo(threads), hi(threads); for (int t=0;t<threads;++t){ lo[t]=int((long long)N*t/threads); hi[t]=int((long long)N*(t+1)/threads); }
                for (int s = 0; s < steps; ++s) {
                    std::vector<std::thread> th;
                    for (int t=0;t<threads;++t) th.emplace_back([&,t]{ for (int i=lo[t];i<hi[t];++i){ int l=(i-1+N)%N, r=(i+1)%N; Tn[i]=T[i]+alpha*dt*(T[l]-2*T[i]+T[r]); } });
                    for (auto& x : th) x.join(); T.swap(Tn);
                }
            }
        } else {
            if (threads <= 1) {
                for (int s = 0; s < steps; ++s) {
                    for (int i = 0; i < N; ++i) { int l=(i-1+N)%N, r=(i+1)%N; Fn[i] = F[i] + af*dtf*(F[l]-2.0f*F[i]+F[r]); }
                    F.swap(Fn);
                }
            } else {
                std::vector<int> lo(threads), hi(threads); for (int t=0;t<threads;++t){ lo[t]=int((long long)N*t/threads); hi[t]=int((long long)N*(t+1)/threads); }
                for (int s = 0; s < steps; ++s) {
                    std::vector<std::thread> th;
                    for (int t=0;t<threads;++t) th.emplace_back([&,t]{ for (int i=lo[t];i<hi[t];++i){ int l=(i-1+N)%N, r=(i+1)%N; Fn[i]=F[i]+af*dtf*(F[l]-2.0f*F[i]+F[r]); } });
                    for (auto& x : th) x.join(); F.swap(Fn);
                }
            }
        }
        double chk = f32 ? double(F[0]) : T[0];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)steps, kSamples, kWarmup);
}

// ---- gravity central scalar / explicit AVX2 ----
static Stats e2e_gravity(int N, int reps, bool avx2, bool f32) {
    std::vector<double> px(N), py(N), pz(N), vx(N), vy(N), vz(N);
    for (int i = 0; i < N; ++i) { double a = 2*PI*i/N, r = 20.0 + 0.5*(i % 11), vv = std::sqrt(500.0/r); px[i]=r*std::cos(a); py[i]=r*std::sin(a); pz[i]=0.1*(i%7); vx[i]=-vv*std::sin(a); vy[i]=vv*std::cos(a); vz[i]=0; }
    if (!avx2) {
        if (f32) {
            std::vector<float> fx(N), fy(N), fz(N), fvx(N), fvy(N), fvz(N);
            for (int i=0;i<N;++i){ fx[i]=float(px[i]);fy[i]=float(py[i]);fz[i]=float(pz[i]);fvx[i]=float(vx[i]);fvy[i]=float(vy[i]);fvz[i]=float(vz[i]); }
            return measure_impl([&](uint64_t){ for (int r=0;r<reps;++r) for(int i=0;i<N;++i){ float x=fx[i],y=fy[i],z=fz[i], r2=x*x+y*y+z*z, inv=1.0f/std::sqrt(r2), f=-500.0f*inv*inv*inv, dt=0.01f; fvx[i]+=x*f*dt; fvy[i]+=y*f*dt; fvz[i]+=z*f*dt; fx[i]+=fvx[i]*dt; fy[i]+=fvy[i]*dt; fz[i]+=fvz[i]*dt; } float chk=fx[0]+fvy[0]; return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
        }
        return measure_impl([&](uint64_t){ for (int r=0;r<reps;++r) for(int i=0;i<N;++i){ double x=px[i],y=py[i],z=pz[i], r2=x*x+y*y+z*z, inv=1.0/std::sqrt(r2), f=-500.0*inv*inv*inv, dt=0.01; vx[i]+=x*f*dt; vy[i]+=y*f*dt; vz[i]+=z*f*dt; px[i]+=vx[i]*dt; py[i]+=vy[i]*dt; pz[i]+=vz[i]*dt; } double chk=px[0]+vy[0]; return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
    }
#if defined(__AVX2__)
    std::vector<float> fx(N), fy(N), fz(N), fvx(N), fvy(N), fvz(N);
    for (int i=0;i<N;++i){ fx[i]=float(px[i]);fy[i]=float(py[i]);fz[i]=float(pz[i]);fvx[i]=float(vx[i]);fvy[i]=float(vy[i]);fvz[i]=float(vz[i]); }
    return measure_impl([&](uint64_t){
        const float mu=500.0f, dt=0.01f; __m256 vmu=_mm256_set1_ps(mu), vdt=_mm256_set1_ps(dt), half=_mm256_set1_ps(0.5f), onehalf=_mm256_set1_ps(1.5f);
        for (int r=0;r<reps;++r) { int i=0; for (; i+8<=N; i+=8) { __m256 x=_mm256_loadu_ps(&fx[i]), y=_mm256_loadu_ps(&fy[i]), z=_mm256_loadu_ps(&fz[i]);
            __m256 r2=_mm256_fmadd_ps(x,x,_mm256_fmadd_ps(y,y,_mm256_mul_ps(z,z))); __m256 inv=_mm256_rsqrt_ps(r2); inv=_mm256_mul_ps(inv,_mm256_fnmadd_ps(_mm256_mul_ps(half,r2),_mm256_mul_ps(inv,inv),onehalf));
            __m256 ff=_mm256_mul_ps(_mm256_set1_ps(-mu),_mm256_mul_ps(_mm256_mul_ps(inv,inv),inv)); __m256 vxv=_mm256_loadu_ps(&fvx[i]), vyv=_mm256_loadu_ps(&fvy[i]), vzv=_mm256_loadu_ps(&fvz[i]);
            x=_mm256_fmadd_ps(vxv,vdt,x); y=_mm256_fmadd_ps(vyv,vdt,y); z=_mm256_fmadd_ps(vzv,vdt,z); vxv=_mm256_fmadd_ps(_mm256_mul_ps(x,ff),vdt,vxv); vyv=_mm256_fmadd_ps(_mm256_mul_ps(y,ff),vdt,vyv); vzv=_mm256_fmadd_ps(_mm256_mul_ps(z,ff),vdt,vzv);
            _mm256_storeu_ps(&fx[i],x);_mm256_storeu_ps(&fy[i],y);_mm256_storeu_ps(&fz[i],z);_mm256_storeu_ps(&fvx[i],vxv);_mm256_storeu_ps(&fvy[i],vyv);_mm256_storeu_ps(&fvz[i],vzv); }
            for (; i<N; ++i) { float x=fx[i],y=fy[i],z=fz[i],r2=x*x+y*y+z*z,inv=1.0f/std::sqrt(r2),f=-mu*inv*inv*inv; fvx[i]+=x*f*dt;fvy[i]+=y*f*dt;fvz[i]+=z*f*dt;fx[i]+=fvx[i]*dt;fy[i]+=fvy[i]*dt;fz[i]+=fvz[i]*dt; } }
        float chk=fx[0]+fvy[0]; return hash_bits(&chk,sizeof chk);
    }, (uint64_t)N*reps, kSamples, kWarmup);
#else
    return Stats{};
#endif
}

// ---- N-body pairwise scalar/AVX2 (pair counted once) ----
static Stats e2e_nbody(int N, int reps, bool avx2, bool dense) {
    std::vector<double> px(N), py(N), pz(N), ax(N), ay(N), az(N);
    for (int i=0;i<N;++i) { double a=2*PI*i/N; double r = dense ? (5.0 + 2.0*(i%5)) : (100.0 + 5.0*(i%23)); px[i]=r*std::cos(a); py[i]=r*std::sin(a); pz[i]=10.0*std::cos(i*0.7); ax[i]=ay[i]=az[i]=0; }
    const double G=6.67430e-11, m=1.0e14;
    if (!avx2) return measure_impl([&](uint64_t){ std::fill(ax.begin(),ax.end(),0.0); std::fill(ay.begin(),ay.end(),0.0); std::fill(az.begin(),az.end(),0.0);
        for (int r=0;r<reps;++r) for (int j=1;j<N;++j) for (int i=0;i<j;++i) { double dx=px[j]-px[i],dy=py[j]-py[i],dz=pz[j]-pz[i], r2=dx*dx+dy*dy+dz*dz+1e-6, inv=1.0/std::sqrt(r2), f=G*m*inv*inv*inv; ax[i]+=dx*f; ay[i]+=dy*f; az[i]+=dz*f; }
        double chk=ax[0]+az[N-1]; return hash_bits(&chk,sizeof chk); }, (uint64_t)N*(N-1)/2*reps, kSamples, kWarmup);
#if defined(__AVX2__)
    return measure_impl([&](uint64_t){ std::fill(ax.begin(),ax.end(),0.0); std::fill(ay.begin(),ay.end(),0.0); std::fill(az.begin(),az.end(),0.0);
        for (int r=0;r<reps;++r) for (int j=0;j<N;++j) { int i=0; __m256d vxj=_mm256_set1_pd(px[j]),vyj=_mm256_set1_pd(py[j]),vzj=_mm256_set1_pd(pz[j]),vG=_mm256_set1_pd(G*m),veps=_mm256_set1_pd(1e-6);
            for (; i+4<=j; i+=4) { __m256d dx=_mm256_sub_pd(vxj,_mm256_loadu_pd(&px[i])), dy=_mm256_sub_pd(vyj,_mm256_loadu_pd(&py[i])), dz=_mm256_sub_pd(vzj,_mm256_loadu_pd(&pz[i]));
                __m256d r2=_mm256_add_pd(_mm256_fmadd_pd(dx,dx,_mm256_fmadd_pd(dy,dy,_mm256_mul_pd(dz,dz))),veps); __m256d inv=_mm256_div_pd(_mm256_set1_pd(1.0),_mm256_sqrt_pd(r2)); __m256d f=_mm256_mul_pd(vG,_mm256_mul_pd(_mm256_mul_pd(inv,inv),inv));
                _mm256_storeu_pd(&ax[i],_mm256_fmadd_pd(dx,f,_mm256_loadu_pd(&ax[i]))); _mm256_storeu_pd(&ay[i],_mm256_fmadd_pd(dy,f,_mm256_loadu_pd(&ay[i]))); _mm256_storeu_pd(&az[i],_mm256_fmadd_pd(dz,f,_mm256_loadu_pd(&az[i]))); }
            for (; i<j; ++i) { double dx=px[j]-px[i],dy=py[j]-py[i],dz=pz[j]-pz[i], r2=dx*dx+dy*dy+dz*dz+1e-6, inv=1.0/std::sqrt(r2), f=G*m*inv*inv*inv; ax[i]+=dx*f; ay[i]+=dy*f; az[i]+=dz*f; } }
        double chk=ax[0]+az[N-1]; return hash_bits(&chk,sizeof chk); }, (uint64_t)N*(N-1)/2*reps, kSamples, kWarmup);
#else
    return Stats{};
#endif
}

// ---- SPH-like neighbor grid full step with mixed radii and stage timing ----
static inline double gpow9(double H) { double h2 = H*H, h4 = h2*h2; return h4*h4*H; }
static inline double gpow7(double x) { double x2 = x*x, x4 = x2*x2; return x4*x2*x; }
struct GridSph {
    int n, nx, ny, nz; double cell;
    std::vector<double> px,py,pz,vx,vy,vz,mass,rad,rho,press;
    std::vector<int> start, items, cid;
    void init(int g, bool mixed) {
        nx=ny=nz=g; n=g*g*g; cell = mixed ? 8.0 : 4.0;
        px.resize(n);py.resize(n);pz.resize(n);vx.assign(n,0);vy.assign(n,0);vz.assign(n,0);rho.assign(n,1000);press.assign(n,0);mass.resize(n);rad.resize(n);
        int id=0; for(int k=0;k<g;++k) for(int j=0;j<g;++j) for(int i=0;i<g;++i){ double r=(mixed && ((i+j+k)&1))?4.0:2.0; rad[id]=r; mass[id]=1000.0*8.0*1e-6*(r/2.0)*(r/2.0)*(r/2.0); px[id]=2.0*i; py[id]=2.0*j; pz[id]=2.0*k; id++; }
    }
    void build_neighbors() {
        double minx=px[0],maxx=px[0],miny=py[0],maxy=py[0],minz=pz[0],maxz=pz[0];
        for(int i=1;i<n;++i){minx=std::min(minx,px[i]);maxx=std::max(maxx,px[i]);miny=std::min(miny,py[i]);maxy=std::max(maxy,py[i]);minz=std::min(minz,pz[i]);maxz=std::max(maxz,pz[i]);}
        int gx=int((maxx-minx)/cell)+1, gy=int((maxy-miny)/cell)+1, gz=int((maxz-minz)/cell)+1;
        gx=std::max(1,std::min(gx,64)); gy=std::max(1,std::min(gy,64)); gz=std::max(1,std::min(gz,64));
        int nc=gx*gy*gz; cid.resize(n); items.resize(n); std::vector<int> counts(nc,0);
        for(int i=0;i<n;++i){
            int x=std::max(0,std::min(gx-1, int((px[i]-minx)/cell)));
            int y=std::max(0,std::min(gy-1, int((py[i]-miny)/cell)));
            int z=std::max(0,std::min(gz-1, int((pz[i]-minz)/cell)));
            cid[i]=(z*gy+y)*gx+x; counts[cid[i]]++;
        }
        start.assign(nc+1,0); for(int c=0;c<nc;++c) start[c+1]=start[c]+counts[c];
        std::vector<int> cur(start.begin(), start.begin()+nc);
        for(int i=0;i<n;++i) items[cur[cid[i]]++]=i;
        gminx_=minx; gminy_=miny; gminz_=minz; gnx_=gx; gny_=gy; gnz_=gz;
    }
    double gminx_=0,gminy_=0,gminz_=0; int gnx_=0,gny_=0,gnz_=0;
    void kernel() {
        // density/pressure via grid (Poly6/Tait) + gravity step
        for (int i=0;i<n;++i) {
            double H=2.0*rad[i], r=mass[i]*(315.0/(64.0*PI))*(1.0/gpow9(H))*(H*H)*(H*H)*(H*H);
            int ix=std::max(0,std::min(gnx_-1, int((px[i]-gminx_)/cell)));
            int iy=std::max(0,std::min(gny_-1, int((py[i]-gminy_)/cell)));
            int iz=std::max(0,std::min(gnz_-1, int((pz[i]-gminz_)/cell)));
            for(int dz=-1;dz<=1;++dz) for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx){ int x=ix+dx,y=iy+dy,z=iz+dz; if(x<0||y<0||z<0||x>=gnx_||y>=gny_||z>=gnz_) continue; int c=(z*gny_+y)*gnx_+x;
                for (int t=start[c];t<start[c+1];++t) { int j=items[t]; if (j==i) continue; double ddx=px[i]-px[j], ddy=py[i]-py[j], ddz=pz[i]-pz[j]; double d=std::sqrt(ddx*ddx+ddy*ddy+ddz*ddz); double Hj=2.0*rad[j]; if (d<Hj) { double q=Hj*Hj-d*d; r+=mass[j]*(315.0/(64.0*PI))*(1.0/gpow9(Hj))*q*q*q; } }
            }
            rho[i]=r*1e6; double rr=std::max(rho[i],1e-4); press[i]=2000.0*(gpow7(rr/1000.0)-1.0);
        }
        for (int i=0;i<n;++i) {
            vz[i]+=-980.0*(1.0/60.0); px[i]+=vx[i]*(1.0/60.0); py[i]+=vy[i]*(1.0/60.0); pz[i]+=vz[i]*(1.0/60.0);
            if (pz[i]<0) { pz[i]=0; if (vz[i]<0) vz[i]=-vz[i]*0.2; } if (pz[i]>100) { pz[i]=100; if (vz[i]>0) vz[i]=-vz[i]*0.2; }
            if (px[i]<0) { px[i]=0; if (vx[i]<0) vx[i]=-vx[i]*0.2; } if (px[i]>100) { px[i]=100; if (vx[i]>0) vx[i]=-vx[i]*0.2; }
            if (py[i]<0) { py[i]=0; if (vy[i]<0) vy[i]=-vy[i]*0.2; } if (py[i]>100) { py[i]=100; if (vy[i]>0) vy[i]=-vy[i]*0.2; }
        }
        // neighbor pair list cost included in kernel for half pairs? separate by pair_pressure() below
    }
    void pair_pressure() {
        // neighbor-grid pair traversal: each unordered pair visited once (j>i), grid built by build_neighbors()
        for (int i=0;i<n;++i) {
            int ix=std::max(0,std::min(gnx_-1, int((px[i]-gminx_)/cell)));
            int iy=std::max(0,std::min(gny_-1, int((py[i]-gminy_)/cell)));
            int iz=std::max(0,std::min(gnz_-1, int((pz[i]-gminz_)/cell)));
            for (int dz=-1;dz<=1;++dz) for (int dy=-1;dy<=1;++dy) for (int dxc=-1;dxc<=1;++dxc) {
                int x=ix+dxc, y=iy+dy, z=iz+dz; if (x<0||y<0||z<0||x>=gnx_||y>=gny_||z>=gnz_) continue;
                int c=(z*gny_+y)*gnx_+x;
                for (int t=start[c]; t<start[c+1]; ++t) {
                    int j=items[t]; if (j<=i) continue;
                    double dx=px[i]-px[j],dy=py[i]-py[j],dz2=pz[i]-pz[j]; double d=std::sqrt(dx*dx+dy*dy+dz2*dz2); double pairH=std::max(2.0*rad[i],2.0*rad[j]); if (d<1e-4||d>=pairH) continue;
                    double pOver=(press[i]+press[j])/(rho[i]*rho[j])*1e10; double k=-945.0/(32.0*PI)*(1.0/gpow9(pairH)); double q=pairH*pairH-d*d; double cc=k*q*q;
                    double fx=cc*dx*pOver*mass[i]*mass[j]; double fy=cc*dy*pOver*mass[i]*mass[j]; double fz=cc*dz2*pOver*mass[i]*mass[j];
                    vx[i]+=-fx/mass[i]*(1.0/60.0); vy[i]+=-fy/mass[i]*(1.0/60.0); vz[i]+=-fz/mass[i]*(1.0/60.0); vx[j]+=fx/mass[j]*(1.0/60.0); vy[j]+=fy/mass[j]*(1.0/60.0); vz[j]+=fz/mass[j]*(1.0/60.0);
                }
            }
        }
    }
};
static Stats e2e_sph(int g, bool mixed, int reps, int mode) { // mode 0 neighbor build, 1 density kernel, 2 full step incl neighbor+pair
    GridSph s; s.init(g, mixed);
    return measure_impl([&](uint64_t){ for (int r=0;r<reps;++r) { if (mode==0) s.build_neighbors(); else if (mode==1) { if (s.start.empty()) s.build_neighbors(); s.kernel(); } else { s.build_neighbors(); s.kernel(); s.pair_pressure(); } } double chk=s.pz[0]+s.rho[0]+s.vz[0]; return hash_bits(&chk,sizeof chk); }, (uint64_t)s.n*reps, kSamples, kWarmup);
}
static Stats e2e_struct(bool soa, int N, int reps) {
    if (soa) { std::vector<double> E(N),A(N),strain(N),stress(N),dmg(N); for(int i=0;i<N;++i){int m=i%3;E[i]=m==0?200e9:(m==1?70e9:10e9);A[i]=m==0?1e-4:(m==1?2e-4:5e-4);strain[i]=1e-4*(i%7+1);} return measure_impl([&](uint64_t){ double chk=0; for(int r=0;r<reps;++r) for(int i=0;i<N;++i){ double e=strain[i]+1e-5; strain[i]=e; stress[i]=E[i]*e; dmg[i]=std::min(1.0,std::max(0.0,(e-0.001)/0.002)); chk+=stress[i]*A[i]+dmg[i]; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup); }
    struct El { double E,A,strain,stress,dmg; }; std::vector<El> el(N); for(int i=0;i<N;++i){int m=i%3;el[i]={m==0?200e9:(m==1?70e9:10e9),m==0?1e-4:(m==1?2e-4:5e-4),1e-4*(i%7+1),0,0};}
    return measure_impl([&](uint64_t){ double chk=0; for(int r=0;r<reps;++r) for(int i=0;i<N;++i){ double e=el[i].strain+1e-5; el[i].strain=e; el[i].stress=el[i].E*e; el[i].dmg=std::min(1.0,std::max(0.0,(e-0.001)/0.002)); chk+=el[i].stress*el[i].A+el[i].dmg; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
}
// packing/conversion stage: double AoS -> float SoA for N elements
static Stats e2e_pack(int N, int reps) {
    std::vector<double> src(4 * N); for (int i = 0; i < 4 * N; ++i) src[i] = double(i % 97) * 0.01;
    return measure_impl([&](uint64_t){ float chk=0; for(int r=0;r<reps;++r){ std::vector<float> dst(4*N); for(int i=0;i<4*N;++i) dst[i]=float(src[i]); chk+=dst[0]; } return hash_bits(&chk,sizeof chk); }, (uint64_t)N*reps, kSamples, kWarmup);
}

int main() {
    FILE* f = stdout;
    const char* metaVer =
#if defined(__clang__)
        __VERSION__;
#else
        "unknown";
#endif
    int metaFast =
#if defined(__FAST_MATH__)
        1;
#else
        0;
#endif
    int metaAvx =
#if defined(__AVX2__)
        1;
#else
        0;
#endif
    std::fprintf(f, "{\n\"metadata\":{\"compiler\":\"%s\",\"fast_math\":%d,\"avx2\":%d,\"samples\":20,\"warmup\":5,\"threads_default\":1},\n", metaVer, metaFast, metaAvx);
    std::fprintf(f, "\"memory_bytes\":{\"thermal_256_f64\":%d,\"thermal_4096_f64\":%d,\"thermal_65536_f64\":%d,\"gravity_4096_f32_soa\":%d,\"nbody_512_f64\":%d,\"struct_8192_aos\":%d,\"struct_8192_soa\":%d},\n",
        256*2*8, 4096*2*8, 65536*2*8, 4096*6*4, 512*6*8, 8192*5*8, 8192*5*8);
    std::fprintf(f, "\"rows\":[\n");
    bool first = true;
    auto emit = [&](const std::string& bench, const std::string& rep, const std::string& mode, const std::string& isa, const std::string& note, const Stats& st) {
        if (!first) std::fprintf(f, ",\n"); first = false;
        print_row_json(f, bench, rep, mode, isa, note, st, int(0));
    };
    // 3 load sizes thermal: 256, 4096, 65536; FP64 scalar vs FP32; threads 1 vs 4 for large
    std::fprintf(stderr, "STAGE thermal\n"); std::fflush(stderr);
    for (int N : {256, 4096, 65536}) {
        int steps = N == 256 ? 400 : (N == 4096 ? 100 : 20);
        emit("e2e_thermal_grid", "FP64", "throughput", "scalar", "N=" + std::to_string(N) + " steps=" + std::to_string(steps), e2e_thermal(N, steps, 1, false));
        emit("e2e_thermal_grid", "FP32", "throughput", "scalar", "N=" + std::to_string(N) + " steps=" + std::to_string(steps), e2e_thermal(N, steps, 1, true));
    }
    emit("e2e_thermal_grid", "FP64", "throughput", "threads=4", "N=65536 controlled multithread", e2e_thermal(65536, 20, 4, false));
    emit("e2e_thermal_grid", "FP32", "throughput", "threads=4", "N=65536 controlled multithread", e2e_thermal(65536, 20, 4, true));
    emit("e2e_thermal_holdout", "FP64", "throughput", "scalar", "holdout N=16384 steps=10", e2e_thermal(16384, 10, 1, false));
    emit("e2e_thermal_holdout", "FP32", "throughput", "scalar", "holdout N=16384 steps=10", e2e_thermal(16384, 10, 1, true));
    // gravity central 3 sizes + AVX2 + threads
    std::fprintf(stderr, "STAGE gravity\n"); std::fflush(stderr);
    for (int N : {64, 512, 4096}) {
        int reps = N <= 64 ? 1000 : (N <= 512 ? 200 : 50);
        emit("e2e_gravity_central", "FP64", "throughput", "scalar", "N=" + std::to_string(N) + " bodies", e2e_gravity(N, reps, false, false));
        emit("e2e_gravity_central", "FP32", "throughput", "scalar", "N=" + std::to_string(N) + " bodies", e2e_gravity(N, reps, false, true));
#if defined(__AVX2__)
        emit("e2e_gravity_central", "FP32", "throughput", "AVX2_explicit", "N=" + std::to_string(N) + " bodies 8-lane", e2e_gravity(N, reps, true, false));
#endif
    }
    emit("e2e_gravity_holdout", "FP64", "throughput", "scalar", "holdout N=2048 bodies", e2e_gravity(2048, 80, false, false));
    emit("e2e_gravity_holdout", "FP32", "throughput", "scalar", "holdout N=2048 bodies", e2e_gravity(2048, 80, false, true));
    // N-body pairs: uniform vs dense distributions, sizes, AVX2
    std::fprintf(stderr, "STAGE nbody\n"); std::fflush(stderr);
    for (int N : {64, 256, 512}) {
        int reps = N <= 64 ? 20 : (N <= 256 ? 4 : 1);
        emit("e2e_nbody_pairs", "FP64", "throughput", "scalar_uniform", "N=" + std::to_string(N), e2e_nbody(N, reps, false, false));
        emit("e2e_nbody_pairs", "FP64", "throughput", "scalar_dense", "N=" + std::to_string(N), e2e_nbody(N, reps, false, true));
#if defined(__AVX2__)
        emit("e2e_nbody_pairs", "FP64", "throughput", "AVX2_uniform", "N=" + std::to_string(N), e2e_nbody(N, reps, true, false));
        emit("e2e_nbody_pairs", "FP64", "throughput", "AVX2_dense", "N=" + std::to_string(N), e2e_nbody(N, reps, true, true));
#endif
    }
    // SPH grid: sizes, mixed materials, neighbor/packing/kernel/full stages separately
    std::fprintf(stderr, "STAGE sph\n"); std::fflush(stderr);
    for (int g : {4, 6, 8}) {
        int reps = g == 4 ? 40 : (g == 6 ? 10 : 3);
        std::string tag = "N=" + std::to_string(g*g*g);
        std::fprintf(stderr, "sph g=%d full hom\n", g); std::fflush(stderr);
        emit("e2e_sph_full", "FP32", "throughput", "scalar_grid", tag + " homogeneous full step", e2e_sph(g, false, reps, 2));
        std::fprintf(stderr, "sph g=%d full mixed\n", g); std::fflush(stderr);
        emit("e2e_sph_full", "FP32", "throughput", "scalar_grid", tag + " mixed radii full step", e2e_sph(g, true, reps, 2));
        std::fprintf(stderr, "sph g=%d neigh\n", g); std::fflush(stderr);
        emit("e2e_sph_stage_neighbor", "FP32", "throughput", "scalar_grid", tag + " build_neighbors only", e2e_sph(g, false, reps, 0));
        std::fprintf(stderr, "sph g=%d kernel\n", g); std::fflush(stderr);
        emit("e2e_sph_stage_kernel", "FP32", "throughput", "scalar_grid", tag + " density/pressure kernel only", e2e_sph(g, false, reps, 1));
    }
    emit("e2e_sph_holdout", "FP32", "throughput", "scalar_grid", "holdout N=343 mixed radii", e2e_sph(7, true, 5, 2));
    // structural mixed materials 3 sizes AoS vs SoA
    std::fprintf(stderr, "STAGE struct\n"); std::fflush(stderr);
    for (int N : {1024, 8192, 65536}) {
        int reps = N <= 1024 ? 100 : (N <= 8192 ? 20 : 3);
        emit("e2e_struct_mixed", "FP64", "throughput", "AoS", "N=" + std::to_string(N) + " 3 materials", e2e_struct(false, N, reps));
        emit("e2e_struct_mixed", "FP64", "throughput", "SoA", "N=" + std::to_string(N) + " 3 materials", e2e_struct(true, N, reps));
    }
    // stages
    std::fprintf(stderr, "STAGE stages\n"); std::fflush(stderr);
    emit("e2e_stage_pack_convert", "FP32", "throughput", "scalar", "N=8192 elements double->float AoS->SoA", e2e_pack(8192, 100));
    emit("e2e_stage_reduction", "FP64_kahan", "throughput", "scalar", "N=8192 force sum", measure_impl([&](uint64_t){ thread_local std::vector<double> a(8192); for(int i=0;i<8192;++i) a[i]=1.0/double(i+1); double v=simd::sum_kahan(a.data(),a.size()); return hash_bits(&v,sizeof v); }, 8192, kSamples, kWarmup));
    emit("e2e_stage_reduction", "FP64_pairwise", "throughput", "scalar", "N=8192 force sum", measure_impl([&](uint64_t){ static std::vector<double> a(8192); static bool init=false; if(!init){for(int i=0;i<8192;++i)a[i]=1.0/double(i+1);init=true;} double v=simd::sum_pairwise(a.data(),a.size()); return hash_bits(&v,sizeof v); }, 8192, kSamples, kWarmup));
    // combined end-to-end pipeline: pack -> neighbor build -> kernel -> reduction (N=512 SPH-like)
    emit("e2e_pipeline_mixed", "FP32", "throughput", "scalar", "pack+N=512 neighbor+kernel+reduce combined", measure_impl([&](uint64_t){ double chk=0; for(int rep=0; rep<3; ++rep){ GridSph s; s.init(8,true); s.build_neighbors(); s.kernel(); s.pair_pressure(); double v=simd::sum_pairwise(s.press.data(), s.press.size()); chk+=v; } return hash_bits(&chk,sizeof chk); }, 512*3, kSamples, kWarmup));
    std::fprintf(f, "\n]}\n");
    return 0;
}
