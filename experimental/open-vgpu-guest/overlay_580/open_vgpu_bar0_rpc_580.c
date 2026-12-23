/* SPDX-License-Identifier: MIT */
/*
 * open_vgpu_bar0_rpc_580.c - Clean-room BAR0 0x8f000 "VRPC" guest transport
 * for open-gpu-kernel-modules 580.196.07.
 *
 * Replaces the GSP-plugin buffer setup in initRpcInfrastructure_VGPU() for a
 * non-GSP Pascal GP104 vGPU guest: stage messages through one sysmem page, and
 * signal the host through the SEND/RECV/EVENT ring registers at BAR0 0x8f000.
 */
#include "core/core.h"
#include "core/locks.h"
#include "os/os.h"
#include "gpu/gpu.h"
#include "gpu/mem_mgr/mem_desc.h"
#include "vgpu/rpc.h"
#include "vgpu/vgpu_events.h"
#include "vgpu/open_vgpu_bar0_rpc_580.h"
#include "nvport/nvport.h"

#define RPC_STRUCTURES
#define RPC_GENERIC_UNION
#include "g_rpc-structures.h"
#undef RPC_STRUCTURES
#undef RPC_GENERIC_UNION

#define RPC_MESSAGE_STRUCTURES
#define RPC_MESSAGE_GENERIC_UNION
#include "g_rpc-message-header.h"
#undef RPC_MESSAGE_STRUCTURES
#undef RPC_MESSAGE_GENERIC_UNION

typedef struct
{
    MEMORY_DESCRIPTOR *pDesc;
    void              *pCpu;
    void              *pPriv;
    NvU64              dma;
} OPEN580_PAGE;

typedef struct
{
    NvBool       bActive;
    OPEN580_PAGE send, recv, event, msg, shared;
    NvU32        sendPut, recvGet, nextSeq;
} OPEN580_STATE;

static OPEN580_STATE g_open580[NV_MAX_DEVICES];

static OPEN580_STATE *_st(OBJGPU *pGpu)
{
    return (pGpu && pGpu->gpuInstance < NV_MAX_DEVICES) ? &g_open580[pGpu->gpuInstance] : NULL;
}

static NvU32 _pteLo(NvU64 a, NvU32 flags) { return ((NvU32)((a >> 12) & 0xfffffULL) << 12) | flags; }
static NvU32 _pteHi(NvU64 a)              { return (NvU32)((a >> 32) & 0xfffffULL); }

static NV_STATUS _allocPage(OBJGPU *pGpu, OPEN580_PAGE *p)
{
    NV_STATUS st;
    NvP64 va = NvP64_NULL, priv = NvP64_NULL;

    portMemSet(p, 0, sizeof(*p));
    st = memdescCreate(&p->pDesc, pGpu, OPEN580_PAGE_BYTES, RM_PAGE_SIZE, NV_TRUE,
                       ADDR_SYSMEM, NV_MEMORY_CACHED, MEMDESC_FLAGS_KERNEL_MODE);
    if (st != NV_OK) return st;
    st = memdescAlloc(p->pDesc);
    if (st != NV_OK) { memdescDestroy(p->pDesc); p->pDesc = NULL; return st; }
    st = memdescMap(p->pDesc, 0, OPEN580_PAGE_BYTES, NV_TRUE, NV_PROTECT_WRITEABLE, &va, &priv);
    if (st != NV_OK || va == NvP64_NULL)
    {
        memdescFree(p->pDesc); memdescDestroy(p->pDesc); p->pDesc = NULL;
        return (st != NV_OK) ? st : NV_ERR_NO_MEMORY;
    }
    p->pCpu  = NvP64_VALUE(va);
    p->pPriv = NvP64_VALUE(priv);
    p->dma   = (NvU64)memdescGetPhysAddr(p->pDesc, AT_GPU, 0);
    portMemSet(p->pCpu, 0, OPEN580_PAGE_BYTES);
    return NV_OK;
}

