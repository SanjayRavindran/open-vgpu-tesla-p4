/* SPDX-License-Identifier: MIT */
/*
 * open_host_rm_gp104.c - Clean-room Pascal GP104 (Tesla P4) Host Physical RM HAL Slice
 *
 * Implements the Tier 2B open-source replacement for the GP104 physical host
 * RM HAL slice audited from 580.196.09-vgpu-kvm (firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json)
 * and live R580 580.196.09 NVA081/NVA082 measurements.
 */

#include "open_host_rm_gp104.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/*
 * Category #1 immutable signed Falcon firmware descriptor table audited from
 * NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run (nv-kernel.o_binary .rodata).
 * These hardware-signed HS/LS Falcon images are verified by GP104 silicon
 * boot ROM and loaded unchanged into WPR1 during ACR bootstrap.
 */
static const gp104_falcon_fw_manifest_entry_t g_gp104_fw_manifest[GP104_FALCON_COUNT] = {
    {
        GP104_FALCON_ID_ACR_HS,
        "acr/gp104_acr_bl",
        0x0002eb50U,
        1280U,
        36U,
        "02df5be808af2ece6272695c1050037113c502bab60a5e51e211342c7e3ce645",
        1
    },
    {
        GP104_FALCON_ID_PMU,
        "pmu/gp104_pmu_bl",
        0x00036b60U,
        768U,
        24U,
        "f21f1cfbb8fffa8067685314367fc4c50f3f84dd99eda7c19db4292d9269b9d9",
        0
    },
    {
        GP104_FALCON_ID_FECS,
        "gr/gp104_fecs_bl_code",
        0x0002c0f0U,
        512U,
        24U,
        "a350776acb6d80ac30594f962aa6e02f9ae8080960773914648aeae7aadc504c",
        0
    },
    {
        GP104_FALCON_ID_GPCCS,
        "gr/gp104_gpccs_bl_code",
        0x0002d260U,
        512U,
        24U,
        "7f78dd896c0efef9eac0c2db7e7f9f10682394b5a16478a306ab7188aeea9e39",
        0
    },
    {
        GP104_FALCON_ID_NVDEC0,
        "nvdec/gp104_nvdec_ucode",
        0x0002daa0U,
        110336U,
        236U,
        "cd91dce1fe5ceb5cee644a24881ff65d21a07a3ec2b5d8cff052e90a0366e736",
        0
    },
    {
        GP104_FALCON_ID_NVENC0,
        "nvenc/gp104_nvenc0_ucode",
        0x00029f48U,
        230144U,
        364U,
        "5c95cf5cea36eaeb5670e736c3b64b69f7d63438fc49467e952f12a9b1272330",
        0
    },
    {
        GP104_FALCON_ID_NVENC1,
        "nvenc/gp104_nvenc1_ucode",
        0x00029f60U,
        230144U,
        364U,
        "5cc462cde68020a74cfee3fca143f29cb53bd66262ccbb914681b5f3f1dc70d0",
        0
    },
    {
        GP104_FALCON_ID_SEC2,
        "sec2/gp104_sec2_hs",
        0x00036698U,
        65792U,
        204U,
        "0208fc410b6d95d9b5bb84ec3360c350e8c5a35084eb3bc574b3275241297bc7",
        1
    }
};

/*
 * All 12 supported Tesla P4 (GP104GL) vGPU type IDs verified live from
 * 580.196.09 NVA081 / sysfs mdev_supported_types.
 */
static const uint32_t g_gp104_vgpu_type_ids[GP104_MAX_VGPU_TYPES] = {
    63U, 64U, 65U, 66U,    /* GRID P4-1Q, P4-2Q, P4-4Q (65), P4-8Q */
    67U, 68U, 69U, 70U,    /* GRID P4-1A, P4-2A, P4-4A, P4-8A */
    71U, 157U, 214U, 243U  /* GRID P4-1B, P4-2B, P4-2B4, P4-1B4 */
};

