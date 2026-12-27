#include "lab.h"

/* A result bit denotes one legal joint row. Working with a fixed input
 * leaves just the possible outputs at that input. */
enum { PATTERNS=37 };
typedef struct { const QfNode *node; unsigned rows; } Pattern;

static const QfNode *get(Front *f,const char *format,unsigned i)
{
    char name[24];
    snprintf(name,sizeof name,format,i);
    unsigned id=qf_instance(f,name);
    CHECK(id!=QF_BOTTOM && structural_only(f,&f->insts.v[id]));
    return f->insts.v[id].node;
}

static bool predicate(unsigned pattern,unsigned row)
{
    if (pattern<27) {
        for (unsigned i=0;i<3;i++,pattern/=3,row/=2)
            if (pattern%3<2 && pattern%3!=row%2) return false;
        return true;
    }
    unsigned x=row&1,y=row>>1&1,z=row>>2;
    if (pattern==36) return x==y && y==z;
    unsigned pair=(pattern-27)/3;
    bool shared[]={x==y,x==z,y==z};
    unsigned other[]={z,y,x};
    return shared[pair] && (pattern%3==2 || other[pair]==pattern%3);
}

static Front *load(Pattern *p,bool nominal)
{
    const char *values[]={"false","true","bool"};
    const char *alias[]={"SameXY","SameXZ","SameYZ"};
    Buf src={0};
    for (unsigned i=0;i<8;i++)
        qf_buf_printf(&src,"row%u: #Row & {x:%s,y:%s,z:%s}\n",i,
                      values[i&1],values[i>>1&1],values[i>>2]);
    for (unsigned i=0;i<27;i++)
        qf_buf_printf(&src,"p%u: #Row & {x:%s,y:%s,z:%s}\n",i,
                      values[i%3],values[i/3%3],values[i/9]);
    const char *sharing[]={"y:.x","z:.x","z:.y"};
    for (unsigned i=0;i<9;i++) {
        if (nominal) qf_buf_printf(&src,"p%u: #%s & {%c:%s}\n",27+i,alias[i/3],"zyx"[i/3],values[i%3]);
        else qf_buf_printf(&src,"p%u: #Row & {%s,%c:%s}\n",27+i,sharing[i/3],"zyx"[i/3],values[i%3]);
    }
    qf_buf_puts(&src,nominal ? "p36: #Same\n":"p36: #Row & {y:.x,z:.x}\n");
    Front *f=load_source("proto/interfaces/modes.quad",src.s);
    qf_buf_free(&src);
    QfStore *out=qf_store_new();
    for (unsigned i=0;i<PATTERNS;i++) {
        p[i].node=get(f,"p%u",i);
        for (unsigned j=0;j<8;j++) {
            bool ok=qf_unify(f->op,p[i].node,get(f,"row%u",j),out,NULL)!=NULL;
            CHECK(ok==predicate(i,j));
            if (ok) p[i].rows|=1u<<j;
        }
        CHECK(p[i].rows);
        for (unsigned j=0;j<i;j++) CHECK(p[i].rows!=p[j].rows);
    }
    qf_store_free(out);
    return f;
}

/* All ground rows whose inputs occur in the required relation. */
static unsigned domain(unsigned required,unsigned inputs)
{
    unsigned mask=0;
    for (unsigned x=0;x<8;x++) if (required&(1u<<x))
        for (unsigned y=0;y<8;y++) if (!((x^y)&inputs)) mask|=1u<<y;
    return mask;
}

typedef struct { bool legal, exact, enclosure; } Fit;

static Fit fit(unsigned r,unsigned e,unsigned inputs)
{
    bool cover=!(r&~domain(e,inputs));
    bool allowed=!(e&domain(r,inputs)&~r);
    bool encloses=!(r&~e);
    return (Fit){cover && allowed,allowed && encloses,encloses};
}

/* Independent conditional check. Fix each input using a typed pattern
 * and compare the two restricted results through actual subsumption. */
