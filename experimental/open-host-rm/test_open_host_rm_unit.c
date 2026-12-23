/* SPDX-License-Identifier: MIT */
/*
 * test_open_host_rm_unit.c - Unit Test Suite for open-host-rm (R580 GP104 Physical RM HAL)
 */

#include "open_host_rm_gp104.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t pmc_boot0;
    uint32_t pmc_enable;
    uint32_t pmc_dev_enable;
    uint32_t pmc_intr_en0;
    uint32_t bar1_block;
    uint32_t bar2_block;
    uint32_t wpr_info;
    uint32_t cstatus_mb;
    uint32_t pmu_cpuctl;
    uint32_t sec2_cpuctl;
} mock_gp104_bar0_t;

static uint32_t mock_bar0_read32(void *priv, uint32_t offset)
{
    mock_gp104_bar0_t *hw = (mock_gp104_bar0_t *)priv;
    switch (offset) {
        case GP104_REG_PMC_BOOT_0:         return hw->pmc_boot0;
        case GP104_REG_PMC_ENABLE:         return hw->pmc_enable;
        case GP104_REG_PFB_FBPA_0_CSTATUS: return hw->cstatus_mb;
        default:                           return 0U;
    }
}

static void mock_bar0_write32(void *priv, uint32_t offset, uint32_t val)
{
    mock_gp104_bar0_t *hw = (mock_gp104_bar0_t *)priv;
    switch (offset) {
        case GP104_REG_PMC_INTR_EN_0:          hw->pmc_intr_en0   = val; break;
        case GP104_REG_PMC_ENABLE:             hw->pmc_enable     = val; break;
        case GP104_REG_PMC_DEVICE_ENABLE:      hw->pmc_dev_enable = val; break;
        case GP104_REG_PBUS_BAR1_BLOCK:        hw->bar1_block     = val; break;
        case GP104_REG_PBUS_BAR2_BLOCK:        hw->bar2_block     = val; break;
        case GP104_REG_PFB_PRI_MMU_WPR_INFO:   hw->wpr_info       = val; break;
        case GP104_REG_Pulp_PMU_FALCON_CPUCTL: hw->pmu_cpuctl     = val; break;
        case GP104_REG_PSEC_FALCON_CPUCTL:     hw->sec2_cpuctl    = val; break;
        default: break;
    }
}

static void test_fw_manifest_and_acr_wpr_layout(void)
{
    size_t cnt = 0U;
    const gp104_falcon_fw_manifest_entry_t *manifest = open_host_rm_gp104_get_fw_manifest(&cnt);
    assert(manifest != NULL && cnt == GP104_FALCON_COUNT);
    assert(open_host_rm_gp104_verify_fw_manifest(manifest, cnt) == 0);
    assert(strcmp(manifest[0].archive_name, "acr/gp104_acr_bl") == 0);
    assert(manifest[0].rodata_offset == 0x0002eb50U && manifest[0].code_size == 1280U);
    assert(strcmp(manifest[1].archive_name, "pmu/gp104_pmu_bl") == 0);
    assert(manifest[1].rodata_offset == 0x00036b60U && manifest[1].code_size == 768U);
    assert(strcmp(manifest[4].archive_name, "nvdec/gp104_nvdec_ucode") == 0);
    assert(manifest[4].rodata_offset == 0x0002daa0U && manifest[4].code_size == 110336U);
    assert(strcmp(manifest[7].archive_name, "sec2/gp104_sec2_hs") == 0);
    assert(manifest[7].rodata_offset == 0x00036698U && manifest[7].code_size == 65792U);

    gp104_acr_wpr_layout_t layout;
    assert(open_host_rm_gp104_build_acr_wpr_layout(GP104_ACR_WPR1_DEFAULT_BASE,
                                                   GP104_ACR_WPR1_DEFAULT_SIZE,
                                                   &layout) == 0);
    assert(layout.wpr_entry_count == GP104_FALCON_COUNT);
    assert(layout.headers[0].falcon_id == GP104_FALCON_ID_ACR_HS);
    assert(layout.headers[0].lsf_offset == 0x1000U);
    assert((layout.headers[0].flags & 0x05U) == 0x05U);
}

