#include "plan_test.h"

static void compare_packets(const QiRelations *schema, const QpFrame **f, QpReplica **readers)
{
    const QpFrame *a=f[0], *b=f[1];
    CHECK(a->step==b->step && a->time==b->time && a->revision==b->revision);
    CHECK(a->fields==b->fields && a->old_fields==b->old_fields && a->count==b->count);
    CHECK(a->relations.step==b->relations.step && a->relations.step==a->step);
    CHECK(a->relations.count==b->relations.count);
    for (unsigned j=0; j<a->count && j<b->count; j++) {
        QpDelta x=a->changes[j],y=b->changes[j];
        CHECK(x.lane==y.lane && x.remove==y.remove && x.add==y.add);
    }
    for (unsigned j=0; j<a->relations.count && j<b->relations.count; j++) {
        QrelChange x=a->relations.changes[j],y=b->relations.changes[j];
        CHECK(x.table==y.table && x.key==y.key && x.delta==y.delta);
    }
    CHECK(!qp_apply(readers[0],a) && !qp_apply(readers[1],b));
    for (uint32_t j=0; j<schema->tables; j++) for (uint32_t k=0; k<schema->keys; k++)
        CHECK(qp_support(readers[0],j,k)==qp_support(readers[1],j,k));
}

void test_worker_global(void)
{
    QIr *ir=t_fixture("tests/data/observe/global.quad");
    if (!ir) return;
    for (unsigned n=2; n<=4; n++) {
        QpMonitor *m[2]={qp_open(ir,1),NULL};
        QpOptions opt={.workers=n,.policy=QP_AUTO,.measure=true};
        CHECK(m[0] && !qp_open_with(ir,1,&opt,m+1));
        QpReplica *reader[2]={qp_replica(ir->relation,1),qp_replica(ir->relation,1)};
        const QpFrame *f[2]={0};
        QpCheckpoint *mark[2]={0};
        uint64_t seed=163, wait=0, rules=0, deltas=0, contributions=0;
        for (unsigned t=0; t<256; t++) {
            if (t%3==0) {
                uint32_t lanes[]={0,5,24,32,47,63};
                QpSelection v={.fields=1+t_rand(&seed)%3,.all=t%2,.count=t%2 ? 0:6,.lanes=lanes};
                for (unsigned j=0; j<2; j++) CHECK(!qp_select(m[j],&v,f+j));
                compare_packets(ir->relations,f,reader);
            }
            if (t==32) for (unsigned j=0; j<2; j++) CHECK(!qp_checkpoint(m[j],mark+j));
            if (t==124) {
                for (unsigned j=0; j<2; j++) CHECK(!qp_restore(m+j,mark[j],f+j));
                compare_packets(ir->relations,f,reader);
            }
            QpOverride patch[64];
            QpInput in={.time=t+1,.overrides=patch};
            for (unsigned k=0; k<64; k++) {
                if (k!=63 && t_rand(&seed)%4) continue;
                unsigned mask=t_rand(&seed)%4, value=t_rand(&seed)&mask;
                patch[in.count++]=(QpOverride){k,{{value,mask},{0,0}}};
            }
            QpEvidence *last=&patch[in.count-1].data;
            *last=(QpEvidence){{0,3},{1,1}};
            for (unsigned j=0; j<2; j++) CHECK(qp_advance(m[j],&in,f+j)==QW_ECONTRADICTION);
            last->reading.value=0;
            for (unsigned j=0; j<2; j++) CHECK(!qp_advance(m[j],&in,f+j));
            compare_packets(ir->relations,f,reader);
            wait+=f[1]->wait_ns;
            rules+=f[1]->rules_ns;
            deltas+=f[1]->delivery_ns;
            contributions+=f[1]->contributions;
            CHECK(f[1]->partial_bytes<=n*ir->relations->nfacts*sizeof(int64_t));
        }
        CHECK(contributions && wait && rules && deltas);
        if (getenv("QUAD_MEASURE_WORKERS"))
            printf("workers=%u steps=256 contributions=%" PRIu64 " wait_us=%.3f rules_us=%.3f delta_us=%.3f\n",
                   n,contributions,wait/256000.,rules/256000.,deltas/256000.);
        for (unsigned j=0; j<2; j++) {
            qp_release(reader[j]);
            qp_forget(mark[j]);
            qp_close(m[j]);
        }
    }
    qi_free(ir);
}