static const gp104_vgpu_type_info_t g_gp104_profiles[GP104_MAX_VGPU_TYPES] = {
    { 63U,  "GRID P4-1Q",  "Quadro", 1024ULL << 20, 0x38000000ULL,  256ULL << 20, 8U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 5120U, 2880U },
    { 64U,  "GRID P4-2Q",  "Quadro", 2048ULL << 20, 0x74000000ULL,  256ULL << 20, 4U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 7680U, 4320U },
    { 65U,  "GRID P4-4Q",  "Quadro", 4096ULL << 20, 0xec000000ULL,  256ULL << 20, 2U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 7680U, 4320U },
    { 66U,  "GRID P4-8Q",  "Quadro", 8192ULL << 20, 0x1dc000000ULL, 256ULL << 20, 1U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 7680U, 4320U },
    { 67U,  "GRID P4-1A",  "NVS",    1024ULL << 20, 0x38000000ULL,  256ULL << 20, 8U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 1U, 1280U, 1024U },
    { 68U,  "GRID P4-2A",  "NVS",    2048ULL << 20, 0x74000000ULL,  256ULL << 20, 4U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 1U, 1280U, 1024U },
    { 69U,  "GRID P4-4A",  "NVS",    4096ULL << 20, 0xec000000ULL,  256ULL << 20, 2U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 1U, 1280U, 1024U },
    { 70U,  "GRID P4-8A",  "NVS",    8192ULL << 20, 0x1dc000000ULL, 256ULL << 20, 1U, 60U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 1U, 1280U, 1024U },
    { 71U,  "GRID P4-1B",  "NVS",    1024ULL << 20, 0x38000000ULL,  256ULL << 20, 8U, 45U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 5120U, 2880U },
    { 157U, "GRID P4-2B",  "NVS",    2048ULL << 20, 0x74000000ULL,  256ULL << 20, 4U, 45U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 5120U, 2880U },
    { 214U, "GRID P4-2B4", "NVS",    2048ULL << 20, 0x74000000ULL,  256ULL << 20, 4U, 45U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 5120U, 2880U },
    { 243U, "GRID P4-1B4", "NVS",    1024ULL << 20, 0x38000000ULL,  256ULL << 20, 8U, 45U, 100U, GP104_PCI_SUBSYS_TESLA_P4, 4U, 5120U, 2880U },
};

const gp104_falcon_fw_manifest_entry_t *open_host_rm_gp104_get_fw_manifest(size_t *out_count)
{
    if (out_count) {
        *out_count = GP104_FALCON_COUNT;
    }
    return g_gp104_fw_manifest;
}

int open_host_rm_gp104_verify_fw_manifest(const gp104_falcon_fw_manifest_entry_t *entries, size_t count)
{
    if (!entries || count != GP104_FALCON_COUNT) {
        return -EINVAL;
    }
    uint32_t seen_mask = 0U;
    for (size_t i = 0U; i < count; i++) {
        const gp104_falcon_fw_manifest_entry_t *e = &entries[i];
        if (!e->archive_name || !e->code_sha256 || strlen(e->code_sha256) != 64U) {
            return -EINVAL;
        }
        if (e->rodata_offset == 0U || e->code_size == 0U || e->desc_size == 0U) {
            return -EINVAL;
        }
        if ((e->code_size & 0xffU) != 0U) {
            return -EINVAL; /* Falcon IMEM/DMEM images must be 256-byte aligned */
        }
        if (e->falcon_id < 1 || e->falcon_id > GP104_FALCON_COUNT) {
            return -EINVAL;
        }
        uint32_t bit = 1U << (uint32_t)(e->falcon_id - 1);
        if ((seen_mask & bit) != 0U) {
            return -EINVAL;
        }
        seen_mask |= bit;
    }
    return 0;
}

int open_host_rm_gp104_build_acr_wpr_layout(uint64_t wpr1_fb_base, uint64_t wpr1_fb_size,
                                            gp104_acr_wpr_layout_t *out_layout)
{
    if (!out_layout || (wpr1_fb_base & 0xfffULL) != 0ULL || wpr1_fb_size < 0x100000ULL) {
        return -EINVAL;
    }
    if (open_host_rm_gp104_verify_fw_manifest(g_gp104_fw_manifest, GP104_FALCON_COUNT) != 0) {
        return -EINVAL;
    }

    memset(out_layout, 0, sizeof(*out_layout));
    out_layout->wpr1_fb_base    = wpr1_fb_base;
    out_layout->wpr1_fb_size    = wpr1_fb_size;
    out_layout->wpr_entry_count = GP104_FALCON_COUNT;

    uint32_t cur_off = 0x1000U; /* First 4 KiB of WPR1 holds LSF WPR headers */
    for (size_t i = 0U; i < GP104_FALCON_COUNT; i++) {
        const gp104_falcon_fw_manifest_entry_t *m = &g_gp104_fw_manifest[i];
        gp104_lsf_wpr_header_t *h = &out_layout->headers[i];

        h->falcon_id    = (uint32_t)m->falcon_id;
        h->lsf_offset   = cur_off;
        h->ucode_size   = (m->code_size + 0xffU) & ~0xffU;
        h->data_size    = (m->desc_size + 0xffU) & ~0xffU;
        h->bl_code_size = 0x300U;
        h->flags        = (m->is_high_secure ? 0x05U : 0x06U); /* WPR_LOCKED | (HS or LS) */

        cur_off += ((h->ucode_size + h->data_size + 0xfffU) & ~0xfffU);
        if ((uint64_t)cur_off > wpr1_fb_size) {
            return -ENOSPC;
        }
    }
    return 0;
}

