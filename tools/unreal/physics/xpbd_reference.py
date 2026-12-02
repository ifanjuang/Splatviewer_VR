"""Small deterministic XPBD reference, SI units, not a production solver."""
from dataclasses import dataclass
import math

def add(a,b): return tuple(x+y for x,y in zip(a,b))
def sub(a,b): return tuple(x-y for x,y in zip(a,b))
def mul(a,s): return tuple(x*s for x in a)
def norm(a): return math.hypot(*a)
ZERO = (0.,0.,0.)

@dataclass(frozen=True)
class Edge:
    a: int
    b: int
    rest: float
    compliance: float

class ReferenceSolver:
    def __init__(self, positions, inverse_mass, edges, reference_gravity=ZERO):
        self.x = [tuple(p) for p in positions]
        self.rest = tuple(self.x)
        self.w = tuple(inverse_mass)
        self.edges = tuple(edges)
        self.v = [ZERO]*len(self.x)
        self.g0 = tuple(reference_gravity)
        if not self.x or len(self.x)!=len(self.w):
            raise ValueError("Invalid nodes")
        if any(len(p)!=3 or not all(map(math.isfinite,p)) for p in [*self.x,self.g0]):
            raise ValueError("Invalid vectors")
        if any(not math.isfinite(w) or w<0 for w in self.w):
            raise ValueError("Invalid mass")
        for e in self.edges:
            if not (0<=e.a<len(self.x) and 0<=e.b<len(self.x) and e.a!=e.b and
                    math.isfinite(e.rest) and e.rest>0 and
                    math.isfinite(e.compliance) and e.compliance>=0):
                raise ValueError("Invalid edge")

    def step(self, dt, gravity=ZERO, forces=None, anchors=None, iterations=8, damping=4.):
        if not math.isfinite(dt) or dt<=0 or type(iterations) is not int or iterations<1 or not math.isfinite(damping) or damping<0:
            raise ValueError("Invalid step")
        forces = {} if forces is None else forces
        anchors = {} if anchors is None else anchors
        for p in [gravity,*forces.values(),*anchors.values()]:
            if len(p)!=3 or not all(map(math.isfinite,p)):
                raise ValueError("Invalid input vector")
        if any(type(i) is not int or not 0<=i<len(self.x) for i in [*forces,*anchors]):
            raise ValueError("Invalid input index")
        if any(self.w[i]!=0 for i in anchors):
            raise ValueError("Only kinematic nodes may be anchored")
        old = self.x[:]
        g = sub(gravity,self.g0)
        for i,w in enumerate(self.w):
            if w==0:
                self.x[i]=tuple(anchors.get(i,self.x[i]))
                continue
            a=add(g,mul(forces.get(i,ZERO),w))
            self.v[i]=add(mul(self.v[i],math.exp(-damping*dt)),mul(a,dt))
            self.x[i]=add(self.x[i],mul(self.v[i],dt))
        lam=[0.]*len(self.edges)
        for _ in range(iterations):
            for j,e in enumerate(self.edges):
                wa,wb=self.w[e.a],self.w[e.b]
                if wa+wb==0:
                    continue
                d=sub(self.x[e.a],self.x[e.b])
                length=norm(d)
                if length<1e-12:
                    d=sub(self.rest[e.a],self.rest[e.b])
                    if norm(d)<1e-12:
                        continue
                    n=mul(d,1/norm(d))
                else:
                    n=mul(d,1/length)
                alpha=e.compliance/(dt*dt)
                dl=(-(length-e.rest)-alpha*lam[j])/(wa+wb+alpha)
                lam[j]+=dl
                self.x[e.a]=add(self.x[e.a],mul(n,wa*dl))
                self.x[e.b]=sub(self.x[e.b],mul(n,wb*dl))
        self.v=[mul(sub(p,q),1/dt) for p,q in zip(self.x,old)]
        return tuple(self.x)
