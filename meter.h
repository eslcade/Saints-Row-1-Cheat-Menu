/* SR1 Story Menu - offline story mode. Shared calibration and meter logic.
   No process pointers, addresses or user-specified byte values are stored on disk. */
#ifndef SR1_METER
#define SR1_METER
typedef unsigned int U;
typedef unsigned short Half;
typedef unsigned long long Address;
typedef unsigned char Byte;
typedef union { U u; float f; } Bits;
enum { HP=0, RUN=1, REP=2, BAR=2000, BOOST=20000 };
enum { PLAIN, SWAPPED, REAL, SWAPPED_REAL };
enum { WORDS=16384, MAX_SEGMENTS=131072, MAX_MATCH=120000, MAX_RUNS=16777216 };
typedef struct { Address addr, pool; U n, first, end; } Segment;
typedef struct { Half word, count; U raw; } Run;
typedef struct { Address addr,pool; U first,last; int fmt; } Match;
typedef struct {
    int kind, bars, stage, extra;
    U segments,runs,matches;
    Segment *blocks;
    Run *list;
    Match *items;
} Learning;

static U flip(U v) {
    return (v<<24)|((v&0xff00)<<8)|((v>>8)&0xff00)|(v>>24);
}
static float decode(U raw,int f) {
    Bits b; b.u=(f&1)?flip(raw):raw;
    if(f&2) {
        /* Reject negatives, infinities, denormal floats and NaN. */
        if (b.u && (b.u<0x38800000u || b.u>=0x49800000u))return -1.f;
        return b.f;
    }
    return b.u<=1000000u?(float)b.u:-1.f;
}
static U packPoints(U value,int f) {
    Bits b;
    if(f&2)b.f=(float)value;
    else b.u=value;
    return (f&1)?flip(b.u):b.u;
}
static int points(float a) {
    return a>=0 && a<100*BAR && (float)(U)a==a;
}
static int plausible(int k,int bars,float a) {
    if(k==REP)return a>=bars*BAR && a<(bars+1)*BAR && points(a);
    if(a<=0 || a>60000)return 0;
    if(a==1 || a==100 || a==1000)return 1;
    if(k==RUN && a>=2 && a<=60 && (float)(U)(a*4)==a*4)return 1;
    if(k==HP && a>=25 && a<=5000 && (U)a%5==0 && (float)(U)a==a)return 1;
    return k==RUN && a>=50 && (U)a%50==0 && (float)(U)a==a;
}
static int initial(U raw,int k,int bars) {
    if(!raw)return k==REP && bars==0;
    U a=raw,b=flip(raw);
    if(k==REP) {
        U lo=(U)bars*BAR,hi=lo+BAR;
        if((a>=lo && a<hi)||(b>=lo && b<hi))return 1;
        if((a&63u) && (b&63u))return 0;
        return plausible(k,bars,decode(raw,REAL)) || plausible(k,bars,decode(raw,SWAPPED_REAL));
    }
    if(a>=2 && a<=60000 && plausible(k,bars,(float)a))return 1;
    if(b>=2 && b<=60000 && plausible(k,bars,(float)b))return 1;
    if(!(a&255u) && plausible(k,bars,decode(raw,REAL)))return 1;
    return !(b&255u) && plausible(k,bars,decode(raw,SWAPPED_REAL));
}
/* The first pass keeps only plausible full meters or points in the given HUD
   band. Identical adjacent values are run-length encoded; everything else
   is immediately discarded. No RAM dumps are saved. */
static int capture(Learning *l,Address addr,Address pool,const U *p,U n) {
    U first=l->runs;
    if(n>WORDS)return 0;
    for(U i=0;i<n;){
        U v=p[i],j=i+1;
        while(j<n && p[j]==v)j++;
        if(initial(v,l->kind,l->bars)){
            if(l->runs>=MAX_RUNS)return 0;
            Run *r=l->list+l->runs++;
            r->word=(Half)i;r->count=(Half)(j-i);r->raw=v;
        }
        i=j;
    }
    if(l->runs>first){
        if(l->segments>=MAX_SEGMENTS)return 0;
        Segment *s=l->blocks+l->segments++;
        s->addr=addr;s->pool=pool;s->n=n;s->first=first;s->end=l->runs;
    }
    return 1;
}
static int tag(float amount){
    return amount>=500 && amount<=1000 && amount==(float)(U)amount && (U)amount%50==0;
}
static int firstChange(int k,int bars,float before,float now) {
    if(k==REP)return points(now) && (bars?now==before-BAR:tag(now-before));
    return now>=before*0.51f && now<=before*0.99f;
}
static int compareBlock(Learning *l,const Segment *s,const U *p){
    for(U r=s->first;r<s->end;r++){
        const Run *run=l->list+r;
        for(U i=run->word;i<(U)run->word+run->count;i++){
            if(run->raw==p[i])continue;
            for(int f=0;f<4;f++){
                float x=decode(run->raw,f),y=decode(p[i],f);
                if(x==1 && f<REAL && l->kind!=REP)continue;
                if(!plausible(l->kind,l->bars,x) || !firstChange(l->kind,l->bars,x,y))continue;
                if(l->matches>=MAX_MATCH)return 0;
                Match *m=l->items+l->matches++;
                m->addr=s->addr+4*i;m->pool=s->pool;m->first=run->raw;m->last=p[i];m->fmt=f;
            }
        }
    }
    return 1;
}
static int nextChange(const Learning *l,const Match *m,U raw) {
    float a=decode(m->first,m->fmt),b=decode(m->last,m->fmt),c=decode(raw,m->fmt);
    if(l->kind==REP) {
        if(!points(c))return 0;
        if(l->stage==2)return l->bars?raw==m->first:(tag(c-b) && c-b==b-a);
        if(l->extra==1)return c==b-BAR;
        if(l->extra==2)return c==b+BAR;
        return tag(c-b);
    }
    if(l->stage==2)return c>=a*.08f && c<=a*.49f && c<=b-a*.11f;
    if(l->stage==3)return raw==m->first;
    if(l->stage==4)return c>=a*.16f && c<=a*.91f;
    return raw==m->first;
}
/* A single write may restore the measured maximum, or add exactly ten bars.
   No freezing at zero, no revival and no writes into the 99x range. */
enum { BAD=-1, LIMIT=-2, SAME=0, CHANGE=1 };
static int desired(int kind,const Match *m,U current,U *next) {
    float value=decode(current,m->fmt);
    if(kind==REP){
        if(!points(value))return BAD;
        if(value+BOOST>=99*BAR)return LIMIT;
        *next=packPoints((U)value+BOOST,m->fmt);
        return CHANGE;
    }
    float full=decode(m->first,m->fmt);
    if(!plausible(kind,0,full) || value<=0 || value>full)return BAD;
    if(current==m->first)return SAME;
    *next=m->first;
    return CHANGE;
}
#endif