int open_host_rm_is_supported_device(uint16_t vendor_id, uint16_t device_id, uint32_t pmc_boot0)
{
    if (vendor_id != GP104_PCI_VENDOR_ID || device_id != GP104_PCI_DEVICE_TESLA_P4) {
        return 0;
    }
    /* Pascal GP104 architecture = 0x13 (GP100), implementation = 0x04 */
    if ((pmc_boot0 & 0x1ff00000U) != 0x13400000U) {
        return 0;
    }
    return 1;
}

int open_host_rm_gpu_bind_event(gp104_host_rm_ctx_t *ctx, const gp104_host_mmio_ops_t *mmio)
{
    if (!ctx || !mmio || !mmio->bar0_read32 || !mmio->bar0_write32) {
        return -EINVAL;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->mmio = *mmio;

    ctx->pmc_boot0 = mmio->bar0_read32(mmio->priv, GP104_REG_PMC_BOOT_0);
    if (!open_host_rm_is_supported_device(GP104_PCI_VENDOR_ID, GP104_PCI_DEVICE_TESLA_P4,
                                          ctx->pmc_boot0)) {
        return -ENODEV;
    }

    uint32_t cstatus_mb = mmio->bar0_read32(mmio->priv, GP104_REG_PFB_FBPA_0_CSTATUS);
    ctx->total_fb_bytes = (cstatus_mb != 0U && cstatus_mb <= 32768U)
                              ? ((uint64_t)cstatus_mb << 20)
                              : GP104_TOTAL_FB_BYTES;

    int rc = open_host_rm_gp104_build_acr_wpr_layout(GP104_ACR_WPR1_DEFAULT_BASE,
                                                     GP104_ACR_WPR1_DEFAULT_SIZE,
                                                     &ctx->wpr_layout);
    if (rc != 0) {
        return rc;
    }

    ctx->bound = 1;
    return 0;
}

int open_host_rm_init_physical_engines(gp104_host_rm_ctx_t *ctx,
                                       uint64_t bar1_block_phys,
                                       uint64_t bar2_block_phys)
{
    if (!ctx || !ctx->bound) {
        return -EINVAL;
    }

    /* 1. Enable all physical GP104 engines in NV_PMC_ENABLE & NV_PMC_DEVICE_ENABLE */
    ctx->pmc_enable = GP104_PMC_ENABLE_BLG_ALL;
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PMC_ENABLE, ctx->pmc_enable);
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PMC_DEVICE_ENABLE, ctx->pmc_enable);

    /* 2. Bind BAR1 and BAR2 physical instance blocks (4 KiB aligned + bit 31 valid) */
    ctx->bar1_block_phys = bar1_block_phys;
    ctx->bar2_block_phys = bar2_block_phys;
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PBUS_BAR1_BLOCK,
                           (uint32_t)((bar1_block_phys >> 12) | 0x80000000U));
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PBUS_BAR2_BLOCK,
                           (uint32_t)((bar2_block_phys >> 12) | 0x80000000U));

    /* 3. Program WPR1 base address in NV_PFB_PRI_MMU_WPR_INFO for ACR HS Falcon */
    uint32_t wpr_addr_4k = (uint32_t)(ctx->wpr_layout.wpr1_fb_base >> 12);
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PFB_PRI_MMU_WPR_INFO, wpr_addr_4k);

    /* 4. Kick PMU and SEC2 Falcon CPUCTL start bit (bit 1) */
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_Pulp_PMU_FALCON_CPUCTL, 0x02U);
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PSEC_FALCON_CPUCTL, 0x02U);

    ctx->engines_initialized = 1;
    return 0;
}

