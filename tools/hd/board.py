"""Things made of boards and beams: every box, straight or bent, becomes boards with gaps and worn edges; fences also get cracks and splintered ends."""
import re, zlib
import numpy as np
import mrm, rock, soft
from leafy import unit

UNTIL = (600, 1500, 3500, 1e9)                               # cm, times the size
MOST = (22000, 9000, 1000, 80)
FENCE = re.compile('FENCE|HANDRAIL')
IRON = re.compile('^OBJ_|DRAGONISLE|MOWOWOODS|WOOD_ORNAMENT')               # painted iron bands and carvings run across the boards
FENCES = ['NW_NATURE_FENCE_01', 'OW_LOB_FENCE_V1', 'OW_LOB_FENCE_V2', 'OW_LOB_FENCE_V3', 'MIN_LOB_HANDRAIL_1', 'MIN_LOB_HANDRAIL_2', 'MIN_LOB_HANDRAIL_3']
BOARDS = '''
ADDON_MISC_BOHLEN_01 ADDON_MISC_HOLZBOCK ADDON_MISC_HOLZSTUETZEN_01 ADDON_MISC_HOLZWAND_01 ADDON_MISC_HOLZWAND_02 ADDON_MISC_WOODPILLAR_L01
ADDON_MISC_WOODPILLAR_L02 ADDON_MISC_WOODPILLAR_L03 ADDON_MISC_WOODPILLAR_L04 ADDON_MISC_WOODPILLAR_M01 ADDON_MISC_WOODPILLAR_M02
ADDON_MISC_WOODPILLAR_M03 ADDON_MISC_WOODPILLAR_M04 BEAM_G BEAM_ML BEAM_MS BEAM_T DT_TABLE_V2 DT_TABLE_V3 EVT_OC_MAINGATE02_01 EVT_OC_MAINGATE02_02
NC_PLANKS_V01 NW_CITY_BEAM_01 NW_CITY_BEAMS_01 NW_CITY_BEAMS_02 NW_CITY_BEAMS_BOWS_01 NW_CITY_BEAMS_FARM_01 NW_CITY_BEAMS_FARM_02
NW_CITY_BEAMS_MIXSHOP_01 NW_CITY_BEAMS_PUB_01 NW_CITY_BEAMS_SMITH_01 NW_CITY_TABLE_PEASANT_01 NW_DRAGONISLE_TORTURE_05 NW_MISC_BOARDS_01A
NW_MISC_BOARDS_01B NW_MISC_BOARDS_01C NW_MISC_BOARDS_02A NW_MISC_BOARDS_02B NW_MISC_BOARDS_02C NW_MISC_MINE_ENTRANCE_01 OC_BARONSLEDGE_V1
OC_DECOROOF_V1 OC_DUNGEON_PLANKS OC_LOB_PLANK_INDOOR OC_LOB_PLANK_INDOOR_BIG OC_LOB_PLANK_INDOOR_LARGE OC_LOB_SHELF_1 OC_LOB_TABLE_HEAVY
OC_LOB_TABLE_HEAVY_LONG OC_MOB_DESK OC_MOB_SHELVES_BIG OC_MOB_SHELVES_MEDIUM OC_MOB_TABLE_NORMAL_DEFECT OC_SHELF_V1 OC_SHELF_V3 OC_SHELF_V4
OC_STABLE_PLANKS OC_TABLE_V1 OC_TABLE_V1_DESTROYED OC_TABLE_V2 OC_TABLE_V2_DESTROYED OC_TABLE_V3 OC_WEAPON_SHELF_EMPTY_V1 OC_WEAPON_SHELF_EMPTY_V2
OC_WEAPON_SHELF_NEW_V1 OC_WEAPON_SHELF_NEW_V2 OC_WEAPON_SHELF_OLD_V1 OC_WEAPON_SHELF_OLD_V2 OM_ORETABLE OW_LOB_WOODPLANKS_V1 OW_LOB_WOODPLANKS_V2
OW_LOB_WOODPLANKS_V3 OW_LOB_WOODPLANKS_V4 OW_LOB_WOODPLANKS_V5'''.split()
# also with parts that are no boards: those stay the game's, rounded where they are round
MIXED = '''
NC_LOB_NICE NC_LOB_NICE2 PC_LOB_SLEEPER2 PC_LOB_SLEEPER4 OC_BIGLIGHTER_01 OW_O_BIGBRIDGE OC_FIREWOOD_V2 OW_TROLLPALISSADE PC_LOB_TABLE1
DT_SHELF_V1 NW_MISC_POOR_HUT_01 OC_SHELF_V2 OW_PALISSADE OW_PLANKHUTII DT_BED_V1 DT_CRATE_V1 DT_CRATE_V2 MIN_LOB_BRIDGESTAND_02 MIN_LOB_COVER_4X7M
MIN_LOB_STANDINGWORKPLANK_5X7M MIN_LOB_WORKPLANK_4X6M MIN_LOB_WORKPLANK_5X7M OC_CHIMNEY_V2 OC_LOB_TABLE_EBA OC_MOB_SHELVES_SMALL OW_LOOKOUT
OW_TUNNELCOVER'''.split()
LARGE = {'OW_PLANKHUTII': 2}                                   # a whole yard in one model: this many times the triangles

