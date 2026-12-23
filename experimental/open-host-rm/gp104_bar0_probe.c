/* SPDX-License-Identifier: MIT */
/*
 * gp104_bar0_probe.c - Safe read-only live BAR0 hardware verifier for Tesla P4 (GP104)
 */

#include "open_host_rm_gp104.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define BAR0_MAP_BYTES (16U * 1024U * 1024U)

typedef struct {
    const volatile uint32_t *regs;
} ro_bar0_ctx_t;

static uint32_t ro_bar0_read32(void *priv, uint32_t offset)
{
    const ro_bar0_ctx_t *ctx = (const ro_bar0_ctx_t *)priv;
    if (!ctx || !ctx->regs || offset >= BAR0_MAP_BYTES || (offset & 3U) != 0U) {
        return 0xffffffffU;
    }
    return ctx->regs[offset >> 2];
}

static void noop_bar0_write32(void *priv, uint32_t offset, uint32_t val)
{
    (void)priv;
    (void)offset;
    (void)val;
}

static uint32_t read_pci_hex(const char *bdf, const char *attr)
{
    char path[256];
    char buf[64];
    snprintf(path, sizeof(path), "/sys/bus/pci/devices/%s/%s", bdf, attr);
    FILE *fp = fopen(path, "r");
    if (!fp) {
        return 0U;
    }
    uint32_t v = 0U;
    if (fgets(buf, sizeof(buf), fp)) {
        sscanf(buf, "%x", &v);
    }
    fclose(fp);
    return v;
}

int main(int argc, char **argv)
{
    const char *bdf = (argc > 1) ? argv[1] : "0000:01:00.0";
    uint16_t vendor = (uint16_t)read_pci_hex(bdf, "vendor");
    uint16_t device = (uint16_t)read_pci_hex(bdf, "device");

    char res0[256];
    snprintf(res0, sizeof(res0), "/sys/bus/pci/devices/%s/resource0", bdf);
    int fd = open(res0, O_RDONLY | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "open(%s) failed: %s\n", res0, strerror(errno));
        return 1;
    }

    void *map = mmap(NULL, BAR0_MAP_BYTES, PROT_READ, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        fprintf(stderr, "mmap(%s) failed: %s\n", res0, strerror(errno));
        close(fd);
        return 1;
    }

    ro_bar0_ctx_t ro = { .regs = (const volatile uint32_t *)map };
    uint32_t boot0 = ro_bar0_read32(&ro, GP104_REG_PMC_BOOT_0);
    if (!open_host_rm_is_supported_device(vendor, device, boot0)) {
        fprintf(stderr, "Unsupported device %s: vendor=0x%04x device=0x%04x pmc_boot0=0x%08x\n",
                bdf, vendor, device, boot0);
        munmap(map, BAR0_MAP_BYTES);
        close(fd);
        return 2;
    }

    gp104_host_mmio_ops_t ops = {
        .priv = &ro,
        .bar0_read32 = ro_bar0_read32,
        .bar0_write32 = noop_bar0_write32,
    };
    gp104_host_rm_ctx_t ctx;
    int rc = open_host_rm_gpu_bind_event(&ctx, &ops);
    if (rc != 0) {
        fprintf(stderr, "open_host_rm_gpu_bind_event failed: %d\n", rc);
        munmap(map, BAR0_MAP_BYTES);
        close(fd);
        return 3;
    }

    uint32_t pmc_en  = ro_bar0_read32(&ro, GP104_REG_PMC_ENABLE);
    uint32_t wpr_inf = ro_bar0_read32(&ro, GP104_REG_PFB_PRI_MMU_WPR_INFO);
    uint32_t cstatus = ro_bar0_read32(&ro, GP104_REG_PFB_FBPA_0_CSTATUS);

    uint32_t ids[GP104_MAX_VGPU_TYPES];
    uint32_t cnt = 0U;
    rc = open_host_rm_vgpu_get_type_ids(&ctx, ids, GP104_MAX_VGPU_TYPES, &cnt);

    printf("Tesla P4 (%s) R580 %s Live BAR0 Probe:\n", bdf, GP104_HOST_RM_DRIVER_VERSION);
    printf("  PCI ID:         %04x:%04x\n", vendor, device);
    printf("  NV_PMC_BOOT_0:  0x%08x\n", ctx.pmc_boot0);
    printf("  NV_PMC_ENABLE:  0x%08x\n", pmc_en);
    printf("  FBPA_0_CSTATUS: %u MiB (total_fb=%llu MiB)\n",
           cstatus, (unsigned long long)(ctx.total_fb_bytes >> 20));
    printf("  WPR_INFO:       0x%08x (planned WPR1 base=0x%llx, entries=%u)\n",
           wpr_inf, (unsigned long long)ctx.wpr_layout.wpr1_fb_base, ctx.wpr_layout.wpr_entry_count);
    printf("  Profiles:       %u types (rc=%d)\n", cnt, rc);

    munmap(map, BAR0_MAP_BYTES);
    close(fd);
    return (rc == 0 && cnt == GP104_MAX_VGPU_TYPES) ? 0 : 4;
}
