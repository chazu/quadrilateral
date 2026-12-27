#include "shape.h"
#include <time.h>

/* Compare an observation on demand, two full evaluations and one
 * differential update. One bit index names the support of a row. */
enum { POINT, DENSE, SPARSE, INCREMENTAL, METHODS, WARM=32, STEPS=512, TRIALS=7 };
typedef struct { uint16_t index; uint8_t value; } Edit;
typedef struct {
    unsigned n,method;
    Shape shape;
    uint8_t *base;
    uint16_t *product;
    uint64_t *row,*col;
} View;

static unsigned pop(uint64_t *s)
{
    CHECK(*s);
    unsigned i=(unsigned)__builtin_ctzll(*s);
    *s&=*s-1;
    return i;
}

static unsigned at(const View *v,unsigned x,unsigned y,bool transposed)
{
    return v->base[transposed ? y*v->n+x:x*v->n+y];
}

static uint64_t along(const View *v,unsigned i,bool column)
{
    return column ? v->col[i]:v->row[i];
}

static void put(View *v,unsigned x,unsigned y,unsigned value)
{
    v->base[x*v->n+y]=value;
    if (!v->row) return;
    uint64_t a=UINT64_C(1)<<x, b=UINT64_C(1)<<y;
    if (value) { v->row[x]|=b; v->col[y]|=a; }
    else { v->row[x]&=~b; v->col[y]&=~a; }
}

static unsigned query(const View *v,unsigned index)
{
    if (v->product) return v->product[index];
    unsigned i=index/v->n, j=index%v->n, count=0;
    Shape s=v->shape;
    uint64_t middle=along(v,i,s.left)&along(v,j,!s.right);
    while (middle) {
        unsigned k=pop(&middle);
        count+=at(v,i,k,s.left)*at(v,k,j,s.right);
    }
    return count;
}

static void dense(View *v)
{
    unsigned n=v->n;
    const uint8_t *restrict base=v->base;
    uint16_t *restrict product=v->product;
    memset(product,0,n*n*sizeof *product);
    for (unsigned i=0;i<n;i++) for (unsigned k=0;k<n;k++) {
        unsigned left=base[v->shape.left ? k*n+i:i*n+k];
        if (!left) continue;
        if (v->shape.right)
            for (unsigned j=0;j<n;j++) product[i*n+j]+=left*base[j*n+k];
        else
            for (unsigned j=0;j<n;j++) product[i*n+j]+=left*base[k*n+j];
    }
}

static void sparse(View *v)
{
    Shape s=v->shape;
    memset(v->product,0,v->n*v->n*sizeof *v->product);
    for (unsigned k=0;k<v->n;k++) {
        uint64_t left=along(v,k,!s.left);
        while (left) {
            unsigned i=pop(&left), a=at(v,i,k,s.left);
            uint64_t right=along(v,k,s.right);
            while (right) {
                unsigned j=pop(&right);
                v->product[i*v->n+j]+=a*at(v,k,j,s.right);
            }
        }
    }
}

static void edit(View *v,Edit e)
{
    Shape s=v->shape;
    unsigned x=e.index/v->n,y=e.index%v->n;
    int delta=(int)e.value-v->base[e.index];
    if (v->method!=INCREMENTAL) { put(v,x,y,e.value); return; }
    /* Change the left operand against the old right. Then change the
     * right against the new left. Their sum includes the cross term. */
    unsigned i=s.left ? y:x, k=s.left ? x:y;
    uint64_t right=along(v,k,s.right);
    while (right) {
        unsigned j=pop(&right);
        v->product[i*v->n+j]+=delta*(int)at(v,k,j,s.right);
    }
    put(v,x,y,e.value);
    unsigned j=s.right ? x:y;
    k=s.right ? y:x;
    uint64_t left=along(v,k,!s.left);
    while (left) {
        unsigned r=pop(&left);
        v->product[r*v->n+j]+=delta*(int)at(v,r,k,s.left);
    }
}

static View start(unsigned method,Shape s,unsigned n,const uint8_t *initial)
{
    CHECK(n>=2 && n<=64);
    View v={.n=n,.method=method,.shape=s};
    v.base=malloc(n*n);
    if (method!=POINT) v.product=calloc(n*n,sizeof *v.product);
    if (method!=DENSE) {
        v.row=calloc(n,sizeof *v.row);
        v.col=calloc(n,sizeof *v.col);
        CHECK(v.row && v.col);
    }
    CHECK(v.base && (method==POINT || v.product));
    for (unsigned i=0;i<n*n;i++) put(&v,i/n,i%n,initial[i]);
    if (method==INCREMENTAL) sparse(&v);
    return v;
}

static void finish(View *v)
{
    free(v->row);
    free(v->col);
    free(v->base);
    free(v->product);
}

static unsigned draw(uint32_t *seed)
{
    *seed^=*seed<<13;
    *seed^=*seed>>17;
    *seed^=*seed<<5;
    return *seed;
}

static void swap(unsigned *a,unsigned *b)
{
    unsigned t=*a;
    *a=*b;
    *b=t;
}

/* Replace equal numbers of present and absent rows without replacement
 * inside a revision. Random positive weights give duplicate supports. */
