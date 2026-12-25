#!/usr/bin/env python3
"""Differential fuzzer for hackcc.

Generates random C programs, runs each on hackemu at several optimization
levels, and compares the result with the same program compiled by the host g++
against host.h, a model of the target's types (16-bit char/short/int, 32-bit
long, 64-bit long long, IEEE float and double). The model exits on undefined behaviour and such programs are skipped.

  fuzz.py [-t SECONDS] [-s FIRST_SEED] [-j JOBS] [--keep DIR] [-O LEVEL ...] [-w]

With -w, the programs also use the 64-bit long long.

Failing programs are kept in DIR; rerun one with `-t 0 -s SEED`.
"""
import argparse,concurrent.futures as cf,itertools,pathlib,random,re,subprocess,sys,tempfile,time

HERE=pathlib.Path(__file__).resolve().parent
ROOT=HERE.parents[2]
sys.path.insert(0,str(HERE.parent))
from emulator import HACKEMU
TY=['i16','u16','i32','u32'];MK={'i16':'K','u16':'UK','i32':'LK','u32':'ULK','i64':'LLK','u64':'ULLK'}
WIDE=['i64','u64'];BITS={'u16':16,'u32':32,'u64':64}
EDGE={'i16':[0,1,-1,2,7,32767,-32767,100,-300,255,16,1000],'u16':[0,1,2,65535,32768,32767,255,10,4096,3],
'i32':[0,1,-1,65535,65536,-65536,2147483647,-2147483647,32768,100000,-70000],'u32':[0,1,65535,65536,4294967295,2147483648,1000000,7],
'i64':[0,1,-1,65536,-65536,4294967295,4294967296,-4294967296,281474976710656,9223372036854775807,-9223372036854775807,100000],'u64':[0,1,65535,4294967296,4294967295,18446744073709551615,9223372036854775808,281474976710655,10]}
FT=['f32','f64'];FEDGE=['0.0','1.0','0.5','-1.5','3.0','0.1','1e10','-1e-5','16777217.0','1e-30','7e30','65536.0','2147483647.0','1e300','4.9e-324','-0.0','33.25']
class G:
    def __init__(s,seed,wide=False): s.wide=wide;s.it=TY+WIDE if wide else TY;s.r=random.Random(seed);s.lv=[];s.n=0;s.loop=0;s.fn=[];s.depth=0;s.fl=s.r.random()<.5;s.ty=s.it+FT if s.fl else s.it
    def const(s,t):
        r=s.r
        if t in FT:
            v=r.choice(FEDGE) if r.random()<.5 else repr(r.uniform(-1000,1000)) if r.random()<.7 else f'{r.uniform(-9,9):.9f}e{r.randint(-36,36)}'
            return f'FK({v}F)' if t=='f32' and not any(x in v for x in('300','324')) else f'DK({v})'
        v=r.choice(EDGE[t]) if r.random()<.6 else r.randint(*{'i16':(-32767,32767),'u16':(0,65535),'i32':(-2**31+1,2**31-1),'u32':(0,2**32-1),'i64':(-2**63+1,2**63-1),'u64':(0,2**64-1)}[t])
        if r.random()<.3: v=r.randint(0,20)
        return f'{MK[t]}({v})' 
    def lval(s,t=None):
        c=[(e,ty) for e,ty in s.lv if ty==t or t is None and ty in s.it]
        if c and s.r.random()<.75: return s.r.choice(c)
        t=t or s.r.choice(s.it);i=s.idx()
        return s.r.choice([(f'ga_{t}[{i}]',t),(f'gs.m_{t}',t),(f'gp->m_{t}',t),(f'gt[{i}].m_{t}',t),(f'gp->a_{t}[{i}]',t),(f'pp_{t}[{i}][0]',t),(f'(*pp_{t}[{i}])',t),(f'g_{t}',t)])
    def idx(s):
        if s.depth>1 or s.r.random()<.5: return str(s.r.randint(0,3))
        s.depth+=1;e=s.any(1);s.depth-=1
        return f'X({e}&K(3))'
    def any(s,d): return s.ex(d,s.r.choice(s.it))
    def fex(s,d,t):
        """a floating-point expression; t is only a hint for leaves"""
        r=s.r
        if d<=0 or r.random()<.15: return s.const(t) if r.random()<.35 else s.lval(t)[0]
        k=r.random();a=lambda:s.fex(d-1,t if r.random()<.8 else r.choice(FT))
        if k<.6: return f'({a()}{r.choice("+-*/+-*")}{a()})'
        if k<.75:
            x,y=a(),s.any(d-1)
            return f'({x}{r.choice("+-*")}{y})' if r.random()<.5 else f'({y}{r.choice("+-*/")}{x})'
        if k<.82: return f'(-{a()})'
        if k<.9: return f'({s.cond(d-1)}?({t})({a()}):({t})({a()}))'
        return f'(({r.choice(FT)})({a() if r.random()<.5 else s.any(d-1)}))'
    def cond(s,d):
        r=s.r
        if s.fl and r.random()<.3: return s.fex(d,r.choice(FT)) if r.random()<.3 else f'({"!" if r.random()<.3 else ""}({s.fex(d,r.choice(FT))}{r.choice(["<","<=",">",">=","==","!="])}{s.fex(d,r.choice(FT))}))'
        return s.any(d)
    def ex(s,d,t):
        """an expression; t is only a hint for leaves"""
        r=s.r
        if t in FT: return s.fex(d,t)
        if s.fl and d>0 and r.random()<.12: return f'(({t})({s.fex(d-1,r.choice(FT))}))' if r.random()<.5 else f'({s.fex(d-1,r.choice(FT))}{r.choice(["<","<=",">",">=","==","!="])}{s.fex(d-1,r.choice(FT))})'
        if d<=0 or r.random()<.12: return s.const(t) if r.random()<.35 else s.lval(t)[0]
        k=r.random();a=lambda:s.ex(d-1,t if r.random()<.8 else r.choice(s.it))
        if k<.40: return f'({a()}{r.choice("+-*&|^+-&|^")}{a()})'
        if k<.48:
            u=r.choice(['u16','u32','i16','i32']+(WIDE*2 if s.wide else []));b=s.ex(d-2,u)
            return f'({a()}{r.choice("/%")}{r.choice([f"({b}|{MK[u]}(1))",MK[u]+"("+str(r.choice([1,2,3,7,8,10,16,256,1000]))+")"])})'
        if k<.58:
            u=r.choice(['u16','u32']+(['u64']*2 if s.wide else []));n=r.choice([str(r.randint(0,BITS[u]-1)),None])
            sh=f'K({n})' if n else f'({s.any(1)}&K({BITS[u]-1}))'
            return f'(({u})({a()}){r.choice(["<<",">>"])}{sh})'
        if s.wide and k<.63 and r.random()<.5: return f'((i64)({a()})>>K({r.randint(0,63)}))'
        if k<.63: return f'((i32)({a()})>>K({r.randint(0,31)}))' if r.random()<.5 else f'((i16)({a()})>>K({r.randint(0,15)}))'
        if k<.74: return f'({a()}{r.choice(["<","<=",">",">=","==","!="])}{a()})'
        if k<.80: return f'B2({s.cond(d-1)}{r.choice(["&&","||"])}{s.cond(d-1)})'
        if k<.86: return f'({s.cond(d-1)}?({t})({a()}):({t})({a()}))'
        if k<.91: return f'({r.choice(["-","~","!"])}{a()})'
        return f'(({r.choice(s.it)})({a()}))'
    def stmts(s,n,d): return ''.join(s.st(d) for _ in range(n))
    def st(s,d):
        r=s.r;k=r.random()
        l,t=s.lval(r.choice(FT) if s.fl and r.random()<.4 else None)
        if s.fn and r.random()<.12:
            f,ps,rt=r.choice(s.fn);return f'{{{rt} rv={f}('+','.join(f'({p})({s.ex(2,p)})' for p in ps)+f');{l}=({t})(rv);}}\n'
        if d>0 and r.random()<.2:
            # a local pointer into a global array, used several times
            s.n+=1;p=f'e{s.n}';sv=len(s.lv);z=s.r.randint(0,1);i=f'X({s.any(1)}&K({3-z}))' if r.random()<.7 else str(r.randint(0,3-z))
            if r.random()<.5: T,A='struct N','gn';m=[('m_a','i16'),('m_b','u16'),('m_c','i32'),('m_d','i16')]
            else: T,A='struct S','gt';m=[(f'm_{t}',t) for t in s.ty]+[(f'a_{t}[{r.randint(0,3)}]',t) for t in s.ty]
            if r.random()<.25: t=r.choice(s.ty);T,A,m=t,f'ga_{t}',None
            for q in range(z+1): s.lv+=[(f'{p}[{q}].{x}' if q else f'{p}->{x}',t) for x,t in m] if m else [(f'{p}[{q}]',T)]
            b=''.join(f'{x}=({t})({s.ex(2,t)});\n' for x,t in r.sample(s.lv[sv:],min(3,len(s.lv)-sv)) if r.random()<.6)
            b+=s.stmts(2,d-1);del s.lv[sv:]
            return f'{{{T} *{p}={r.choice([f"&{A}[{i}]",f"{A}+{i}"])};\n{b}}}\n'
        if d<=0 or k<.45: return f'{l}=({t})({s.ex(3,t)});\n'
        if k<.62: return f'{l}{r.choice(["+=","-=","*=","/="] if t in FT else ["+=","-=","^=","&=","|=","*="])}{s.ex(2,t)};\n'
        if k<.68: return f'{r.choice(["++","--"])}{l};\n' if r.random()<.5 else f'{l}{r.choice(["++","--"])};\n'
        if k<.80: return f'if({s.cond(2)}){{\n{s.stmts(2,d-1)}}}'+(f'else{{\n{s.stmts(1,d-1)}}}\n' if r.random()<.6 else '\n')
        if k<.90 and s.loop<2:
            s.loop+=1;s.n+=1;i=f'q{s.n}'
            sv=len(s.lv);c=r.choice([1,3,5]);T=r.choice(s.it)
            b=s.stmts(2,d-1);x=f'ga_{t}[X({i}&K(3))]=({t})({i});\n'
            s.loop-=1
            extra=f'if({s.cond(1)}) {r.choice(["break","continue"])};\n' if r.random()<.4 else ''
            return f'{{{T} {i};for({i}=({T})K(0);{i}<K({c});++{i}){{\n{b}{extra}{x}}}}}\n'
        if k<.95:
            cs=''.join(f'case {c}:{s.st(0)}'+('break;\n' if r.random()<.7 else '') for c in r.sample(range(8),3))
            return f'switch(X({s.any(1)}&K(7))){{\n{cs}default:{s.st(0)}}}\n'
        return f'gt[{r.randint(0,3)}]=gt[{r.randint(0,3)}];\n' if r.random()<.5 else f'gs=*gp;gp=&gt[{r.randint(0,3)}];\n'
    def func(s,i):
        r=s.r;ps=[r.choice(s.ty) for _ in range(r.randint(0,4))];rt=r.choice(s.ty)
        s.lv=[(f'p{j}',p) for j,p in enumerate(ps)];loc=''
        for j in range(r.randint(1,6)):
            t=r.choice(s.ty);loc+=f'{t} v{j}=({t})({s.const(t)});\n';s.lv.append((f'v{j}',t))
        if r.random()<.4: loc+='struct S ls;i16 la[12];ls=gs;la[0]=K(1);la[1]=K(-5);la[2]=la[3]=K(77);la[11]=K(9);\n';s.lv+=[('ls.m_i32','i32'),('ls.m_u16','u16'),('ls.a_u32[2]','u32'),('la[2]','i16'),('la[11]','i16')]
        if r.random()<.3 and s.lv: 
            n,t=r.choice(s.lv);loc=f'{t} *lp;\n{loc}lp=&{n};\n';s.lv.append(('lp[0]',t))
            if r.random()<.5: loc=f'{t} **lq;\n{loc}lq=&lp;\n';s.lv.append(('lq[0][0]',t))
        body=s.stmts(r.randint(2,6),2)
        ret=s.ex(2,rt);s.fn.append((f'f{i}',ps,rt))
        return f'{rt} f{i}('+(','.join(f'{p} p{j}' for j,p in enumerate(ps)) or 'void')+f'){{\n{loc}{body}return ({rt})({ret});\n}}\n'
    def prog(s):
        d='struct S{'+''.join(f'{t} m_{t};{t} a_{t}[4];' for t in s.r.sample(s.ty,len(s.ty)))+'};\nstruct S gs,gt[4],*gp;\nstruct N{i16 m_a;u16 m_b;i32 m_c;i16 m_d;} gn[4];\n'
        for t in s.ty: d+=f'{t} g_{t};{t} ga_{t}[4]={{{",".join(s.const(t) for _ in range(4))}}};{t} *pp_{t}[4]={{&ga_{t}[1],&g_{t},&gt[2].m_{t},&gs.a_{t}[3]}};\n'
        h=lambda t:'HD' if t in FT else 'HQ' if t in WIDE else 'H'
        n=s.r.randint(1,4);fs=''.join(s.func(i) for i in range(n))
        chk='u16 h;\n#define H(x) h=(u16)((h<<K(1))^(h>>K(15))^(u16)(x)^(u16)((u32)(x)>>K(16)))\n'+('void HQ(u64 x){H((u32)(x));H((u32)(x>>K(32)));}\n' if s.wide else '')+'void HD(f64 x){int i;union{f64 d;WORD w[4];}u;if(x!=x){H(K(77));return;}u.d=x;for(i=0;i<4;i++)H(UW(u.w[i]));}\n'
        m='int main(void){int k;\ngp=&gt[1];h=UK(1);\n'
        for f,ps,rt in s.fn:
            # H() evaluates its argument twice
            for _ in range(2): m+=f'{{{rt} rv={f}('+','.join(f'({p}){s.const(p)}' for p in ps)+f');{h(rt)}(rv);}}\n'
        m+='for(k=0;k<4;k++){H(gn[k].m_a);H(gn[k].m_b);H(gn[k].m_c);H(gn[k].m_d);'+''.join(f'H(ga_{t}[k]);H(gt[k].m_{t});H(gs.a_{t}[k]);H(gt[k].a_{t}[3-k]);' for t in TY)+''.join(f'HQ((u64)(ga_{t}[k]));HQ((u64)(gt[k].m_{t}));HQ((u64)(gs.a_{t}[k]));' for t in s.ty if t in WIDE)+''.join(f'HD(ga_{t}[k]);HD(gt[k].m_{t});HD(gs.a_{t}[k]);' for t in s.ty if t in FT)+'}\n'+''.join(f'{h(t)}(g_{t});{h(t)}(gs.m_{t});' for t in s.ty)
        m+='\n#ifdef HOST\nprintf("%d\\n",(int)h.v);return 0;\n#else\nreturn h;\n#endif\n}\n'
        return d+chk+fs+m

