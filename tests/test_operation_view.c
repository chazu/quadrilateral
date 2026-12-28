#include "quad/observe.h"
#include "test.h"
#include <stdlib.h>
#include <string.h>

static unsigned mode;

static void relay(const QkTable *t)
{
    for (unsigned i = 0; i < t->n; i++) {
        QDecIv x = t->in[0][i];
        if (mode == 1) x = qd_add(x, qd_of_fixed((QInterval){-1,1},0));
        if (mode == 2 && !qd_is_inf(x.hi)) x = qd_point(x.hi);
        t->out[1][i] = x;
    }
}

void test_observe_native_laws(void)
{
    const QkSlot slots[] = {
        {"input", QK_IN, "", 0, {Q_NINF, Q_INF}}, {"output", QK_OUT, "", 0, {Q_NINF, Q_INF}}
    };
    const char *laws[] = {"same"};
    const QkOperation op = {.name="relay", .slots=slots, .nslots=2, .laws=laws, .nlaws=1, .rates=relay};
    const QkKernel kernel = { .abi_version=QK_ABI_VERSION, .size=sizeof kernel, .qr_version=QR_VERSION,
        .name="test", .flags=QK_RATES|QK_STATELESS|QK_ISOLATED, .ops=&op, .nops=1 };
    const QkKernel *kernels[] = {&kernel};
    QiOptions opt = {.kernels=kernels, .nkernels=1};
    const char *file = "native.quad";
    const char *src =
        "#Relay: #Phenomenon & {\n"
        " raw:%count, input:%count @derived, output:%count @derived\n"
        " prepare:.input == .raw\n same:.output == .input\n evaluator:\"test.relay\"\n}\n"
        "relay:#Relay\n"
        "positive:#Observe & {path:\"relay.output\",mode:\"at_least\",kind:\"%count\",threshold:%count & 1}\n";
    char *diag = NULL;
    QIr *ir = qi_compile(&file, &src, 1, &opt, &diag);
    if (!ir) fprintf(stderr,"%s",diag);
    free(diag);
    CHECK(ir && ir->nops == 1 && ir->ops[0].observed && !ir->ops[0].why);
    if (!ir) return;
    char *text = qi_text(ir);
    CHECK(strstr(text,"retain laws: relay.output needs enclosure and threshold"));
    free(text);
    QWorld *w[3] = {0};
    for (unsigned m = 0; m < 3; m++) {
        opt.laws_only = m == 0;
        opt.check_operations = m == 2;
        CHECK(qi_instantiate(ir, 1, &opt, &w[m], NULL) == QW_OK);
        CHECK(qw_run(w[m], 0) == QW_OK);
    }
    for (mode = 0; mode < 3; mode++) {
        unsigned misses = 0, changes = 0;
        for (int lo = -4; lo <= 4; lo++) for (int hi = lo; hi <= 4; hi++) {
            QInterval input = {lo,hi};
            CHECK(qw_input(w[0],"relay.raw",input) == QW_OK);
            CHECK(qw_input(w[1],"relay.raw",input) == QW_OK);
            QwAudit a = qw_observation_audit(w[1]);
            CHECK(!qw_observation_audit(w[0]).checked && a.checked == 1);
            misses += a.worst == QW_MISSES_VALUES;
            changes += a.worst == QW_CHANGED_PROJECTION;
            QwStatus strict = qw_input(w[2],"relay.raw",input);
            CHECK(strict == (a.worst >= QW_CHANGED_PROJECTION ? QW_EKERNEL : QW_OK));
            QoValue u,v;
            CHECK(qo_read(ir,w[0],0,&u) == QW_OK && qo_read(ir,w[1],0,&v) == QW_OK && qo_equal(u,v));
            CHECK(qd_iv_eq(qw_get_dec(w[0],"relay.output"),qw_get_dec(w[1],"relay.output")));
        }
        CHECK(misses == (mode == 2 ? 36u : 0u));
        CHECK(changes == (mode == 1 ? 9u : 0u));
    }
    for (unsigned m = 0; m < 3; m++) qw_free(w[m]);
    qi_free(ir);
}
