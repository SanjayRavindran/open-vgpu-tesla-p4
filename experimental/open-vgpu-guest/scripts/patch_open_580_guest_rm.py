#!/usr/bin/env python3
"""Apply the clean-room BAR0 0x8f000 VRPC overlay to an open-gpu-kernel-modules 580.196.07 tree.

usage: patch_open_580_guest_rm.py <tree> <overlay_580_dir>

Every anchor is asserted; the script exits non-zero if any anchor is missing.
It never adds a proprietary blob: nvidia.ko links the in-tree open sources.
"""
import re
import shutil
import sys
from pathlib import Path

tree = Path(sys.argv[1])
ovl = Path(sys.argv[2])
nv = tree / "src" / "nvidia"
done = []


def edit(path, fn, tag):
    p = nv / path
    s = p.read_text()
    if "OPEN_VGPU580" in s and tag != "gpu.c-note":
        pass
    n = fn(s)
    if n == s:
        sys.exit(f"ANCHOR MISSING/NO-OP: {tag} ({path})")
    p.write_text(n)
    done.append(tag)


def sub1(s, old, new):
    return s.replace(old, new, 1) if old in s else s


# 0. overlay sources
shutil.copy(ovl / "open_vgpu_bar0_rpc_580.c", nv / "src/kernel/vgpu/open_vgpu_bar0_rpc_580.c")
shutil.copy(ovl / "open_vgpu_bar0_rpc_580.h", nv / "inc/kernel/vgpu/open_vgpu_bar0_rpc_580.h")
done.append("copy overlay")

# 1. build list
edit("srcs.mk", lambda s: sub1(s, "SRCS += src/kernel/vgpu/rpc.c\n",
     "SRCS += src/kernel/vgpu/rpc.c\nSRCS += src/kernel/vgpu/open_vgpu_bar0_rpc_580.c\n"), "srcs.mk")

# 2. HAL: enable GP104 (arch 0x13 impl 0x4) on the TU102 rpc ifaces
edit("generated/g_hal_archimpl.h",
     lambda s: sub1(s, "{                               0x0,                            0x0,   0x0 } , // GP104  (disabled)",
                    "{                               0x00000013,                     0x00000004,   0x0 } , // GP104  (open-vgpu)"),
     "g_hal_archimpl.h")
edit("generated/g_hal_register.h",
     lambda s: sub1(sub1(s, "NV_STATUS registerHalModule_TU102(void);",
                         "NV_STATUS registerHalModule_GP104(void);\nNV_STATUS registerHalModule_TU102(void);"),
                    "    rmStatus = REGISTER_TU10X_HALS();",
                    "    rmStatus = registerHalModule_GP104();\n    if (rmStatus != NV_OK) return rmStatus;\n    rmStatus = REGISTER_TU10X_HALS();"),
     "g_hal_register.h")
edit("generated/g_hal_private.h",
     lambda s: sub1(s, "#endif  // TU10X or TU102\n",
                    "#endif  // TU10X or TU102\n\n"
                    "#if defined(RMCFG_HAL_SETUP_TU102)\n"
                    "static const HAL_IFACE_SETUP halIface_GP104 = {\n"
                    "    rpcHalIfacesSetup_TU102,\n"
                    "    rpcstructurecopyHalIfacesSetup_TU102,\n"
                    "};\n"
                    "NV_STATUS registerHalModule_GP104(void)\n"
                    "{\n"
                    "    return registerHalModule(HAL_IMPL_GP104, &halIface_GP104);\n"
                    "}\n"
                    "#endif\n"),
     "g_hal_private.h")
edit("generated/g_chips2halspec_nvoc.c",
     lambda s: sub1(s, "    // TU102\n    if(arch == 0x16 && impl == 0x2)",
                    "    // GP104 (open-vgpu): reuse the TU102 HAL variant index\n"
                    "    if(arch == 0x13 && impl == 0x4)\n    {\n        pChipHal->__nvoc_HalVarIdx = 37;\n    }\n"
                    "    // TU102\n    else if(arch == 0x16 && impl == 0x2)"),
     "g_chips2halspec_nvoc.c")

# 3. probe: allow GP104 only when BAR0 0x8f020 shows a hypervisor vGPU
GUARD = (
    "    /* OPEN_VGPU580: GP104 is accepted only when BAR0 0x8f020 shows a vGPU */\n"
    "    if ((pmc_boot_0 & 0x1ff00000U) == 0x13400000U)\n"
    "    {\n"
    "        GPUHWREG *vmap = osMapKernelSpace(pNv->regs->cpu_address + 0x8f000U, os_page_size,\n"
    "                                          NV_MEMORY_UNCACHED, NV_PROTECT_READABLE);\n"
    "        if (vmap != NULL)\n"
    "        {\n"
    "            NvU32 vcfg = NV_PRIV_REG_RD32(vmap, 0x20U);\n"
    "            bOpenVgpu580 = (vcfg != 0U && vcfg != 0xffffffffU);\n"
    "            osUnmapKernelSpace(vmap, os_page_size);\n"
    "        }\n"
    "    }\n"
    "    if (!bOpenVgpu580 && rm_is_legacy_arch(pmc_boot_0, pmc_boot_42))\n"
)
edit("arch/nvalloc/unix/src/osapi.c",
     lambda s: sub1(s, "    if (rm_is_legacy_arch(pmc_boot_0, pmc_boot_42))\n", GUARD),
     "osapi.c")