static Fit conditional(Front *f,QfStore *out,Pattern *p,unsigned i,unsigned j,unsigned inputs)
{
    Fit result={true,true,true};
    for (unsigned x=0;x<8;x++) if (!(x&~inputs)) {
        unsigned code=0;
        for (unsigned b=1,power=1;b<8;b*=2,power*=3)
            code+=power*((inputs&b) ? !!(x&b):2);
        const QfNode *required=qf_unify(f->op,p[i].node,p[code].node,out,NULL);
        if (!required) continue;
        const QfNode *offered=qf_unify(f->op,p[j].node,p[code].node,out,NULL);
        if (!offered) return (Fit){0};
        bool subset,superset;
        qf_subsumes(f->op,required,offered,&subset,&superset);
        result.legal&=subset;
        result.enclosure&=superset;
        result.exact&=subset && superset;
    }
    return result;
}

static void test(bool nominal,unsigned *reference)
{
    Pattern p[PATTERNS]={0};
    Front *f=load(p,nominal);
    for (unsigned i=0;i<PATTERNS;i++) {
        if (nominal) CHECK(p[i].rows==reference[i]);
        else reference[i]=p[i].rows;
    }
    unsigned incomplete=0,strict=0,missed=0,disjoint=0;
    unsigned compatible=0,safe=0,exact=0,miss=0,extra=0,changes=0,enclosures=0;
    for (unsigned i=0;i<PATTERNS;i++) for (unsigned j=0;j<PATTERNS;j++) {
        QfStore *out=qf_store_new();
        unsigned r=p[i].rows,e=p[j].rows;
        bool match=qf_unify(f->op,p[i].node,p[j].node,out,NULL)!=NULL;
        CHECK(!match || (r&e));
        if (i==29 && j==35) CHECK((r&e)==129 && match!=nominal);
        disjoint+=!match && (r&e);
        bool subset,superset;
        qf_subsumes(f->op,p[i].node,p[j].node,&subset,&superset);
        CHECK((!subset || !(e&~r)) && (!superset || !(r&~e)));
        incomplete+=!subset && !(e&~r);
        bool accepts=false,refuses=false;
        for (unsigned in=1;in<7;in++) {
            Fit a=fit(r,e,in),b=conditional(f,out,p,i,j,in);
            CHECK((!b.legal || a.legal) && (!b.exact || a.exact) && (!b.enclosure || a.enclosure));
            missed+=a.legal && !b.legal;
            strict+=a.exact && !b.exact;
            CHECK(!a.legal || (r&e));
            CHECK(a.exact==(a.legal && a.enclosure));
            accepts|=a.legal;
            refuses|=!a.legal;
            compatible+=!!(r&e);
            safe+=a.legal;
            exact+=a.exact;
            enclosures+=a.enclosure;
            miss+=a.legal && (e&~r);
            extra+=!a.legal && !(e&~r);
        }
        changes+=accepts && refuses;
        qf_store_free(out);
    }
    /* The offer fixes x to false. That restricts the caller when x is
     * an input, and selects one valid output when x is a result. */
    CHECK(p[26].rows==255 && p[24].rows==85);
    CHECK(!fit(255,85,1).legal && fit(255,85,2).legal && !fit(255,85,2).exact);
    CHECK(fit(85,255,1).exact && !fit(85,255,2).exact);
    CHECK(miss==789 && extra==624 && changes==547);
    if (nominal) CHECK(disjoint==34 && incomplete==33 && missed==75 && strict==141);
    else CHECK(!disjoint && !incomplete && !missed && !strict);
    printf("Dispatch nominal=%d: structural misses=%u subset missed=%u conditional missed legal=%u exact=%u\n",
           nominal,disjoint,incomplete,missed,strict);
    if (!nominal) printf("Dispatch: %u queries, overlap=%u safe choice=%u exact=%u enclosure=%u "
           "global subset misses=%u unsound=%u direction-dependent pairs=%u\n",
           PATTERNS*PATTERNS*6,compatible,safe,exact,enclosures,miss,extra,changes);
    qf_free(f);
}

void modes(void)
{
    unsigned rows[PATTERNS];
    test(false,rows);
    test(true,rows);
}
