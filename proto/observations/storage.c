#include "history.h"

/* A blind write names a position and its new value. It supplies no
 * previous value. The reader must answer after any sequence of writes. */
enum { SLOTS=4, ALPHABET=9, LOGS=9*9*9*9 };

typedef struct {
    unsigned log;
    unsigned color[1+SLOTS*ALPHABET];
} Signature;

static int compare(const void *a,const void *b)
{
    const Signature *x=a, *y=b;
    return memcmp(x->color,y->color,sizeof x->color);
}

/* Independent machine minimization. Start by distinguishing the current
 * outputs. Then distinguish histories by every possible one-slot write. */
static unsigned minimize(const unsigned *answer,unsigned radix,unsigned size)
{
    Signature *s=calloc(size,sizeof *s);
    unsigned *color=malloc(size*sizeof *color);
    CHECK(s && color);
    memcpy(color,answer,size*sizeof *color);
    unsigned previous=0;
    for (;;) {
        for (unsigned k=0;k<size;k++) {
            s[k].log=k;
            s[k].color[0]=color[k];
            for (unsigned i=0,stride=1;i<SLOTS;i++,stride*=radix) {
                unsigned base=k-(k/stride%radix)*stride;
                for (unsigned v=0;v<radix;v++)
                    s[k].color[1+i*radix+v]=color[base+v*stride];
            }
        }
        qsort(s,size,sizeof *s,compare);
        unsigned classes=1;
        for (unsigned k=0;k<size;k++) {
            if (k && compare(&s[k-1],&s[k])) classes++;
            color[s[k].log]=classes;
        }
        CHECK(classes>=previous);
        if (classes==previous) break;
        previous=classes;
    }
    free(color);
    free(s);
    return previous;
}

static bool same(const unsigned *answer,unsigned size,unsigned radix,
                 unsigned stride,unsigned a,unsigned b)
{
    for (unsigned k=0;k<size;k++) if (k/stride%radix==0)
        if (answer[k+a*stride]!=answer[k+b*stride]) return false;
    return true;
}

static void bound(const unsigned *answer,unsigned radix,const char *name,unsigned expected)
{
    unsigned size=1;
    for (unsigned i=0;i<SLOTS;i++) size*=radix;
    unsigned product=1;
    printf("Storage: %s alphabet=%u classes=",name,radix);
    for (unsigned i=0,stride=1;i<SLOTS;i++,stride*=radix) {
        unsigned count=0;
        for (unsigned v=0;v<radix;v++) {
            unsigned j=0;
            while (j<v && !same(answer,size,radix,stride,v,j)) j++;
            count+=j==v;
        }
        printf("%s%u",i ? "*":"",count);
        product*=count;
    }
    CHECK(product==minimize(answer,radix,size));
    CHECK(product==expected);
    printf("=%u states\n",product);
}

void storage(const Law *l,const char *name,const uint8_t *oracle,
             unsigned length,unsigned states,unsigned command_states)
{
    CHECK(length==SLOTS);
    /* Output zero for a contradiction and 256 for ambiguity. Each exact
     * answer has a different one-hot encoding below 256. */
    unsigned answer[LOGS];
    for (unsigned k=0;k<LOGS;k++) {
        unsigned s=oracle[k];
        answer[k]=(s&(s-1)) ? 256:s;
    }
    bound(answer,9,name,states);
    if (!command_states) return;

    /* Control with a known zero seed and fully recorded commands only. */
    for (unsigned k=0;k<(1u<<SLOTS);k++) {
        unsigned x=0;
        for (unsigned i=0;i<SLOTS;i++) {
            unsigned post=l->post[x][(k>>i)&1];
            CHECK(post && !(post&(post-1)));
            x=0;
            while (!(post&(1u<<x))) x++;
        }
        answer[k]=l->answer[x];
    }
    bound(answer,2,name,command_states);
}
