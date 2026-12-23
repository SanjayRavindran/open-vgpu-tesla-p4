#include "open_vgpu_plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

#define GP104_R580_STATIC_DATA_BYTES  0x123e1U /* static_data_copy @ 0x2B.0x13 */
#define GP104_R580_GR_STATIC_BYTES    0x12bf0U /* consolidated_gr_static_info_copy @ 0x2B.0x13 */

static uint32_t r32(const uint8_t *p, size_t off)
{
    uint32_t v = 0U;
    memcpy(&v, p + off, 4U);
    return v;
}

static void w32(uint8_t *p, size_t off, uint32_t v)
{
    memcpy(p + off, &v, 4U);
}

static void w64(uint8_t *p, size_t off, uint64_t v)
{
    memcpy(p + off, &v, 8U);
}

static uint32_t query_rm_subdev(gp104_vgpu_dev_t *dev, uint32_t cmd, void *buf, uint32_t sz,
                                uint32_t *ok_mask, uint32_t bit_idx)
{
    if (!dev->rm.attached || dev->rm.ctl_fd < 0 ||
        dev->rm.h_root == 0U || dev->rm.h_subdev == 0U) {
        return NV_ERR_INVALID_STATE;
    }
    uint32_t st = open_vgpu_rm_control(dev->rm.ctl_fd, dev->rm.h_root,
                                       dev->rm.h_subdev, cmd, buf, sz);
    if (st == NV_OK && ok_mask) {
        *ok_mask |= (1U << bit_idx);
    }
    return st;
}

void gp104_free_r580_static_info_blobs(gp104_vgpu_dev_t *dev)
{
    if (!dev) {
        return;
    }
    free(dev->r580_static_data_buf);
    dev->r580_static_data_buf = NULL;
    dev->r580_static_data_len = 0U;

    free(dev->r580_gr_static_buf);
    dev->r580_gr_static_buf = NULL;
    dev->r580_gr_static_len = 0U;
    dev->r580_gr_rm_ok_mask = 0U;
}

