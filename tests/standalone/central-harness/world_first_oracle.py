"""WF2 independent SI oracle. No engine state or production coefficients."""
from pathlib import Path
import math, json, hashlib

def require(test):
    if not test:
        raise ValueError("invalid input or broken balance")

def close(a,b):
    require(math.isclose(a,b,abs_tol=1e-8,rel_tol=1e-8))

def equilibrium(force, springs):
    # Rigid guided plate under dead load. The guide prevents rotation,
    # carries the unbalanced moment and does no work.
    require(math.isfinite(force) and force>0 and springs)
    require(len({s[0] for s in springs})==len(springs))
    for name,x,k,capacity in springs:
        require(name and all(map(math.isfinite,(x,k,capacity))) and k>0 and capacity>0)
    broken=[]
    stages=[]
    while springs:
        y=force/sum(s[2] for s in springs)
        reactions={name:k*y for name,x,k,cap in springs}
        moment=-sum(x*reactions[name] for name,x,k,cap in springs)
        energy=sum(.5*k*y*y for name,x,k,cap in springs)
        close(sum(reactions.values()),force)
        close(moment+sum(x*reactions[n] for n,x,k,c in springs),0)
        close(energy,.5*force*y)
        require(not set(broken).intersection(reactions))
        failed=[n for n,x,k,c in springs if reactions[n]>c]
        stages.append(dict(y_m=y,forces_N=reactions,guide_Nm=moment,U_J=energy,failed=failed))
        if not failed:
            return stages
        broken.extend(failed)
        springs=[s for s in springs if s[0] not in failed]
    raise ValueError("no static equilibrium")

def impact(m,n,u,v,e):
    require(all(map(math.isfinite,(m,n,u,v,e))) and m>0 and n>0 and 0<=e<=1)
    reduced=m*n/(m+n)
    j=(1+e)*max(u-v,0)*reduced
    a,b=u-j/m,v+j/n
    loss=.5*reduced*(1-e*e)*max(u-v,0)**2
    close(m*a+n*b,m*u+n*v)
    close(.5*(m*a*a+n*b*b)+loss,.5*(m*u*u+n*v*v))
    return dict(J_Ns=j,loss_J=loss,after_m_s=[a,b])

def run():
    data=Path("Game/docs/TERRALAB-CENTRAL-INTEGRATION-1/ADDITIVE/metal_lab.plan.json").read_bytes()
    digest=hashlib.sha256(data).hexdigest()
    require(digest=="3b065952127ad36d35b9eabaa5db0b9e72f6f3c0edd6a17e53627387a8194f08")
    feature=next(f for f in json.loads(data)["features"] if f["id"].endswith(":811128193472"))
    material=feature["material_ref"]
    require(material["material_id"]=="Copper")
    # Reference plate only, 0.1 m test thickness, not the TT5 crystal.
    mass=math.prod(feature["params"]["size_mm"])*1e-6*.1*material["properties"]["density"]
    f=mass*9.81
    left=("L",-.15,1e6,2000.)
    right=("R",.15,1e6,2000.)
    weak=("L",-.15,1e6,600.)
    stiff=("L",-.15,2e6,2000.)
    base,=equilibrium(f,[left,right])
    low,=equilibrium(f/2,[weak,right])
    changed,=equilibrium(f,[stiff,right])
    close(base["forces_N"]["L"],f/2)
    close(base["guide_Nm"],0)
    close(low["forces_N"]["R"],f/4)
    close(changed["forces_N"]["L"],2*f/3)
    before,after=equilibrium(f,[weak,right])
    require(before["failed"]==["L"] and set(after["forces_N"])=={"R"})
    close(after["forces_N"]["R"],f)
    close(after["guide_Nm"],-.15*f)
    # Quasistatic endpoints separated by a dissipative transient.
    work=f*(after["y_m"]-before["y_m"])
    release=.5*weak[2]*before["y_m"]**2
    damp=.5*right[2]*(after["y_m"]-before["y_m"])**2
    close(before["U_J"]+work,after["U_J"]+release+damp)
    hits=[impact(2,8,10,0,e) for e in (0,.5,1)]
    close(hits[1]["J_Ns"],24)
    close(impact(2,8,0,10,1)["J_Ns"],0)
    for args in [(f,[weak]),(f,[left,left]),(math.nan,[left]),(f,[("X",0,0,1)])]:
        try: equilibrium(*args)
        except ValueError: continue
        raise RuntimeError("negative accepted")
    for args in [(0,1,1,0,1),(2,8,1,0,1.1),(2,8,math.inf,0,1)]:
        try: impact(*args)
        except ValueError: continue
        raise RuntimeError("invalid impact")
    return dict(scope="REFERENCE_ONLY",plan=digest,feature=feature["id"],mass_kg=mass,
                control=base,low=low,stiff=changed,before=before,after=after,
                dead_load_work_J=work,broken_spring_release_J=release,settling_loss_J=damp,impacts=hits)

if __name__=="__main__":
    result=run()
    require(result==run())
    print(json.dumps(result,indent=2,allow_nan=False))