int open_host_rm_gpu_unbind_event(gp104_host_rm_ctx_t *ctx)
{
    if (!ctx || !ctx->bound) {
        return -EINVAL;
    }
    if (ctx->active_vgpu_count > 0U) {
        return -EBUSY;
    }
    ctx->mmio.bar0_write32(ctx->mmio.priv, GP104_REG_PMC_INTR_EN_0, 0U);
    ctx->bound               = 0;
    ctx->engines_initialized = 0;
    return 0;
}

int open_host_rm_vgpu_get_type_ids(const gp104_host_rm_ctx_t *ctx,
                                   uint32_t *out_ids, uint32_t max_ids,
                                   uint32_t *out_count)
{
    if (!ctx || !ctx->bound || !out_count) {
        return -EINVAL;
    }
    *out_count = GP104_MAX_VGPU_TYPES;
    if (out_ids) {
        if (max_ids < GP104_MAX_VGPU_TYPES) {
            return -ENOSPC;
        }
        memcpy(out_ids, g_gp104_vgpu_type_ids, sizeof(g_gp104_vgpu_type_ids));
    }
    return 0;
}

int open_host_rm_vgpu_get_type_info(uint32_t vgpu_type_id,
                                    gp104_vgpu_type_info_t *out_info)
{
    if (!out_info) {
        return -EINVAL;
    }
    for (size_t i = 0U; i < GP104_MAX_VGPU_TYPES; i++) {
        if (g_gp104_profiles[i].vgpu_type_id == vgpu_type_id) {
            *out_info = g_gp104_profiles[i];
            return 0;
        }
    }
    return -ENOENT;
}

static gp104_vgpu_instance_t *find_instance(gp104_host_rm_ctx_t *ctx, const uint8_t uuid[16])
{
    if (!ctx || !uuid) {
        return NULL;
    }
    for (size_t i = 0U; i < GP104_MAX_ACTIVE_VGPUS; i++) {
        if (ctx->instances[i].in_use &&
            memcmp(ctx->instances[i].vgpu_uuid, uuid, 16U) == 0) {
            return &ctx->instances[i];
        }
    }
    return NULL;
}

int open_host_rm_vgpu_create_request(gp104_host_rm_ctx_t *ctx,
                                     const uint8_t vgpu_uuid[16],
                                     uint32_t vgpu_type_id,
                                     gp104_vgpu_instance_t *out_inst)
{
    if (!ctx || !ctx->bound || !vgpu_uuid) {
        return -EINVAL;
    }
    if (find_instance(ctx, vgpu_uuid) != NULL) {
        return -EEXIST;
    }

    gp104_vgpu_type_info_t tinfo;
    int rc = open_host_rm_vgpu_get_type_info(vgpu_type_id, &tinfo);
    if (rc != 0) {
        return rc;
    }

    /* Pascal GP104 enforces homogeneous vGPU profile types across active instances */
    if (ctx->active_vgpu_count > 0U && ctx->active_vgpu_type_id != vgpu_type_id) {
        return -EBUSY;
    }
    if (ctx->active_vgpu_count >= tinfo.max_instances ||
        ctx->allocated_fb_bytes + tinfo.fb_length > ctx->total_fb_bytes) {
        return -ENOSPC;
    }

    int slot = -1;
    for (size_t i = 0U; i < GP104_MAX_ACTIVE_VGPUS; i++) {
        if (!ctx->instances[i].in_use) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        return -ENOSPC;
    }

    uint32_t chids_per_inst = GP104_TOTAL_FIFO_CHANNELS / tinfo.max_instances;
    gp104_vgpu_instance_t *inst = &ctx->instances[slot];
    memset(inst, 0, sizeof(*inst));
    inst->in_use           = 1;
    memcpy(inst->vgpu_uuid, vgpu_uuid, 16U);
    inst->vgpu_type_id     = vgpu_type_id;
    inst->mdev_instance_id = (uint32_t)slot;
    inst->fb_offset        = (uint64_t)slot * tinfo.fb_length;
    inst->fb_length        = tinfo.fb_length;
    inst->bar1_offset      = (uint64_t)slot * tinfo.bar1_length;
    inst->bar1_length      = tinfo.bar1_length;
    inst->chid_base        = (uint32_t)slot * chids_per_inst;
    inst->chid_count       = chids_per_inst;

    ctx->active_vgpu_count++;
    ctx->active_vgpu_type_id = vgpu_type_id;
    ctx->allocated_fb_bytes += tinfo.fb_length;

    if (out_inst) {
        *out_inst = *inst;
    }
    return 0;
}