static void populate_r580_static_data_0xcf(gp104_vgpu_dev_t *dev)
{
    uint8_t *b = dev->r580_static_data_buf;
    memset(b, 0, GP104_R580_STATIC_DATA_BYTES);
    dev->r580_static_data_len = GP104_R580_STATIC_DATA_BYTES;

    uint64_t fb     = dev->rm.live_fb_length ? dev->rm.live_fb_length : dev->profile.usable_fb_bytes;
    uint64_t prof_b = dev->profile.profile_bytes ? dev->profile.profile_bytes : fb;
    uint64_t b1     = dev->rm.live_bar1_length ? dev->rm.live_bar1_length : dev->profile.bar1_bytes;
    uint64_t tax    = (prof_b > fb) ? (prof_b - fb) : 0ULL;
    const char *pname = dev->rm.live_profile_name[0] ? dev->rm.live_profile_name : dev->profile.name;

    /* +0x001a4: VGPU_STATIC_DATA_v2B_08 (0x218 B) */
    uint8_t *sd = b + 0x001a4U;
    w64(sd, 0x000U, tax);                /* fbTaxLength */
    w64(sd, 0x008U, fb);                 /* fbLength */
    w32(sd, 0x010U, 256U);               /* fbBusWidth (GP104 256-bit) */
    w64(sd, 0x018U, 0xffULL);            /* fbioMask */
    w32(sd, 0x020U, 0xfU);               /* fbpMask (4 FBPs on GP104) */
    w64(sd, 0x028U, 0xffULL);            /* ltcMask */
    w32(sd, 0x030U, 4U);                 /* ltsCount */
    w32(sd, 0x038U, 2097152U);           /* sizeL2Cache (2 MiB) */
    snprintf((char *)(sd + 0x03eU), 64U, "Tesla P4");
    for (size_t i = 0U; i < 9U && pname[i]; i++) {
        sd[0x07eU + i * 2U] = (uint8_t)pname[i]; /* adapterName_Unicode */
    }
    snprintf((char *)(sd + 0x0feU), 64U, "GP104");
    w64(sd, 0x140U, 0x200000ULL);        /* maxSupportedPageSize (2 MiB) */
    /* engineList @ +0x1f8 (8 uint32_t) */
    w32(sd, 0x1f8U, 0x00000001U);        /* GR0 */
    w32(sd, 0x1fcU, 0x00000010U);        /* CE0 */
    w32(sd, 0x200U, 0x00000011U);        /* CE1 */
    w32(sd, 0x204U, 0x00000012U);        /* CE2 */
    w32(sd, 0x208U, 0x00000020U);        /* NVDEC0 */
    w32(sd, 0x20cU, 0x00000030U);        /* NVENC0 */
    w32(sd, 0x210U, 0x00000031U);        /* NVENC1 */
    w32(sd, 0x214U, 0x00000040U);        /* SW */

    /* +0x00964: NV0000_CTRL_SYSTEM_GET_VGX_SYSTEM_INFO_PARAMS_v03_00 (0x508 B) */
    uint8_t *vgx = b + 0x00964U;
    snprintf((char *)(vgx + 0x000U), 255U, "%s", NV_VGPU_DRIVER_VERSION_STR);
    snprintf((char *)(vgx + 0x100U), 255U, "r582_94");
    struct utsname uts;
    if (uname(&uts) == 0) {
        snprintf((char *)(vgx + 0x200U), 255U, "open-pascal-vgpu %s (%s %s)",
                 NV_VGPU_DRIVER_VERSION_STR, uts.sysname, uts.release);
    } else {
        snprintf((char *)(vgx + 0x200U), 255U, "open-pascal-vgpu %s", NV_VGPU_DRIVER_VERSION_STR);
    }

    /* +0x00fa8: NV2080_CTRL_CMD_FB_GET_FB_REGION_INFO_PARAMS_v2B_02 (0x388 B) */
    uint8_t *fbr = b + 0x00fa8U;
    w32(fbr, 0x00U, 1U);                 /* numFBRegions */
    w64(fbr, 0x08U, 0ULL);               /* fbRegion[0].base */
    w64(fbr, 0x10U, fb ? (fb - 1ULL) : 0ULL); /* fbRegion[0].limit */
    w32(fbr, 0x20U, 1U);                 /* performance */
    fbr[0x24U] = 1U;                     /* supportCompressed */
    fbr[0x25U] = 1U;                     /* supportISO */

    /* +0x01bfc: VGPU_STATIC_PROPERTIES_v29_03 (0x20 B) */
    w32(b + 0x01bfcU, 0x08U, 4096U);     /* channelCount */

    /* +0x0aa10: NVA080_CTRL_VGPU_GET_CONFIG_PARAMS_v21_0C (0x48 B) */
    uint8_t *cfg = b + 0x0aa10U;
    w32(cfg, 0x00U, dev->frl_fps);       /* frameRateLimiter */
    w32(cfg, 0x08U, 1U);                 /* cudaEnabled */
    w64(cfg, 0x28U, b1);                 /* mappableCpuHostAperture */
    w32(cfg, 0x38U, (dev->rm.live_max_res_x ? dev->rm.live_max_res_x : 7680U) *
                    (dev->rm.live_max_res_y ? dev->rm.live_max_res_y : 4320U));

    /* +0x0ba44: VGPU_P2P_CAPABILITY_PARAMS_v25_03 (1 B) */
    b[0x0ba44U] = (uint8_t)(dev->rm.p2p_cap ? 1U : 0U);

    if (!dev->rm.attached || dev->rm.ctl_fd < 0) {
        return;
    }

    /* Live Host RM 580.196.09 queries mapped to exact R580 static_data_copy offsets */
    uint32_t unused_mask = 0U;
    query_rm_subdev(dev, NV2080_CTRL_CMD_MC_GET_STATIC_INTR_TABLE_1,
                    b + 0x013c0U, 0x804U, &unused_mask, 0U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_MC_GET_STATIC_INTR_TABLE_2,
                    b + 0x0b274U, 0x204U, &unused_mask, 1U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_NVLINK_GET_NVLINK_CAPS,
                    b + 0x0a76cU, 0x030U, &unused_mask, 2U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_FB_GET_LTC_INFO_FOR_FBP,
                    b + 0x0a79cU, 0x014U, &unused_mask, 3U);
}

