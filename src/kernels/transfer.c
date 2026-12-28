#include "quad/kernels.h"
#include <stdlib.h>

/* Two explicit map contracts for register projections. The host still
 * checks that every old stock is empty and all transfers conserve. */
struct QkInstance { const QkHost *host; };

static QkResult open_transfer(const QkKernel *k, const QkHost *host, QkCall *call, QkInstance **out)
{
    (void)k; (void)call;
    *out=malloc(sizeof **out);
    if (!*out) return QK_ERROR;
    (*out)->host=host;
    return QK_OK;
}

static void close_transfer(QkInstance *inst) { free(inst); }

static QkResult transfer(QkInstance *inst, QkCall *call)
{
    QInterval value=inst->host->read(call,0);
    if (!qi_is_point(value) || inst->host->transfer(call,0,value.lo)!=QK_HOST_OK) return QK_ERROR;
    return QK_OK;
}

static QkResult project(QkInstance *inst, QkCall *call)
{
    (void)inst; (void)call;
    return QK_OK;
}

const QkKernel *qk_stock_transfer(void)
{
    static const QkSlot slots[]={
        {"from.amount",QK_STOCK,"",0,{Q_NINF,Q_INF}},
        {"to.amount",QK_STOCK,"",0,{Q_NINF,Q_INF}}
    };
    static const QkTransfer move={"amount",0,1,true};
    static const QkKernel descriptor={
        .abi_version=QK_ABI_VERSION,.size=sizeof(QkKernel),.qr_version=QR_VERSION,
        .name="native.transfer",.flags=QK_MAP|QK_STATELESS|QK_PORTABLE|QK_ISOLATED,
        .slots=slots,.nslots=2,.transfers=&move,.ntransfers=1,
        .create=open_transfer,.destroy=close_transfer,.map=transfer
    };
    return &descriptor;
}

const QkKernel *qk_project(void)
{
    static const QkKernel descriptor={
        .abi_version=QK_ABI_VERSION,.size=sizeof(QkKernel),.qr_version=QR_VERSION,
        .name="native.project",.flags=QK_MAP|QK_STATELESS|QK_PORTABLE|QK_ISOLATED,.map=project
    };
    return &descriptor;
}