static void prepare(unsigned n,unsigned live,unsigned changes,uint8_t *initial,Edit *log)
{
    uint32_t seed=497;
    unsigned order[4096],total=n*n;
    CHECK(!(changes%2) && changes/2<=live && live<=total/2);
    for (unsigned i=0;i<total;i++) order[i]=i;
    for (unsigned i=0;i<total;i++) swap(&order[i],&order[i+draw(&seed)%(total-i)]);
    for (unsigned i=0;i<live;i++) initial[order[i]]=1+draw(&seed)%2;
    for (unsigned t=0;t<WARM+STEPS;t++) for (unsigned i=0;i<changes/2;i++) {
        swap(&order[i],&order[i+draw(&seed)%(live-i)]);
        swap(&order[live+i],&order[live+i+draw(&seed)%(total-live-i)]);
        *log++=(Edit){order[i],0};
        *log++=(Edit){order[live+i],1+draw(&seed)%2};
        swap(&order[i],&order[live+i]);
    }
}

static void apply(View *v,const Edit *log,unsigned changes)
{
    for (unsigned i=0;i<changes;i++) edit(v,log[i]);
    if (v->method==SPARSE) sparse(v);
    if (v->method==DENSE) dense(v);
}

static double now(void)
{
    struct timespec t;
#ifdef CLOCK_MONOTONIC_RAW
    CHECK(!clock_gettime(CLOCK_MONOTONIC_RAW,&t));
#else
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&t));
#endif
    return t.tv_sec+1e-9*t.tv_nsec;
}

static double median(double *v)
{
    for (unsigned i=1;i<TRIALS;i++) for (unsigned j=i;j && v[j]<v[j-1];j--) {
        double temp=v[j];
        v[j]=v[j-1];
        v[j-1]=temp;
    }
    return v[TRIALS/2];
}

static double time_run(unsigned method,Shape s,unsigned n,const uint8_t *initial,
                       unsigned count,const Edit *log,unsigned requested,uint64_t *digest)
{
    View v=start(method,s,n,initial);
    for (unsigned t=0;t<WARM;t++,log+=count) apply(&v,log,count);
    uint64_t sum=0;
    double start_time=now();
    for (unsigned t=0;t<STEPS;t++,log+=count) {
        apply(&v,log,count);
        if (requested==1) sum+=query(&v,(t*137)%(n*n))*(t+1);
        else for (unsigned j=0;j<requested;j++) sum+=query(&v,j)*(j+1);
    }
    double us=(now()-start_time)*1e6/STEPS;
    *digest=sum;
    finish(&v);
    return us;
}

static void compare(Shape s,unsigned n,unsigned live,unsigned count,bool bench)
{
    uint8_t initial[4096]={0};
    Edit *log=calloc((WARM+STEPS)*count,sizeof *log);
    CHECK(log);
    prepare(n,live,count,initial,log);
    View v[METHODS];
    for (unsigned m=0;m<METHODS;m++) v[m]=start(m,s,n,initial);
    for (unsigned t=0;t<WARM+STEPS;t++) {
        for (unsigned m=0;m<METHODS;m++) apply(&v[m],log+t*count,count);
        for (unsigned i=0;i<n*n;i++) {
            unsigned expected=query(&v[DENSE],i);
            CHECK(expected<=4*n && query(&v[POINT],i)==expected);
            CHECK(query(&v[SPARSE],i)==expected && query(&v[INCREMENTAL],i)==expected);
        }
    }
    for (unsigned m=0;m<METHODS;m++) finish(&v[m]);
    if (bench) for (unsigned requested=1;requested<=n*n;requested*=n*n) {
        double times[METHODS][TRIALS];
        uint64_t reference=0;
        for (unsigned trial=0;trial<TRIALS;trial++) for (unsigned pass=0;pass<METHODS;pass++) {
            unsigned m=(trial+pass)%METHODS;
            uint64_t digest;
            times[m][trial]=time_run(m,s,n,initial,count,log,requested,&digest);
            if (!trial && !pass) reference=digest;
            CHECK(digest==reference);
        }
        printf("Indexed n=%u live=%u edits=%u reads=%u us point=%.3f dense=%.3f sparse=%.3f delta=%.3f\n",
               n,live,count,requested,median(times[POINT]),median(times[DENSE]),
               median(times[SPARSE]),median(times[INCREMENTAL]));
    }
    free(log);
}

void indexed(void)
{
    Front *f=load_source("proto/interfaces/rules.quad",NULL);
    const char *names[]={"paths","peers","back","fork"};
    for (unsigned i=0;i<4;i++) {
        Shape s;
        CHECK(recognize(f,names[i],&s));
        compare(s,8,16,8,false);
        compare(s,32,512,128,false);
    }
    Shape path;
    CHECK(recognize(f,"paths",&path) && !path.left && !path.right);
    qf_free(f);
    bool bench=getenv("QUAD_INTERFACE_BENCH")!=NULL;
    for (unsigned n=16;n<=64;n*=4) for (unsigned live=n*n/16;live<=n*n/2;live*=8) {
        compare(path,n,live,2,bench);
        compare(path,n,live,2*live,bench);
    }
    puts("Indexed: every answer matched before timing");
}