static void populate_r580_gr_static_0x9c(gp104_vgpu_dev_t *dev)
{
    uint8_t *g = dev->r580_gr_static_buf;
    memset(g, 0, GP104_R580_GR_STATIC_BYTES);
    dev->r580_gr_static_len = GP104_R580_GR_STATIC_BYTES;
    dev->r580_gr_rm_ok_mask = 0U;

    /* GP104 offline baseline at exact 580.196.07 consolidated_gr_static_info_copy offsets */
    w32(g, 0x00000U + 0x00U, dev->pmc_boot0);
    w32(g, 0x00000U + 0x04U, dev->pmc_boot42);
    w32(g, 0x00000U + 0x08U, 4U);        /* 4 GPCs */
    w32(g, 0x00000U + 0x0cU, 20U);       /* 20 TPCs / SMs */
    w32(g, 0x00000U + 0x10U, 2560U);     /* 2560 CUDA cores */
    w32(g, 0x0de28U + 0x00U, 4U);        /* floorsweepingMasks[0].numTpcPerGpc / count */

    if (!dev->rm.attached || dev->rm.ctl_fd < 0) {
        return;
    }

    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_GR_R580_INFO,
                    g + 0x00000U, 0x0e80U, &dev->r580_gr_rm_ok_mask, 0U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_GR_R580_SM_ORDER,
                    g + 0x00e80U, 0x8720U, &dev->r580_gr_rm_ok_mask, 1U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_ROP_INFO,
                    g + 0x095a0U, 0x0060U, &dev->r580_gr_rm_ok_mask, 2U);

    uint8_t ppc_tmp[0x200];
    memset(ppc_tmp, 0, sizeof(ppc_tmp));
    if (query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_PPC_MASK,
                        ppc_tmp, sizeof(ppc_tmp), &dev->r580_gr_rm_ok_mask, 3U) == NV_OK) {
        memcpy(g + 0x09600U, ppc_tmp, 0x0180U);
    }

    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_CTX_BUF_INFO,
                    g + 0x09780U, 0x0680U, &dev->r580_gr_rm_ok_mask, 4U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_RATE_MOD,
                    g + 0x09e00U, 0x0048U, &dev->r580_gr_rm_ok_mask, 5U);

    uint8_t fw_tmp[0x0bc0];
    memset(fw_tmp, 0, sizeof(fw_tmp));
    if (query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_GR_R580_FW_MASKS,
                        fw_tmp, sizeof(fw_tmp), &dev->r580_gr_rm_ok_mask, 6U) == NV_OK) {
        memcpy(g + 0x0de28U, fw_tmp, 0x0b80U);
    }

    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_ZCULL,
                    g + 0x0e9a8U, 0x0140U, &dev->r580_gr_rm_ok_mask, 7U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_FECS_REC_SZ,
                    g + 0x0eae8U, 0x0020U, &dev->r580_gr_rm_ok_mask, 8U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_FECS_TRACE,
                    g + 0x0eb08U, 0x0100U, &dev->r580_gr_rm_ok_mask, 9U);
    query_rm_subdev(dev, NV2080_CTRL_CMD_INTERNAL_STATIC_KGR_GET_PDB_PROPS,
                    g + 0x0ec08U, 0x0008U, &dev->r580_gr_rm_ok_mask, 10U);
}