def one(seed,levels,work,wide=False):
    """Return (seed, outcome, message)."""
    src=G(seed,wide).prog();sel=random.Random(seed^77)
    base=work/f's{seed}';c=base.with_suffix('.c');cc=base.with_suffix('.cc')
    # char, short and int are interchangeable on this target
    t,u=(sel.choice(['int','int','short','char']) for _ in range(2))
    c.write_text('#define WIDE\n'*wide+f'#define T16 {t}\n#define TU16 unsigned {u}\n#include "{HERE}/target.h"\n'+src)
    cc.write_text(f'#define HOST\n#include "{HERE}/host.h"\n'+src)
    files=[c,cc,base]
    def done(outcome,message=''):
        if outcome!='BAD':
            for f in files: f.unlink(missing_ok=True)
        return seed,outcome,message
    subprocess.run(['g++','-w','-O0',str(cc),'-o',str(base)],check=True)
    try: q=subprocess.run([str(base)],capture_output=True,text=True,timeout=2)
    except subprocess.TimeoutExpired: return done('skipped')
    if q.returncode: return done('skipped')
    want=int(q.stdout);bad=[]
    for o in levels:
        rom=work/f's{seed}_{o}.hack';files+=[rom,pathlib.Path(str(rom)+'.map')]
        p=subprocess.run([str(ROOT/'scripts/hack-cc'),f'-O{o}',str(c),'-o',str(rom)],capture_output=True,text=True,timeout=60)
        if p.returncode: bad.append(f'-O{o}: {p.stderr.strip()[-160:]}');continue
        e=subprocess.run([str(HACKEMU),'-n','60000000','-d','R13',str(rom)],capture_output=True,text=True)
        m=re.search(r'RAM\[\s*13\]\s*=\s*(-?\d+)',e.stdout)
        got=int(m.group(1))&0xffff if m and not e.returncode else f'emulator exit {e.returncode}'
        if got!=want: bad.append(f'-O{o}: got {got}, want {want}')
    return done('BAD','; '.join(bad)) if bad else done('ok')

