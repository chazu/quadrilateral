#include "observe/facts.h"
#include <stdlib.h>

/* For a recursive program S = E union join(S,E), invalidate every
 * possible proof involving a removed input. Circular local support
 * cannot be a reason to keep a consequence. */
static void mark(uint32_t x, uint8_t *removed, uint32_t *queue, unsigned *tail)
{
    if (!removed[x]) {
        removed[x]=1;
        queue[(*tail)++]=x;
    }
}

static void insert(uint32_t x, int64_t *result, uint32_t *queue, unsigned *tail)
{
    if (!result[x]) {
        result[x]=1;
        queue[(*tail)++]=x;
    }
}

QwStatus qrel_closure(const QiRule *r, unsigned n, const int64_t *before, const int64_t *old,
                      const int64_t *base, int64_t *result, QrelFrame *stats)
{
    uint8_t *removed=calloc(n,1);
    uint32_t *queue=malloc(n*sizeof *queue);
    if (!removed || !queue) { free(removed); free(queue); return QW_ENOMEM; }
    unsigned tail=0;
    if (old) {
        for (unsigned i=0; i<n; i++) if (before[i] && !base[i]) {
            mark(i,removed,queue,&tail);
            for (unsigned j=r->right.begin[i]; j<r->right.begin[i+1]; j++) {
                QiMatch t=r->terms[r->right.terms[j]];
                stats->probes++;
                if (old[t.left]) mark(t.result,removed,queue,&tail);
            }
        }
        for (unsigned h=0; h<tail; h++) {
            unsigned i=queue[h];
            for (unsigned j=r->left.begin[i]; j<r->left.begin[i+1]; j++) {
                QiMatch t=r->terms[r->left.terms[j]];
                stats->probes++;
                if (before[t.right]) mark(t.result,removed,queue,&tail);
            }
        }
        stats->invalidated+=tail;
        for (unsigned i=0; i<n; i++) if (!removed[i]) result[i]=old[i];
    }
    tail=0;
    /* Surviving proofs, new seeds and valid edges into the removed
     * region suffice. Every later insertion has a finite proof. */
    for (unsigned i=0; i<n; i++) {
        if (base[i]) insert(i,result,queue,&tail);
        if (old && base[i] && !before[i]) {
            for (unsigned j=r->right.begin[i]; j<r->right.begin[i+1]; j++) {
                QiMatch t=r->terms[r->right.terms[j]];
                stats->probes++;
                if (result[t.left]) insert(t.result,result,queue,&tail);
            }
        }
        if (removed[i] && !result[i]) {
            for (unsigned j=r->result.begin[i]; j<r->result.begin[i+1]; j++) {
                QiMatch t=r->terms[r->result.terms[j]];
                stats->probes++;
                if (result[t.left] && base[t.right]) { insert(i,result,queue,&tail); break; }
            }
        }
    }
    for (unsigned h=0; h<tail; h++) {
        unsigned i=queue[h];
        if (removed[i]) stats->rederived++;
        for (unsigned j=r->left.begin[i]; j<r->left.begin[i+1]; j++) {
            QiMatch t=r->terms[r->left.terms[j]];
            stats->probes++;
            if (base[t.right]) insert(t.result,result,queue,&tail);
        }
    }
    free(removed);
    free(queue);
    return QW_OK;
}
