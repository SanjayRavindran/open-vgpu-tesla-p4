/* SPDX-License-Identifier: MIT */
/*
 * open_vgpu_bar0_rpc_580.h - Clean-room BAR0 0x8f000 "VRPC" guest transport
 * for open-gpu-kernel-modules 580.196.07 (VGX 0x2B.0x13, non-GSP Pascal GP104).
 */
#ifndef _OPEN_VGPU_BAR0_RPC_580_H_
#define _OPEN_VGPU_BAR0_RPC_580_H_

#include "nvtypes.h"
#include "nvstatus.h"

struct OBJGPU;
struct OBJRPC;
struct _object_vgpu;

#define OPEN580_NV_VGPU_BASE            0x0008f000U
#define OPEN580_SEND_RING_LO            (OPEN580_NV_VGPU_BASE + 0x00U)
#define OPEN580_SEND_RING_HI            (OPEN580_NV_VGPU_BASE + 0x04U)
#define OPEN580_SEND_RING_PUT           (OPEN580_NV_VGPU_BASE + 0x08U)
#define OPEN580_RECV_RING_LO            (OPEN580_NV_VGPU_BASE + 0x10U)
#define OPEN580_RECV_RING_HI            (OPEN580_NV_VGPU_BASE + 0x14U)
#define OPEN580_RECV_RING_GET           (OPEN580_NV_VGPU_BASE + 0x1cU)
#define OPEN580_CONFIG                  (OPEN580_NV_VGPU_BASE + 0x20U)
#define OPEN580_INTR_ENABLE             (OPEN580_NV_VGPU_BASE + 0x2cU)
#define OPEN580_EVENT_RING_LO           (OPEN580_NV_VGPU_BASE + 0x30U)
#define OPEN580_EVENT_RING_HI           (OPEN580_NV_VGPU_BASE + 0x34U)
#define OPEN580_EVENT_RING_GET          (OPEN580_NV_VGPU_BASE + 0x3cU)
#define OPEN580_RPC_DOORBELL            (OPEN580_NV_VGPU_BASE + 0x50U)
#define OPEN580_MSG_RING_INVAL          (OPEN580_NV_VGPU_BASE + 0x54U)
#define OPEN580_GUEST_ID_58             (OPEN580_NV_VGPU_BASE + 0x58U)

#define OPEN580_PAGE_BYTES              4096U
#define OPEN580_POLL_ITERS              40000U   /* x 50us = 2 s */

NvBool    openVgpuBar0580DetectVirtualMode(struct OBJGPU *pGpu);
NV_STATUS openVgpuBar0580SetupBuffers(struct OBJGPU *pGpu, struct _object_vgpu *pVGpu,
                                      struct OBJRPC *pRpc);
void      openVgpuBar0580TeardownBuffers(struct OBJGPU *pGpu, struct _object_vgpu *pVGpu);
NV_STATUS openVgpuBar0580SendMessage(struct OBJGPU *pGpu, struct OBJRPC *pRpc,
                                     NvU32 *pSequence);
NV_STATUS openVgpuBar0580RecvPoll(struct OBJGPU *pGpu, struct OBJRPC *pRpc,
                                  NvU32 expectedFunc, NvU32 expectedSequence);

#endif /* _OPEN_VGPU_BAR0_RPC_580_H_ */