static void _freePage(OPEN580_PAGE *p)
{
    if (p->pDesc)
    {
        if (p->pCpu)
            memdescUnmap(p->pDesc, NV_TRUE, NV_PTR_TO_NvP64(p->pCpu), NV_PTR_TO_NvP64(p->pPriv));
        memdescFree(p->pDesc);
        memdescDestroy(p->pDesc);
    }
    portMemSet(p, 0, sizeof(*p));
}

NvBool openVgpuBar0580DetectVirtualMode(OBJGPU *pGpu)
{
    NvU32 cfg;
    if (pGpu == NULL) return NV_FALSE;
    /* Fail closed on bare metal: bit 0 is set only inside a hypervisor vGPU BAR0 */
    cfg = GPU_REG_RD32(pGpu, OPEN580_CONFIG);
    return !(cfg == 0xffffffffU || (cfg & 1U) == 0U);
}

NV_STATUS openVgpuBar0580SetupBuffers(OBJGPU *pGpu, struct _object_vgpu *pVGpu, OBJRPC *pRpc)
{
    OPEN580_STATE *s = _st(pGpu);
    NV_STATUS st;

    if (s == NULL || pVGpu == NULL || pRpc == NULL) return NV_ERR_INVALID_STATE;
    portMemSet(s, 0, sizeof(*s));

    if ((st = _allocPage(pGpu, &s->send))   != NV_OK) goto fail;
    if ((st = _allocPage(pGpu, &s->recv))   != NV_OK) goto fail;
    if ((st = _allocPage(pGpu, &s->event))  != NV_OK) goto fail;
    if ((st = _allocPage(pGpu, &s->msg))    != NV_OK) goto fail;
    if ((st = _allocPage(pGpu, &s->shared)) != NV_OK) goto fail;

    pRpc->message_buffer   = s->msg.pCpu;
    pRpc->maxRpcSize       = OPEN580_PAGE_BYTES;
    pRpc->largeRpcSize     = OPEN580_PAGE_BYTES;
    pVGpu->shared_memory   = (NvU32 *)s->shared.pCpu;
    pVGpu->sequence_base   = 1U;
    s->nextSeq             = 1U;
    rpcSendMessage_FNPTR(pRpc) = openVgpuBar0580SendMessage;
    rpcRecvPoll_FNPTR(pRpc)    = openVgpuBar0580RecvPoll;

    portAtomicMemoryFenceFull();
    GPU_REG_WR32(pGpu, OPEN580_GUEST_ID_58, 0x0aU);
    GPU_REG_WR32(pGpu, OPEN580_SEND_RING_LO, 0U);
    GPU_REG_WR32(pGpu, OPEN580_SEND_RING_PUT, 0U);
    GPU_REG_WR32(pGpu, OPEN580_SEND_RING_HI, _pteHi(s->send.dma));
    GPU_REG_WR32(pGpu, OPEN580_SEND_RING_LO, _pteLo(s->send.dma, 0x80bU)); /* GP_IN_RING */
    GPU_REG_WR32(pGpu, OPEN580_RECV_RING_LO, 0U);
    GPU_REG_WR32(pGpu, OPEN580_RECV_RING_GET, 0U);
    GPU_REG_WR32(pGpu, OPEN580_RECV_RING_HI, _pteHi(s->recv.dma));
    GPU_REG_WR32(pGpu, OPEN580_RECV_RING_LO, _pteLo(s->recv.dma, 0x80bU));
    GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_LO, 0U);
    GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_GET, 0U);
    GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_HI, _pteHi(s->event.dma));
    GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_LO, _pteLo(s->event.dma, 0x00bU));
    GPU_REG_WR32(pGpu, OPEN580_INTR_ENABLE, 0x3ffU);

    s->bActive = NV_TRUE;
    return NV_OK;

fail:
    openVgpuBar0580TeardownBuffers(pGpu, pVGpu);
    return st;
}