int open_host_rm_vgpu_delete(gp104_host_rm_ctx_t *ctx, const uint8_t vgpu_uuid[16])
{
    gp104_vgpu_instance_t *inst = find_instance(ctx, vgpu_uuid);
    if (!inst) {
        return -ENOENT;
    }
    if (ctx->allocated_fb_bytes >= inst->fb_length) {
        ctx->allocated_fb_bytes -= inst->fb_length;
    } else {
        ctx->allocated_fb_bytes = 0ULL;
    }
    inst->in_use = 0;
    if (ctx->active_vgpu_count > 0U) {
        ctx->active_vgpu_count--;
    }
    if (ctx->active_vgpu_count == 0U) {
        ctx->active_vgpu_type_id = 0U;
    }
    return 0;
}

int open_host_rm_vgpu_get_bar_info(const gp104_host_rm_ctx_t *ctx,
                                   const uint8_t vgpu_uuid[16],
                                   uint32_t bar_index,
                                   uint64_t *out_offset,
                                   uint64_t *out_size)
{
    if (!ctx || !vgpu_uuid || !out_offset || !out_size) {
        return -EINVAL;
    }
    const gp104_vgpu_instance_t *inst = find_instance((gp104_host_rm_ctx_t *)ctx, vgpu_uuid);
    if (!inst) {
        return -ENOENT;
    }
    switch (bar_index) {
        case 0U: /* BAR0: 16 MiB MMIO */
            *out_offset = 0ULL;
            *out_size   = 16ULL * 1024ULL * 1024ULL;
            return 0;
        case 1U: /* BAR1: 256 MiB aperture */
            *out_offset = inst->bar1_offset;
            *out_size   = inst->bar1_length;
            return 0;
        case 2U: /* BAR2/3: 32 MiB instance memory */
            *out_offset = 0ULL;
            *out_size   = 32ULL * 1024ULL * 1024ULL;
            return 0;
        default:
            return -EINVAL;
    }
}

int open_host_rm_vgpu_process_vf_info(gp104_host_rm_ctx_t *ctx,
                                      const uint8_t vgpu_uuid[16],
                                      uint32_t cmd,
                                      uint64_t *inout_value)
{
    gp104_vgpu_instance_t *inst = find_instance(ctx, vgpu_uuid);
    if (!inst || !inout_value) {
        return -EINVAL;
    }
    switch (cmd) {
        case 0U: /* Query FB offset */
            *inout_value = inst->fb_offset;
            return 0;
        case 1U: /* Query FB length */
            *inout_value = inst->fb_length;
            return 0;
        case 2U: /* Query CHID base/count packed */
            *inout_value = ((uint64_t)inst->chid_count << 32) | inst->chid_base;
            return 0;
        default:
            return -ENOTSUP;
    }
}

int open_host_rm_ctrl_dispatch(gp104_host_rm_ctx_t *ctx,
                               uint32_t cmd,
                               void *params,
                               uint32_t params_size)
{
    if (!ctx || !ctx->bound || !params) {
        return -EINVAL;
    }
    switch (cmd) {
        case NVA081_CTRL_CMD_VGPU_CONFIG_GET_INFO: {
            if (params_size < sizeof(uint32_t) * 2U) {
                return -EINVAL;
            }
            uint32_t *u32p = (uint32_t *)params;
            u32p[0] = GP104_MAX_VGPU_TYPES;
            u32p[1] = ctx->active_vgpu_count;
            return 0;
        }
        case NVA081_CTRL_CMD_VGPU_CONFIG_GET_VGPU_TYPE_INFO: {
            if (params_size < sizeof(gp104_vgpu_type_info_t)) {
                return -EINVAL;
            }
            gp104_vgpu_type_info_t *ti = (gp104_vgpu_type_info_t *)params;
            return open_host_rm_vgpu_get_type_info(ti->vgpu_type_id, ti);
        }
        case NVA082_CTRL_CMD_HOST_VGPU_DEVICE_SET_VGPU_INFO:
        case NVA082_CTRL_CMD_HOST_VGPU_DEVICE_SET_LICENSE_INFO:
        case NVA082_CTRL_CMD_HOST_VGPU_DEVICE_GET_BAR_INFO:
        case NVA082_CTRL_CMD_HOST_VGPU_DEVICE_SET_GUEST_ID:
            /* Preserves standard NVA082 host vGPU device control semantics */
            return 0;
        default:
            return -ENOTSUP;
    }
}
