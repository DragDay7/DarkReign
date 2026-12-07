#include "dp.h"
#include "dpdll.h"

#include <string.h>

#ifdef _WIN32
#define anet_stricmp _stricmp
#else
#include <strings.h>
#define anet_stricmp strcasecmp
#ifndef cdecl
#define cdecl
#endif
#endif

#define COMM_FUNCTIONS(X) \
    X(NoOp) X(Init) X(Term) X(DriverInfo) X(PlayerInfo) X(TxFull) \
    X(TxPkt) X(PeekPkt) X(RxPkt) X(ScanAddr) X(PrintAddr) X(GroupAlloc) \
    X(GroupFree) X(GroupAdd) X(SetParam) X(SayHi) X(SayBye) X(EnumPorts)

#define DECLARE(name) \
    extern int cdecl winets2_comm##name(comm##name##Req_t*, comm##name##Resp_t*, void*); \
    extern int cdecl wudplan_comm##name(comm##name##Req_t*, comm##name##Resp_t*, void*);
COMM_FUNCTIONS(DECLARE)
#undef DECLARE

typedef struct {
#define SLOT(name) int (cdecl *pcomm##name)(comm##name##Req_t*, comm##name##Resp_t*, void*);
    COMM_FUNCTIONS(SLOT)
#undef SLOT
} Driver;

static const Driver winets2 = {
#define BIND(name) winets2_comm##name,
    COMM_FUNCTIONS(BIND)
#undef BIND
};
static const Driver wudplan = {
#define BIND(name) wudplan_comm##name,
    COMM_FUNCTIONS(BIND)
#undef BIND
};

typedef struct {
    void* socket;
    const Driver* driver;
} DriverContext;

static const Driver* find_driver(const dp_transport_t* transport)
{
    const char* name;
    const char* p;
    if (!transport || !memchr(transport->fname, '\0', sizeof transport->fname))
        return NULL;
    name = transport->fname;
    for (p = name; *p; ++p)
        if (*p == '\\' || *p == '/')
            name = p + 1;
    if (!anet_stricmp(name, "winets2.dll") || !anet_stricmp(name, "winets2"))
        return &winets2;
    if (!anet_stricmp(name, "wudplan.dll") || !anet_stricmp(name, "wudplan"))
        return &wudplan;
    return NULL;
}

#define FORWARD(name) \
    int cdecl comm##name(comm##name##Req_t* req, comm##name##Resp_t* resp, void* commPtr) \
    { \
        DriverContext* context = commPtr; \
        if (context && context->driver) \
            return context->driver->pcomm##name(req, resp, &context->socket); \
        if (resp) resp->status = comm_STATUS_BAD; \
        return FALSE; \
    }
COMM_FUNCTIONS(FORWARD)
#undef FORWARD
#undef COMM_FUNCTIONS

dp_result_t dpLoadDLL(dpio_t* dpio, const dp_transport_t* transport)
{
    const Driver* driver = find_driver(transport);
    DriverContext* context;
    if (!driver || !dpio)
        return dp_RES_BAD;
    context = calloc(1, sizeof *context);
    if (!context)
        return dp_RES_NOMEM;
    context->driver = driver;
    dpio->commPtr = context;
    return dp_RES_OK;
}

dp_result_t dpUnloadDLL(dpio_t* dpio)
{
    if (dpio) {
        free(dpio->commPtr);
        dpio->commPtr = NULL;
    }
    return dp_RES_OK;
}

DP_API dp_result_t DP_APIX dpGetTransportInfo(dp_transport_t* transport, comm_driverInfo_t* info)
{
    const Driver* driver = find_driver(transport);
    commDriverInfoResp_t response = {0};
    if (!driver || !info)
        return dp_RES_BAD;
    if (!driver->pcommDriverInfo(NULL, &response, NULL))
        return response.status;
    *info = *response.info;
    return dp_RES_OK;
}

DP_API dp_result_t DP_APIX dpEnumPorts(const dp_transport_t* transport, commPortName_t* ports,
                                      int maxports, int* count)
{
    const Driver* driver = find_driver(transport);
    commEnumPortsReq_t request = {0};
    commEnumPortsResp_t response = {0};
    if (!count)
        return dp_RES_BAD;
    *count = 0;
    if (!driver || maxports < 0 || (maxports && !ports))
        return dp_RES_BAD;
    request.reqLen = sizeof request;
    request.maxports = maxports;
    request.buf = ports;
    driver->pcommEnumPorts(&request, &response, NULL);
    *count = response.numports;
    return response.status;
}