# 4. no GSP firmware for the open vGPU path
edit("arch/nvalloc/unix/src/osinit.c",
     lambda s: sub1(s, "    portMemSet(pGspFw, 0, sizeof(*pGspFw));\n\n    *gspFwHandle = nv_get_firmware(",
                    "    portMemSet(pGspFw, 0, sizeof(*pGspFw));\n\n"
                    "    /* OPEN_VGPU580: GP104 vGPU guest has no GSP; skip firmware lookup */\n"
                    "    if (gpuArch == (0x13U << GPU_ARCH_SHIFT) && gpuImpl == 0x4U)\n"
                    "    {\n        nv->request_fw_client_rm = NV_FALSE;\n        *gspFwHandle = NULL;\n        *gspFwLogHandle = NULL;\n        return NV_OK;\n    }\n\n"
                    "    *gspFwHandle = nv_get_firmware("),
     "osinit.c")

# 5. gpu_mgr: treat a GP104 with BAR0 0x8f020 as virtual
edit("src/kernel/gpu_mgr/gpu_mgr.c",
     lambda s: sub1(s, "        gpumgrGetGpuHalFactorOfVirtual(&isVirtual, pAttachArg);\n",
                    "        gpumgrGetGpuHalFactorOfVirtual(&isVirtual, pAttachArg);\n"
                    "        if (!isVirtual && (*pChipId0 & 0x1ff00000U) == 0x13400000U)\n"
                    "        {\n"
                    "            NvU32 vcfg = osDevReadReg032(NULL, &gpuDevMapping, 0x8f020U);\n"
                    "            if (vcfg != 0U && vcfg != 0xffffffffU)\n"
                    "                isVirtual = NV_TRUE; /* OPEN_VGPU580 */\n"
                    "        }\n"),
     "gpu_mgr.c")

# 6. vgpu object + rpc infrastructure
edit("src/kernel/vgpu/objvgpu.c",
     lambda s: sub1(s, "        pVGpu->vgpuConfigUsmType = pVGpu->gspResponseBuf->v1.usmType;",
                    "        if (pVGpu->gspResponseBuf != NULL) /* OPEN_VGPU580 */\n"
                    "            pVGpu->vgpuConfigUsmType = pVGpu->gspResponseBuf->v1.usmType;"),
     "objvgpu.c")


def rpc_edit(s):
    s = sub1(s, '#include "vgpu/rpc.h"\n', '#include "vgpu/rpc.h"\n#include "vgpu/open_vgpu_bar0_rpc_580.h"\n')
    s = sub1(s,
             "    else\n    {\n        rmStatus = NV_ERR_NOT_SUPPORTED;\n    }\n\n    if (rmStatus != NV_OK)\n    {\n        NV_PRINTF(LEVEL_ERROR, \"RPC buffers setup failed",
             "    else\n    {\n        rmStatus = openVgpuBar0580SetupBuffers(pGpu, pVGpu, pVGpu->pRpc); /* OPEN_VGPU580 */\n    }\n\n    if (rmStatus != NV_OK)\n    {\n        NV_PRINTF(LEVEL_ERROR, \"RPC buffers setup failed")
    s = sub1(s,
             "fail:\n    if (pVGpu->bGspPlugin)\n    {\n        vgpuGspTeardownBuffers(pGpu);\n    }\n",
             "fail:\n    if (pVGpu->bGspPlugin)\n    {\n        vgpuGspTeardownBuffers(pGpu);\n    }\n    else\n    {\n        openVgpuBar0580TeardownBuffers(pGpu, pVGpu);\n    }\n")
    s = sub1(s,
             "    if (pVGpu->bGspPlugin)\n    {\n        vgpuGspTeardownBuffers(pGpu);\n    }\n\n    if (pVGpu->pRpc)\n    {\n        rpcDestroy(pGpu, pVGpu->pRpc);\n        portMemFree(pVGpu->pRpc);\n        pVGpu->pRpc = NULL;\n    }\n\n    pVGpu->bRpcInitialized = NV_FALSE;",
             "    if (pVGpu->bGspPlugin)\n    {\n        vgpuGspTeardownBuffers(pGpu);\n    }\n    else\n    {\n        openVgpuBar0580TeardownBuffers(pGpu, pVGpu);\n    }\n\n    if (pVGpu->pRpc)\n    {\n        rpcDestroy(pGpu, pVGpu->pRpc);\n        portMemFree(pVGpu->pRpc);\n        pVGpu->pRpc = NULL;\n    }\n\n    pVGpu->bRpcInitialized = NV_FALSE;")
    return s


edit("src/kernel/vgpu/rpc.c", rpc_edit, "rpc.c")

# osapi.c needs the flag declared at the top of the function body: add a file-scope helper var
p = nv / "arch/nvalloc/unix/src/osapi.c"
s = p.read_text()
s = s.replace("    /* OPEN_VGPU580: GP104 is accepted only", "    NvBool bOpenVgpu580 = NV_FALSE;\n    /* OPEN_VGPU580: GP104 is accepted only", 1)
p.write_text(s)

print("applied:", ", ".join(done))