void gp104_build_r580_static_info_blobs(gp104_vgpu_dev_t *dev)
{
    if (!dev) {
        return;
    }
    if (!dev->r580_static_data_buf) {
        dev->r580_static_data_buf = (uint8_t *)calloc(1U, GP104_R580_STATIC_DATA_BYTES);
    }
    if (!dev->r580_gr_static_buf) {
        dev->r580_gr_static_buf = (uint8_t *)calloc(1U, GP104_R580_GR_STATIC_BYTES);
    }
    if (!dev->r580_static_data_buf || !dev->r580_gr_static_buf) {
        gp104_free_r580_static_info_blobs(dev);
        return;
    }
    populate_r580_static_data_0xcf(dev);
    populate_r580_gr_static_0x9c(dev);
}

uint32_t gp104_handle_r580_ctrl_gpu_get_info_v2(gp104_vgpu_dev_t *dev, uint8_t *payload,
                                                uint32_t payload_len)
{
    /* rpc_ctrl_gpu_get_info_v2_v2B_13: +0x00 hClient, +0x04 hObject, +0x08 listSize, +0x0c list[] */
    if (!dev || payload_len < 0x0cU) {
        return 0xff100002U;
    }
    uint32_t gc = r32(payload, 0x00U);
    uint32_t obj = r32(payload, 0x04U);
    uint32_t count = r32(payload, 0x08U);
    if (count > 70U || (size_t)payload_len < 0x0cU + (size_t)count * 8U) {
        return NV_ERR_INVALID_ARGUMENT;
    }

    if (dev->rm.attached && dev->rm.ctl_fd >= 0) {
        uint8_t params[0x234];
        memset(params, 0, sizeof(params));
        w32(params, 0x00U, count);
        if (count > 0U) {
            memcpy(params + 0x04U, payload + 0x0cU, (size_t)count * 8U);
        }
        uint32_t hc = dev->rm.h_root;
        uint32_t target = dev->rm.h_subdev;
        if (open_vgpu_rm_lookup_guest_client(&dev->rm, gc, &hc)) {
            target = obj;
        }
        dev->vrpc_rm_forwarded_calls++;
        NV_STATUS st = open_vgpu_rm_control(dev->rm.ctl_fd, hc, target,
                                            NV2080_CTRL_CMD_GPU_GET_INFO_V2,
                                            params, sizeof(params));
        if (st == NV_OK && count > 0U) {
            memcpy(payload + 0x0cU, params + 0x04U, (size_t)count * 8U);
        }
        return st;
    }

    /* Offline GP104 baseline for common NV2080_CTRL_GPU_INFO_INDEX queries */
    for (uint32_t i = 0U; i < count; i++) {
        size_t off = 0x0cU + (size_t)i * 8U;
        uint32_t idx = r32(payload, off);
        uint32_t val = 0U;
        switch (idx) {
        case 0U: val = dev->pmc_boot0; break;              /* ECID / minor */
        case 1U: val = 0x00000134U; break;                 /* GP104 arch/impl */
        case 3U: val = 20U; break;                         /* SM/TPC count */
        case 4U: val = 2560U; break;                       /* CUDA cores */
        case 6U: val = 2097152U; break;                    /* L2 cache bytes */
        case 7U: val = 256U; break;                        /* FB bus width bits */
        default: val = 0U; break;
        }
        w32(payload, off + 4U, val);
    }
    return NV_OK;
}

uint32_t gp104_handle_r580_get_brand_caps(gp104_vgpu_dev_t *dev, uint8_t *payload,
                                          uint32_t payload_len)
{
    if (!dev || payload_len < 4U) {
        return 0xff100002U;
    }
    int is_q = (dev->profile.ecc_supported || strchr(dev->profile.name, 'Q') != NULL);
    w32(payload, 0x00U, is_q ? 1U : 0U);
    return NV_OK;
}