void openVgpuBar0580TeardownBuffers(OBJGPU *pGpu, struct _object_vgpu *pVGpu)
{
    OPEN580_STATE *s = _st(pGpu);
    if (s == NULL) return;
    if (s->bActive)
    {
        /* Clear *_LO (VALID=0) before *_HI so the host does not remap on the HI write */
        GPU_REG_WR32(pGpu, OPEN580_INTR_ENABLE, 0U);
        GPU_REG_WR32(pGpu, OPEN580_MSG_RING_INVAL, 1U);
        GPU_REG_WR32(pGpu, OPEN580_SEND_RING_LO, 0U);
        GPU_REG_WR32(pGpu, OPEN580_SEND_RING_HI, 0U);
        GPU_REG_WR32(pGpu, OPEN580_RECV_RING_LO, 0U);
        GPU_REG_WR32(pGpu, OPEN580_RECV_RING_HI, 0U);
        GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_LO, 0U);
        GPU_REG_WR32(pGpu, OPEN580_EVENT_RING_HI, 0U);
    }
    if (pVGpu != NULL)
    {
        pVGpu->shared_memory = NULL;
        if (pVGpu->pRpc != NULL) pVGpu->pRpc->message_buffer = NULL;
    }
    _freePage(&s->shared);
    _freePage(&s->msg);
    _freePage(&s->event);
    _freePage(&s->recv);
    _freePage(&s->send);
    s->bActive = NV_FALSE;
}

NV_STATUS openVgpuBar0580SendMessage(OBJGPU *pGpu, OBJRPC *pRpc, NvU32 *pSequence)
{
    OPEN580_STATE *s = _st(pGpu);
    rpc_message_header_v *h;
    volatile NvU32 *ring;
    NvU32 len;

    if (s == NULL || !s->bActive || pRpc == NULL || pRpc->message_buffer == NULL)
        return NV_ERR_INVALID_STATE;

    h = (rpc_message_header_v *)pRpc->message_buffer;
    len = h->length;
    if (len < sizeof(rpc_message_header_v) || len > OPEN580_PAGE_BYTES)
        return NV_ERR_INVALID_PARAM_STRUCT;

    h->sequence = s->nextSeq++;
    if (pSequence != NULL) *pSequence = h->sequence;

    /* message_buffer IS the staged msg page, so the payload is already in place */
    portAtomicMemoryFenceFull();
    ring = (volatile NvU32 *)s->send.pCpu;
    ring[0] = _pteLo(s->msg.dma, 0x00bU);
    ring[1] = _pteHi(s->msg.dma);
    portAtomicMemoryFenceFull();
    s->sendPut = (s->sendPut + 8U) & 0xfffU;
    ring[2] = s->sendPut;
    portAtomicMemoryFenceFull();
    GPU_REG_WR32(pGpu, OPEN580_RPC_DOORBELL, 0U);
    return NV_OK;
}

NV_STATUS openVgpuBar0580RecvPoll(OBJGPU *pGpu, OBJRPC *pRpc, NvU32 expectedFunc,
                                  NvU32 expectedSequence)
{
    OPEN580_STATE *s = _st(pGpu);
    rpc_message_header_v *h;
    volatile NvU32 *ring;
    NvU32 i, put = 0U;

    if (s == NULL || !s->bActive || pRpc == NULL || pRpc->message_buffer == NULL)
        return NV_ERR_INVALID_STATE;

    ring = (volatile NvU32 *)s->recv.pCpu;
    for (i = 0U; i < OPEN580_POLL_ITERS; i++)
    {
        portAtomicMemoryFenceFull();
        put = ring[2];
        if (put != s->recvGet) break;
        osDelayUs(50);
    }
    if (put == s->recvGet)
    {
        NV_PRINTF(LEVEL_ERROR, "OPEN_VGPU580: recv poll timeout (fn=0x%x seq=%u)\n",
                  expectedFunc, expectedSequence);
        return NV_ERR_TIMEOUT;
    }
    portAtomicMemoryFenceFull();
    s->recvGet = (s->recvGet + 8U) & 0xfffU;
    ring[3] = s->recvGet;
    portAtomicMemoryFenceFull();

    /* The host writes its reply into the same staging page */
    h = (rpc_message_header_v *)pRpc->message_buffer;
    if (h->signature != NV_VGPU_MSG_SIGNATURE_VALID)
        return NV_ERR_INVALID_DATA;
    return NV_OK;
}
