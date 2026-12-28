#include "plan_test.h"
#include "quad/fidelity.h"

/* Group the possible endpoints by actual input words. Ignore their
 * ordering. The six unequal pairs give a cutoff for two-bit laws. */
static unsigned direct_depth(const QiRelation *r, unsigned keep)
{
    uint32_t family=1u<<15;
    for (unsigned h=0; h<=6; h++) {
        uint32_t images=0;
        bool unique=true;
        for (unsigned group=1; group<16; group++) if (family&(1u<<group)) {
            unsigned values=0, x=0, y=0;
            for (unsigned i=0; i<4; i++) if (group&(1u<<i)) {
                unsigned code=1u<<(i&keep);
                if (values&code) unique=false;
                values|=code;
                x|=r->next[i][0];
                y|=r->next[i][1];
            }
            images|=(1u<<x)|(1u<<y);
        }
        if (unique) return h;
        family=images;
    }
    return QP_PERSISTENT;
}

void test_fidelity_finite(void)
{
    QiRelation r={.registers=2,.commands=1,.prior=1,.outputs=2,.total=true,.deterministic=true,
                  .proof_budget=16,.history=6,.value={0,1,2,3}};
    unsigned unstable=0,finite=0,persistent=0;
    for (unsigned code=0; code<65536; code++) {
        for (unsigned x=0; x<4; x++) for (unsigned u=0; u<2; u++)
            r.next[x][u]=1u<<((code>>(4*x+2*u))&3);
        for (unsigned keep=0; keep<4; keep++) {
            QpCertificate q;
            CHECK(!qp_certify(&r,keep,0,&q) && q.fields==keep);
            bool stable=true;
            for (unsigned x=0; x<4; x++) for (unsigned y=0; y<4; y++) if ((x&keep)==(y&keep))
                for (unsigned u=0; u<2; u++) {
                    unsigned a=code>>(4*x+2*u), b=code>>(4*y+2*u);
                    if ((a^b)&keep) stable=false;
                }
            if (!stable) {
                CHECK(q.refused && q.left!=q.right);
                CHECK(((q.left^q.right)&keep)==0);
                CHECK(((__builtin_ctzll(r.next[q.left][q.command])^
                        __builtin_ctzll(r.next[q.right][q.command]))&keep)!=0);
                unstable++;
            } else {
                unsigned expected=direct_depth(&r,keep);
                CHECK(q.depth==expected);
                if (expected==QP_PERSISTENT) { CHECK(q.refused); persistent++; }
                else { CHECK(!q.refused); finite++; }
            }
        }
    }
    CHECK(unstable==122880 && finite==68720 && persistent==70544);
    QIr *ir=t_fixture("tests/data/observe/fidelity.quad");
    if (!ir) return;
    const QiRelation *law=ir->relation;
    CHECK(law->fidelity->count==6);
    unsigned coarse=qp_representation(law,"coarse");
    CHECK(coarse!=QI_NONE && law->fidelity->items[coarse].proof.depth==3);
    qi_free(ir);
}