static void test_physical_bringup_and_50_50_vgpu_split(void)
{
    mock_gp104_bar0_t hw;
    memset(&hw, 0, sizeof(hw));
    hw.pmc_boot0  = GP104_PMC_BOOT_0_EXPECTED;
    hw.cstatus_mb = 8192U;

    gp104_host_mmio_ops_t ops = {
        .priv         = &hw,
        .bar0_read32  = mock_bar0_read32,
        .bar0_write32 = mock_bar0_write32
    };

    gp104_host_rm_ctx_t ctx;
    assert(open_host_rm_gpu_bind_event(&ctx, &ops) == 0);
    assert(ctx.bound == 1 && ctx.total_fb_bytes == GP104_TOTAL_FB_BYTES);

    assert(open_host_rm_init_physical_engines(&ctx, 0x1fe000000ULL, 0x1fe010000ULL) == 0);
    assert(hw.pmc_enable == GP104_PMC_ENABLE_BLG_ALL);
    assert(hw.bar1_block == (uint32_t)((0x1fe000000ULL >> 12) | 0x80000000U));
    assert(hw.wpr_info == (uint32_t)(GP104_ACR_WPR1_DEFAULT_BASE >> 12));
    assert(hw.pmu_cpuctl == 0x02U && hw.sec2_cpuctl == 0x02U);

    /* Query all 12 R580 580.196.09 Tesla P4 vGPU profile IDs */
    uint32_t type_ids[GP104_MAX_VGPU_TYPES];
    uint32_t type_cnt = 0U;
    assert(open_host_rm_vgpu_get_type_ids(&ctx, type_ids, GP104_MAX_VGPU_TYPES, &type_cnt) == 0);
    assert(type_cnt == 12U);

    for (uint32_t i = 0; i < type_cnt; i++) {
        gp104_vgpu_type_info_t ti;
        assert(open_host_rm_vgpu_get_type_info(type_ids[i], &ti) == 0);
        assert(ti.subsys_id == GP104_PCI_SUBSYS_TESLA_P4);
        assert(ti.bar1_length == 256ULL << 20);
    }

    gp104_vgpu_type_info_t t65;
    memset(&t65, 0, sizeof(t65));
    t65.vgpu_type_id = 65U;
    assert(open_host_rm_ctrl_dispatch(&ctx, NVA081_CTRL_CMD_VGPU_CONFIG_GET_VGPU_TYPE_INFO,
                                      &t65, sizeof(t65)) == 0);
    assert(strcmp(t65.profile_name, "GRID P4-4Q") == 0);
    assert(strcmp(t65.class_name, "Quadro") == 0);
    assert(t65.usable_fb_bytes == 0xec000000ULL && t65.max_instances == 2U);
    assert(t65.subsys_id == GP104_PCI_SUBSYS_GRID_P4_4Q);

    gp104_vgpu_type_info_t t243;
    memset(&t243, 0, sizeof(t243));
    t243.vgpu_type_id = 243U;
    assert(open_host_rm_ctrl_dispatch(&ctx, NVA081_CTRL_CMD_VGPU_CONFIG_GET_VGPU_TYPE_INFO,
                                      &t243, sizeof(t243)) == 0);
    assert(strcmp(t243.profile_name, "GRID P4-1B4") == 0);
    assert(t243.frl_fps == 45U && t243.max_instances == 8U);

    /* Create 2 GRID P4-4Q instances (50/50 split) */
    const uint8_t uuid_win11[16] = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,1 };
    const uint8_t uuid_alma[16]  = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,2 };
    const uint8_t uuid_extra[16] = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,3 };

    gp104_vgpu_instance_t i0, i1;
    assert(open_host_rm_vgpu_create_request(&ctx, uuid_win11, 65U, &i0) == 0);
    assert(i0.fb_offset == 0ULL && i0.chid_base == 0U && i0.chid_count == 2048U);

    /* Heterogeneous profile (e.g. P4-2Q while P4-4Q is active) must be rejected with -EBUSY */
    assert(open_host_rm_vgpu_create_request(&ctx, uuid_extra, 64U, NULL) == -EBUSY);

    assert(open_host_rm_vgpu_create_request(&ctx, uuid_alma, 65U, &i1) == 0);
    assert(i1.fb_offset == (4096ULL << 20) && i1.chid_base == 2048U && i1.chid_count == 2048U);
    assert(open_host_rm_vgpu_create_request(&ctx, uuid_extra, 65U, NULL) == -ENOSPC);

    /* Verify BAR aperture & VF info queries */
    uint64_t b1_off = 0ULL, b1_sz = 0ULL, val = 0ULL;
    assert(open_host_rm_vgpu_get_bar_info(&ctx, uuid_alma, 1U, &b1_off, &b1_sz) == 0);
    assert(b1_off == (256ULL << 20) && b1_sz == (256ULL << 20));
    assert(open_host_rm_vgpu_process_vf_info(&ctx, uuid_alma, 2U, &val) == 0);
    assert((val & 0xffffffffU) == 2048U && (val >> 32) == 2048U);

    assert(open_host_rm_vgpu_delete(&ctx, uuid_win11) == 0);
    assert(open_host_rm_vgpu_delete(&ctx, uuid_alma) == 0);
    assert(open_host_rm_gpu_unbind_event(&ctx) == 0);
}

int main(void)
{
    test_fw_manifest_and_acr_wpr_layout();
    test_physical_bringup_and_50_50_vgpu_split();
    printf("PASS: All open-host-rm R580 unit tests passed\n");
    return 0;
}