def main():
    ap=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-t','--time',type=float,default=30);ap.add_argument('-s','--seed',type=int)
    ap.add_argument('-j','--jobs',type=int,default=4);ap.add_argument('--keep',type=pathlib.Path)
    ap.add_argument('-O',dest='levels',action='append')
    ap.add_argument('-w','--wide',action='store_true')
    a=ap.parse_args();levels=a.levels or ['0','1','2','s']
    first=a.seed if a.seed is not None else random.randrange(10**8)
    work=a.keep or pathlib.Path(tempfile.mkdtemp(prefix='hackfuzz-'));work.mkdir(parents=True,exist_ok=True)
    t0=time.time();count={};seeds=itertools.count(first);n=0
    with cf.ThreadPoolExecutor(a.jobs) as ex:
        run=set()
        while run or n==0 or time.time()-t0<a.time:
            while len(run)<a.jobs and (n==0 or time.time()-t0<a.time): run.add(ex.submit(one,next(seeds),levels,work,a.wide));n+=1
            finished,run=cf.wait(run,return_when=cf.FIRST_COMPLETED)
            for f in finished:
                seed,k,m=f.result();count[k]=count.get(k,0)+1
                if k=='BAD': print(f'seed {seed}: {m}',flush=True)
    print(f'{count} seeds {first}..{first+n-1}'+(f'; failures in {work}' if count.get('BAD') else ''))
    if not count.get('BAD') and not a.keep: work.rmdir()
    return bool(count.get('BAD'))

if __name__=='__main__': sys.exit(main())