def seams(name):
    """places of the dark lines between painted boards, 0..1: (across u, across v)"""
    if name not in seams.c:
        if name.upper()+'-C.TEX' not in mrm.catalog(): seams.c[name]=[([],0),([],0)]; return seams.c[name]     # named, but not in the game
        a=mrm.texture(name)[...,:3].astype(float).mean(2); r=[]
        for ax in (0,1):
            m=a.mean(ax); w=max(3,len(m)//24); pad=np.pad(m,w,mode='wrap'); loc=np.array([pad[i:i+2*w+1].mean() for i in range(len(m))]); d=(loc-m)/a.std()
            dark=np.pad(a,((0,0),(0,0))); s=[]
            q=np.quantile(a,.3); share=(a<q).mean(ax)                                # dark along the whole line
            score=d+share
            for i in np.argsort(-score):
                if score[i]<.95 or d[i]<.28: break
                if all(min(abs(i-j),len(m)-abs(i-j))>len(m)*.045 for j in s): s.append(int(i))
            r.append((sorted((np.array(s)+.5)/len(m)),float(np.sort(score)[::-1][:5].mean())))
        seams.c[name]=r
    return seams.c[name]
seams.c={}
def box(tri):
    """tri: n x 3 x 5 -> corners 2 x 2 x 2 x 3 and per face (axis, end) the uv at its four corners, or None"""
    p,i=np.unique(tri[...,:3].reshape(-1,3).round(1),axis=0,return_inverse=True); t=i.reshape(-1,3)
    if len(p)!=8 or not 8<=len(t)<=12: return None
    f=np.cross(p[t[:,1]]-p[t[:,0]],p[t[:,2]]-p[t[:,0]]); n=unit(f+1e-9)
    share=[[b for b in range(len(t)) if len(set(t[a])&set(t[b]))==2 and n[a]@n[b]>.1] for a in range(len(t))]
    def match(left):
        """pairs of triangles that make up the sides, the flattest first"""
        if not left: yield []; return
        a=left[0]
        for b in sorted((b for b in share[a] if b in left),key=lambda b:-(n[a]@n[b])):
            for r in match([x for x in left if x not in(a,b)]): yield [(a,b)]+r
    for tried,faces in enumerate(match(list(range(len(t))))):
        if tried>40: return None
        quad=[frozenset(t[a])|frozenset(t[b]) for a,b in faces]
        pairs=[]
        for q in quad:
            o=frozenset(range(8))-q
            if (o,q) not in pairs and (q,o) not in pairs: pairs.append((q,o))
        if len(set(quad))<len(quad): continue
        if len(pairs)==2:                                         # open at two ends: the third pair follows
            (a,b),(c,d)=pairs; ab=[a&c,a&d,b&c,b&d]
            if any(len(x)!=2 for x in ab): continue
            x0=sorted(ab[0]); e=p[x0[1]]-p[x0[0]]; hi=[max(x,key=lambda k:p[k]@e) for x in ab]
            pairs.append((frozenset(hi),frozenset(range(8))-frozenset(hi)))
        if len(pairs)==3 and all(len(pairs[0][x]&pairs[1][y]&pairs[2][z])==1 for x in (0,1) for y in (0,1) for z in (0,1)): break
    else: return None
    for a,b in faces:                                             # a twisted side: ours would bulge where the game's is folded, and one may stand on it
        on=list(set(t[a])&set(t[b])); off=list(set(t[a])^set(t[b]))
        if abs((p[on].mean(0)-p[off].mean(0))@unit((f[a]+f[b])[None])[0])/2>4: return None
    C=np.zeros((2,2,2,3)); idx=np.zeros((2,2,2),int)
    for x in range(2):
        for y in range(2):
            for z in range(2):
                s=pairs[0][x]&pairs[1][y]&pairs[2][z]
                if len(s)!=1: return None
                idx[x,y,z]=list(s)[0]; C[x,y,z]=p[idx[x,y,z]]
    where={idx[x,y,z]:(x,y,z) for x in range(2) for y in range(2) for z in range(2)}; uv={}
    for (a,b),q in zip(faces,quad):
        ax,end=next((k,e) for k in range(3) for e in range(2) if pairs[k][e]==q); g=np.full((2,2,2),np.nan)
        for j in (a,b):
            for c in range(3):
                w=[x for k,x in enumerate(where[t[j,c]]) if k!=ax]; g[w[0],w[1]]=tri[j,c,3:]
        uv[ax,end]=g
    out=sum(np.dot(f[j],tri[j,:,:3].mean(0)-C.mean((0,1,2))) for j in range(len(t)))
    return C,uv,out>=0
def blunt(tri):
    """a beam that ends in a point: the point becomes a flat end"""
    p,i=np.unique(tri[...,:3].reshape(-1,3).round(1),axis=0,return_inverse=True); t=i.reshape(-1,3); q=p-p.mean(0); d=np.linalg.svd(q,full_matrices=False)[2][0]; h=q@d
    gone=np.zeros(len(t),bool); new=[]
    for tip in (h.argmin(),h.argmax()):
        f=(t==tip).any(1); ring=np.unique(t[f]); ring=ring[ring!=tip]
        if f.sum()!=4 or len(ring)!=4 or gone[f].any() or abs((p[ring].mean(0)-p[tip])@d)>9: continue
        go={}                                                     # round the point, in the order of its triangles
        for x,c in zip(tri[f],t[f]):
            k=int(np.flatnonzero(c==tip)[0]); go[c[(k+1)%3]]=(c[(k+2)%3],x[(k+1)%3])
        if len(go)!=4: continue
        o=[ring[0]]
        while len(o)<4 and o[-1] in go: o.append(go[o[-1]][0])
        if len(set(o))!=4: continue
        c=[go[x][1] for x in o]; new+=[[c[0],c[1],c[2]],[c[0],c[2],c[3]]]; gone|=f
    return np.concatenate([tri[~gone],np.array(new)]) if new else tri
def chain(tri):
    """a bent board: rings of four points one after the other -> [(C, uv)] with the length on axis 2, or None"""
    p,i=np.unique(tri[...,:3].reshape(-1,3).round(1),axis=0,return_inverse=True); t=i.reshape(-1,3)
    if len(p)%4 or not 12<=len(p)<=64: return None
    q=p-p.mean(0); d=np.linalg.svd(q,full_matrices=False)[2][0]; o=np.argsort(q@d); ring=np.empty(len(p),int); ring[o]=np.arange(len(p))//4
    r=ring[t]; lo,hi=r.min(1),r.max(1)
    if (hi-lo>1).any(): return None
    K=len(p)//4; out=[]; prev=None
    if any(l==h and l not in(0,K-1) for l,h in zip(lo,hi)): return None
    for j in range(K-1):
        b=box(tri[(lo==j)&(hi==j+1)])
        if b is None: return None
        C,uv,_=b; found=False
        for perm in ((0,1,2),(1,0,2),(0,2,1),(2,0,1),(1,2,0),(2,1,0)):
            for fl in np.ndindex(2,2,2):
                D=C.transpose(*perm,3)[::1-2*fl[0],::1-2*fl[1],::1-2*fl[2]]
                a=D[:,:,0].reshape(-1,3); want=p[ring==j]
                if abs(a[:,None]-want[None]).max(2).min(1).max()>.11: continue
                if prev is not None and abs(prev[:,:,1]-D[:,:,0]).max()>.11: continue
                U={}
                for (ax,end),g in uv.items():
                    n=perm.index(ax); e=end^fl[n]; ax2=[k for k in range(3) if k!=ax]; now=[k for k in range(3) if k!=n]
                    h=g if [perm[k] for k in now]==ax2 else g.transpose(1,0,2)
                    U[n,e]=h[::1-2*fl[now[0]],::1-2*fl[now[1]]]
                found=True; break
            if found: break
        if not found: return None
        out.append((D,U)); prev=D
    for e,j in ((0,0),(1,K-1)):                                   # the two ends
        c=tri[(lo==j)&(hi==j)]
        if len(c)==2:
            Q=out[0][0][:,:,0] if e==0 else out[-1][0][:,:,1]; g=np.zeros((2,2,2))
            for x in range(2):
                for y in range(2):
                    k=abs(c[...,:3].reshape(-1,3)-Q[x,y]).max(1).argmin(); g[x,y]=c.reshape(-1,5)[k,3:]
            out[0 if e==0 else -1][1][2,e]=g
        elif len(c): return None
    return out
def lerp(G,a,b): return G[0,0]*((1-a)*(1-b))[:,None]+G[0,1]*((1-a)*b)[:,None]+G[1,0]*(a*(1-b))[:,None]+G[1,1]*(a*b)[:,None]
def boards(name,tri,fine,rng,faces=None,worn=False,level=0):
    """-> corners n x 3 x 8 or None"""
    b=box(tri); segs=[b[:2]] if b else chain(tri)
    if not segs: return None
    C,uv=segs[0]; many_=len(segs)>1; La=2
    size=np.array([np.linalg.norm(np.diff(C,axis=k),axis=-1).mean() for k in range(3)])
    if many_:
        L=np.array([np.linalg.norm(np.diff(c,axis=2),axis=-1).mean() for c,_ in segs]); size[2]=L.sum(); at=np.concatenate([[0],np.cumsum(L)/L.sum()]); uv=dict(uv); [uv.setdefault(k,g) for c,u in segs for k,g in u.items()]
    def seg(x):
        """segment and place in it"""
        if not many_: return np.zeros(len(x),int),x
        j=np.clip(np.searchsorted(at,x[:,2],'right')-1,0,len(segs)-1); y=x.copy(); y[:,2]=(x[:,2]-at[j])/(at[j+1]-at[j]); return j,y
    # the widest face and the seams on it
    ax=max({k for k,_ in uv},key=lambda k:np.prod(np.delete(size,k))); o=[k for k in range(3) if k!=ax]
    G=uv.get((ax,1),uv.get((ax,0))); su,sv=seams(name); cuts,cut=[],None
    du,dv=(G[1]-G[0]).mean(0),(G[:,1]-G[:,0]).mean(0)               # change of uv along o[0], o[1]
    comp=int(su[1]<sv[1]) ; S=(su,sv)[comp][0]                      # which of u, v runs across the painted boards
    if len(S)>=2:
        k=int(abs(dv[comp])>abs(du[comp])); d=(du,dv)[k][comp]; other=(du,dv)[1-k][comp]
        if abs(d)>.15 and abs(other)<.12*abs(d)+.03 and size[o[k]]>12:
            lo=G[...,comp].mean(1-k)[0]; hi=lo+d
            cuts=sorted((s+n-lo)/d for s in S for n in range(int(np.floor(min(lo,hi)))-1,int(np.ceil(max(lo,hi)))+1)); cuts=[c for c in cuts if .04<c<.96]
            cut=o[k]
            wide=size[cut]/(len(cuts)+1)
            if wide<4: cuts=[]
    if cuts and (IRON.search(name) or worn or many_ or size[ax]>min(28,2.2*size[cut]/(len(cuts)+1)) or not all((ax,e) in uv for e in (0,1)) or size[[l for l in o if l!=cut][0]]<max(1.8*size[cut]/(len(cuts)+1),.5*size[cut])): cuts=[]
    if cut is None or not cuts: cut,cuts=o[int(size[o[0]]>size[o[1]])],[]
    long_=[k for k in o if k!=cut][0]
    if not cuts and size[cut]>size[long_]: cut,long_=long_,cut
    out=[]; edge=[0]+cuts+[1]
    if not worn and not cuts and level<2 and size.min()>9 and size[long_]>3*np.sort(size)[1] and not IRON.search(name): worn=.5     # a beam: drying cracks
    step=1 if worn!=.5 else fine/5
    for j in range(len(edge)-1):
        a0,a1=edge[j],edge[j+1]; w=(a1-a0)*size[cut]; gap=(min(.7,.035*w)*rng.uniform(.6,1.25)/size[cut] if cuts else 0)
        lo,hi=np.zeros(3),np.ones(3); lo[cut],hi[cut]=a0+gap*(j>0),a1-gap*(j<len(edge)-2)
        many=bool(cuts); sz=size*(hi-lo)
        if many:
            lo[long_]+=rng.uniform(-.8,2.6)/size[long_]*((long_,0) in uv); hi[long_]-=rng.uniform(-.8,2.6)/size[long_]*((long_,1) in uv)
            sink=rng.uniform(0,min(.5,.1*size[ax]))/size[ax]; hi[ax]-=sink; lo[ax]+=sink*.5
        r=min(.27*np.sort(sz)[0],2.6)*(1 if worn==1 else .6) if worn else min(.2*np.sort(sz)[0],1.7)                              # worn edges
        seed=int(rng.integers(1<<30))
        has=lambda k,e:(k,e) in uv or (many and k==cut and (j>0 if e==0 else j<len(edge)-2))
        inn=np.array([[r if has(k,e) else 0 for k in range(3)] for e in (0,1)])       # no worn edge towards an open side
        cr={}                                                      # cracks along the grain: place across, from, to, depth, half width
        if worn:
            for fx in range(3):
                for end in range(2):
                    if fx==long_: continue
                    k=3-fx-long_; n=int(np.clip(round(sz[k]/5.5),1,4)); room=(sz[k]-2*r)/sz[k]; c=[]
                    for i in range(n):
                        at_=(r/sz[k])+room*(i+.5+rng.uniform(-.3,.3))/n; ln=rng.uniform(.25,.8); st=rng.choice([0,1-ln,rng.uniform(0,1-ln)])
                        c.append((at_,st,st+ln,rng.uniform(1.4,3.6)*min(1,sz[fx]/10),min(rng.uniform(.45,1.),.12*room*sz[k]/n+.25)))
                    cr[fx,end]=c
        for fx in range(3):
            q=[k for k in range(3) if k!=fx]
            for end in range(2):
                inner=many and fx==cut and (j>0 if end==0 else j<len(edge)-2)
                if (fx,end) not in uv and not inner: continue
                # a grid, finer at the edges
                def line(k,fx=fx,end=end):
                    n=max(1,int(np.ceil(sz[k]/fine/(3 if k==long_ else 1)))); x=np.linspace(0,1,n+1); e=r/sz[k]
                    if many_ and k==2: x=np.concatenate([x,at])
                    if worn and fx==long_: n=max(1,int(np.ceil(sz[k]/(1.35 if worn==1 else 4*step,3.2 if worn==1 else 4*step,99)[level]))); x=np.linspace(0,1,n+1)
                    elif worn and k!=long_ and level<2: x=np.concatenate([x]+[[c[0]-c[4]/sz[k],c[0],c[0]+c[4]/sz[k]] for c in cr[fx,end]]); x=np.sort(x); x=x[np.concatenate([[True],np.diff(x)>.12/sz[k]])]
                    elif worn and k!=long_: x=np.array([0,1.])
                    elif worn: n=max(2,int(np.ceil(sz[k]/(7*step,15*step if worn==1 else 9*step,45)[level]))); x=np.concatenate([np.linspace(0,1,n+1),[4/sz[k],1-4/sz[k]] if level==0 else [],[9/sz[k],1-9/sz[k]] if level<2 else []]); x=np.unique(x.round(6)); x=x[(x>=0)&(x<=1)]
                    if worn: m=[.35*e] if level==0 else []; return np.unique(np.concatenate([[0,e],m,x[(x>1.08*e)&(x<1-1.08*e)],[1-e,1],1-np.array(m)]).round(6))
                    if level==2: return np.unique(np.concatenate([[0,1],at if many_ and k==2 else []]).round(6))
                    m=[.35*e] if level==0 else []; return np.unique(np.concatenate([[0,e],m,x[(x>1.5*e)&(x<1-1.5*e)],[1-e,1],1-np.array(m)]).round(6))
                U,V=line(q[0]),line(q[1]); rim=[]
                if worn and fx!=long_:                              # where an end is closed the last row has that end's own places: no gaps
                    rim=[e_ for e_ in (0,1) if (long_,e_) in uv]; k=3-fx-long_; Z=V if k==q[1] else U; Y=line(k,long_,0); al_=U if k==q[1] else V
                    al_=al_[(0 in rim):len(al_)-(1 in rim)]
                    if k==q[1]: U=al_
                    else: V=al_
                gu,gv=[x.ravel() for x in np.meshgrid(U,V,indexing='ij')]
                for e_ in rim:
                    a_,b_=np.full(len(Y),float(e_)),Y
                    if k!=q[1]: a_,b_=b_,a_
                    gu,gv=np.concatenate([gu,a_]),np.concatenate([gv,b_])
                s=np.zeros((len(gu),3)); s[:,fx]=end; s[:,q[0]],s[:,q[1]]=gu,gv
                loc=(s-.5)*sz                                       # in cm, a box around 0
                core=np.clip(loc,-sz/2+inn[0],sz/2-inn[1]); d=loc-core; dn=np.linalg.norm(d,axis=1)[:,None]; N=np.where(dn>1e-6,d/np.maximum(dn,1e-6),0)
                loc2=core+N*r
                x=lo+(loc2/sz+.5)*(hi-lo)
                P=np.zeros((len(x),3)); sj,y_=seg(x); CC=np.stack([c for c,_ in segs])[sj]
                for ix in range(2):
                    for iy in range(2):
                        for iz in range(2): P+=CC[:,ix,iy,iz]*((y_[:,0] if ix else 1-y_[:,0])*(y_[:,1] if iy else 1-y_[:,1])*(y_[:,2] if iz else 1-y_[:,2]))[:,None]
                JJ=np.stack([unit(np.stack([(c.take(1,k)-c.take(0,k)).mean((0,1)) for k in range(3)])) for c,_ in segs])[sj]
                W=unit((N[:,:,None]*JJ).sum(1)+1e-9)
                # uneven along the grain: hollows on the edges, slight waves
                amp=min(.07*np.sort(sz)[0],.7); corner=(abs(N)>.25).sum(1)>1
                h=rock.noise(P*np.where(np.arange(3)==0,1,1),max(6,sz[long_]/9),seed%9973)-.5
                chip=np.clip(rock.noise(P,max(3,r*4),seed%7919)-.62,0,1)*corner
                if worn:
                    al=x[:,long_]*sz[long_]; b0=np.sort(sz)[0]
                    big=rock.noise(P,26,seed%8123)-.42; small=rock.noise(P,6,seed%7411)-.5
                    move=big*min(.16*b0,2.2)+small*min(.05*b0,.6)-np.clip(rock.noise(P,9,seed%7919)-.55,0,1)*corner*min(.5*b0,4)
                    if fx!=long_ and level<2:
                        k=3-fx-long_; u=x[:,k]; dig=np.zeros(len(u))
                        for c in cr[fx,end]:
                            t_=np.clip(np.minimum((x[:,long_]-c[1])*sz[long_]/8,(c[2]-x[:,long_])*sz[long_]/8),0,1) if 0<c[1] and c[2]<1 else np.clip((c[2]-x[:,long_] if c[1]<=0 else x[:,long_]-c[1])*sz[long_]/14,0,1)
                            t_=t_*np.clip(np.minimum(al-r,sz[long_]-r-al)/2,0,1)
                            dig=np.maximum(dig,c[3]*t_*np.clip(1-abs(u-c[0])*sz[k]/c[4],0,1))
                        move=move-dig
                        bump=np.clip(np.minimum(u,1-u)*sz[k]/(r+1)-1,0,1)*np.clip(s[:,long_]*sz[long_]/8 if (long_,0) in uv else 1,0,1)*np.clip((1-s[:,long_])*sz[long_]/8 if (long_,1) in uv else 1,0,1); side=unit(CC[:,1,0,0]-CC[:,0,0,0] if k==0 else CC[:,0,1,0]-CC[:,0,0,0] if k==1 else CC[:,0,0,1]-CC[:,0,0,0])
                        P=P+side*((rock.noise(np.stack([al,al*0+fx*31+end*7,al*0],1),17,seed%6007)-.5)*bump*min(1.6,.12*sz[k]))[:,None]
                    P=P+W*(move if worn==1 else np.where(move<-1,move,move*.45))[:,None]
                    for e_ in (0,1):                               # splintered ends: they stand out by strips along the grain
                        if (long_,e_) not in uv: continue
                        w_=np.clip(1-(al if e_==0 else sz[long_]-al)/9,0,1); cs=[k for k in range(3) if k!=long_]; g_=loc2[:,cs]
                        strip=rock.noise(np.stack([g_[:,0],g_[:,1]*.45,g_[:,0]*0+e_*50],1),1.7,seed%5003); wide_=rock.noise(np.stack([g_[:,0],g_[:,1],g_[:,0]*0+e_*90],1),9,seed%4001)
                        strip=np.clip((strip-.5)*2.4+.5,0,1); out_=(strip*5.2+wide_*4-2.2)*min(1,b0/9)*(1 if worn==1 else .22)
                        P=P+JJ[:,long_]*((1 if e_ else -1)*out_*w_)[:,None]
                else: P=P+W*((h*amp)-chip*min(3.2*r,2.4))[:,None]
                f=uv.get((fx,end))
                a,bb=np.clip(x[:,q[0]],0,1),np.clip(x[:,q[1]],0,1)
                if f is None or inner:                              # the side between two boards: the picture beside the seam
                    F=uv.get((ax,1),uv.get((ax,0))); y=x.copy(); depth=(x[:,ax] if end else x[:,ax]); y[:,cut]=(hi[cut]-(.12+.3*(1-depth))*(hi[cut]-lo[cut]) if end else lo[cut]+(.12+.3*(1-depth))*(hi[cut]-lo[cut]))
                    T=lerp(F,np.clip(y[:,o[0]],0,1),np.clip(y[:,o[1]],0,1))
                elif many_ and fx!=2:
                    a,bb=np.clip(y_[:,q[0]],0,1),np.clip(y_[:,q[1]],0,1); T=np.zeros((len(x),2))
                    for z,(c_,u_) in enumerate(segs):
                        w_=sj==z
                        if (fx,end) in u_: T[w_]=lerp(u_[fx,end],a[w_],bb[w_])
                else: T=lerp(f,a,bb)
                k_=3-fx-long_; nu,nv=len(U),len(V); i=np.arange(nu*nv).reshape(nu,nv); q0,q1,q2,q3=i[:-1,:-1].ravel(),i[1:,:-1].ravel(),i[1:,1:].ravel(),i[:-1,1:].ravel()
                t=np.concatenate([np.stack([q0,q1,q2],1),np.stack([q0,q2,q3],1)])
                for z,e_ in enumerate(rim):
                    row=(i[-1 if e_ else 0] if k_==q[1] else i[:,-1 if e_ else 0]); far_=nu*nv+z*len(Y)+np.arange(len(Y)); a_=b_=0; more=[]
                    while a_<len(row)-1 or b_<len(far_)-1:
                        if b_==len(far_)-1 or (a_<len(row)-1 and Z[a_+1]<=Y[b_+1]): more.append((row[a_],row[a_+1],far_[b_])); a_+=1
                        else: more.append((row[a_],far_[b_+1],far_[b_])); b_+=1
                    more=np.array(more); same=lambda x:(np.cross(P[x[:,1]]-P[x[:,0]],P[x[:,2]]-P[x[:,0]])*W[x].sum(1)).sum()>=0
                    t=np.concatenate([t,more if same(more)==same(t[:2*(nu-1)*(nv-1)]) else more[:,::-1]])
                g=np.cross(P[t[:,1]]-P[t[:,0]],P[t[:,2]]-P[t[:,0]])
                if (g*W[t].sum(1)).sum()<0: t=t[:,::-1]; g=-g
                ok=np.linalg.norm(g,axis=1)>1e-5; t,g=t[ok],g[ok]
                M=np.zeros_like(P); np.add.at(M,t.reshape(-1),np.repeat(g,3,0)); M=unit(unit(M+1e-9)*(.85 if worn else .6)+W*(.15 if worn else .4))
                out.append(np.concatenate([P,M,T],1)[t])
                if faces is not None: faces+=[(fx,end) if (fx,end) in uv else (ax,1)]*len(t)
    return np.concatenate(out)
def most(v,places):
    """triangles at most: more for what is longer than 12 m"""
    return MOST[v]*max(1,np.ptp(places,axis=0).max()/1200)
def pieces(m):
    """triangles n x 3 x (place, picture, normal) of all parts, their part, their connected piece"""
    al=np.concatenate([np.concatenate([a,q],2) for (_,a),q in zip(m.parts,m.normals)]); of=np.concatenate([np.full(len(a),k) for k,(_,a) in enumerate(m.parts)])
    _,i=np.unique(al[...,:3].reshape(-1,3).round(1),axis=0,return_inverse=True); t=i.reshape(-1,3); return al,of,rock.pieces(t,i.max()+1)[t[:,0]]
def shaped(tri):
    """these triangles as something boards() can make, or None"""
    for x in (tri,blunt(tri)):
        if box(x) or chain(x): return x
def kind(m):
    """whether nearly all of it is boxes, straight or bent; a fence: every piece"""
    al,_,pc=pieces(m); w=np.linalg.norm(np.cross(al[:,1,:3]-al[:,0,:3],al[:,2,:3]-al[:,0,:3]),axis=1)
    return sum(w[pc==c].sum() for c in np.unique(pc) if shaped(al[pc==c][...,:5]) is not None)>(.999 if FENCE.search(m.name) else .4 if m.name in MIXED else .85)*w.sum()
def boards2(m,tri,ks,fine,rng,worn,level):
    """a piece may show several pictures: each made triangle goes with the picture of the side it lies on"""
    main=np.bincount(ks,np.linalg.norm(np.cross(tri[:,1,:3]-tri[:,0,:3],tri[:,2,:3]-tri[:,0,:3]),axis=1)).argmax()
    F=[]; s=shaped(tri[...,:5])
    if s is None: return None
    x=boards(m.parts[main][0],s,fine,rng,F,worn,level)
    if len(np.unique(ks))==1: return [(ks[0],x)]
    tri=tri[...,:5]; b=box(s); segs=[b[:2]] if b else chain(s); face={}
    for C,uv in segs:
        for ax,end in uv:
            q=C.take(end,ax).reshape(-1,3); on=[(abs(tr[:,None,:3]-q[None]).max(2).min(1)<.11).all() for tr in tri]
            if any(on): face[ax,end]=np.bincount(ks[on]).argmax()
    lab=np.array([face.get(f,main) for f in F]); return [(k,x[lab==k]) for k in np.unique(lab)]
def build(m):
    """as rock.build"""
    al,of,pc=pieces(m); worn=bool(FENCE.search(m.name)); versions=[]
    way=(np.cross(al[:,1,:3]-al[:,0,:3],al[:,2,:3]-al[:,0,:3])*al[...,5:].sum(1)).sum()
    for v,until in enumerate(UNTIL):
        fine=(6.,14.,1e4)[min(v,2)] if not worn else (5.,9.,60.)[min(v,2)]
        while True:
            out=[[] for _ in m.parts]; rng=np.random.default_rng(zlib.crc32(m.name.encode()))
            for c in np.unique(pc):
                seed=int(rng.integers(1<<30)); on=pc==c; made=v<3 and boards2(m,al[on],of[on],fine,np.random.default_rng(seed),worn,v)
                if made:
                    for k,x in made: out[k].append(x if way>=0 else x[:,::-1])
                else:                                             # its other pieces stay the game's
                    x=soft.rounded(np.concatenate([al[on][...,[0,1,2,5,6,7,3,4]],np.repeat(of[on],3).reshape(-1,3,1)],2),(4,2,1,1)[v])
                    for k in np.unique(of[on]): out[k].append(x[x[:,0,8].round()==k][...,:8])
            if worn or v>1 or sum(len(x) for q in out for x in q)<=most(v,al[...,:3].reshape(-1,3))*LARGE.get(m.name,1) or fine>200: break
            fine*=1.4
        vs,ix,subs,base,first=[],[],[],0,0
        for k,x in enumerate(out):
            u,back=np.unique(np.concatenate(x).reshape(-1,8).astype('<f4'),axis=0,return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1)+base); subs.append((rock.GAME+k,first,back.size)); base+=len(u); first+=back.size
        versions.append((until,np.concatenate(vs),np.concatenate(ix).astype('<u4'),subs))
    return versions,0
