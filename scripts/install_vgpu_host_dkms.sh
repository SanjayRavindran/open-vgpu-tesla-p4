#!/usr/bin/env bash
set -euo pipefail

# Reproducible DKMS host installer for NVIDIA 580.196.09-vgpu-kvm on:
#   - Ubuntu 24.04 / 26.04 KVM hosts
#   - Proxmox VE 8 / 9 hosts
# Packages nvidia.ko + nvidia-vgpu-vfio.ko under DKMS and installs our clean-room
# open-source host daemons (open-nvidia-vgpud, libopen-vgxcfg.so, open-nvidia-xid-logd,
# open-nvidia-vgpu-mgr, open-nvidia-smi, libopen-nvidia-ml.so) alongside libnvidia-vgpu.so.

RUN_FILE=""
OPEN_VGPUD=""
OPEN_VGXCFG=""
OPEN_XID_LOGD=""
OPEN_VGPU_MGR=""
SKIP_BUILD_OPEN=0
WITH_EXPERIMENTAL=0
DRY_RUN=0

usage() {
  cat <<'EOF'
Usage: install_vgpu_host_dkms.sh --run-file <NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run> [options]

Options:
  --run-file <path>       Path to NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run (required unless --dry-run)
  --open-vgpud <path>     Prebuilt open-nvidia-vgpud binary (optional; auto-built if cargo present)
  --open-vgxcfg <path>    Prebuilt libopen-vgxcfg.so library (optional; auto-built if gcc present)
  --open-xid-logd <path>  Prebuilt open-nvidia-xid-logd binary (optional; auto-built if gcc present)
  --open-vgpu-mgr <path>  Prebuilt open-nvidia-vgpu-mgr binary (optional; auto-built if gcc present)
  --skip-build-open       Do not invoke cargo/gcc to build missing open daemons
  --with-experimental     Also build/install experimental/open-vgpu-plugin and experimental/open-host-rm
  --dry-run               Print exact planned actions without modifying the system
  -h, --help              Show this help text
EOF
}

while [ $# -gt 0 ]; do
  case "$1" in
    --run-file) RUN_FILE="${2:-}"; shift 2 ;;
    --open-vgpud) OPEN_VGPUD="${2:-}"; shift 2 ;;
    --open-vgxcfg) OPEN_VGXCFG="${2:-}"; shift 2 ;;
    --open-xid-logd) OPEN_XID_LOGD="${2:-}"; shift 2 ;;
    --open-vgpu-mgr) OPEN_VGPU_MGR="${2:-}"; shift 2 ;;
    --skip-build-open) SKIP_BUILD_OPEN=1; shift ;;
    --with-experimental) WITH_EXPERIMENTAL=1; shift ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown argument: $1" >&2; usage >&2; exit 2 ;;
  esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
PKG_NAME="nvidia-vgpu-kvm"
PKG_VER="580.196.09"
DKMS_SRC="/usr/src/${PKG_NAME}-${PKG_VER}"
OPT_DIR="/opt/nvidia-vgpu-580"
KVER="$(uname -r)"

IS_PROXMOX=0
if command -v pveversion >/dev/null 2>&1 || [ -f /etc/pve/local/pve-ssl.pem ]; then
  IS_PROXMOX=1
fi

run_cmd() {
  if [ "$DRY_RUN" -eq 1 ]; then
    printf '[dry-run] %s\n' "$*"
  else
    eval "$@"
  fi
}

if [ "$DRY_RUN" -eq 0 ]; then
  if [ "$(id -u)" -ne 0 ]; then
    echo "Run as root (sudo)." >&2
    exit 1
  fi
  if [ -z "$RUN_FILE" ] || [ ! -f "$RUN_FILE" ]; then
    echo "Missing --run-file <NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run>." >&2
    exit 1
  fi
fi

echo "=== Host vGPU DKMS Installer (${PKG_NAME}/${PKG_VER}, kernel ${KVER}, proxmox=${IS_PROXMOX}) ==="

# 1. Install prerequisite build/DKMS packages
if [ "$IS_PROXMOX" -eq 1 ]; then
  HEADERS_PKG="proxmox-headers-${KVER}"
  FALLBACK_HEADERS_PKG="pve-headers-${KVER}"
  META_HEADERS_PKG="proxmox-default-headers"
  echo "Detected Proxmox VE 8/9 host; prerequisite packages: dkms build-essential ${META_HEADERS_PKG} ${HEADERS_PKG} (or ${FALLBACK_HEADERS_PKG}) patchelf mdevctl"
else
  HEADERS_PKG="linux-headers-${KVER}"
  FALLBACK_HEADERS_PKG="linux-headers-amd64"
  META_HEADERS_PKG="linux-headers-generic"
  echo "Detected Ubuntu/Debian KVM host; prerequisite packages: dkms build-essential ${META_HEADERS_PKG} ${HEADERS_PKG} qemu-system-x86 ovmf swtpm patchelf mdevctl"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "[dry-run] apt-get update && apt-get install -y dkms build-essential ${META_HEADERS_PKG} ${HEADERS_PKG} patchelf mdevctl"
else
  DEBIAN_FRONTEND=noninteractive apt-get update -qq
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq dkms build-essential "${META_HEADERS_PKG}" "${HEADERS_PKG}" patchelf mdevctl || \
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq dkms build-essential "${FALLBACK_HEADERS_PKG}" patchelf mdevctl || \
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq dkms build-essential "${META_HEADERS_PKG}" patchelf mdevctl || \
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq dkms build-essential patchelf mdevctl
  if [ "$IS_PROXMOX" -eq 1 ] && ! grep -qE "intel_iommu=on|amd_iommu=on|iommu=pt" /proc/cmdline 2>/dev/null; then
    echo "WARNING: IOMMU is not active in /proc/cmdline on this Proxmox VE host." >&2
    echo "  - For GRUB (/etc/default/grub): add 'intel_iommu=on iommu=pt' to GRUB_CMDLINE_LINUX_DEFAULT && update-grub" >&2
    echo "  - For systemd-boot (/etc/kernel/cmdline): append 'intel_iommu=on iommu=pt' && proxmox-boot-tool refresh" >&2
  fi
fi

# 2. Build open-source host daemons & libraries if not explicitly passed
if [ "$SKIP_BUILD_OPEN" -eq 0 ] && [ "$DRY_RUN" -eq 0 ]; then
  if [ -z "$OPEN_VGPUD" ] && [ -f "$REPO_ROOT/nova-vgpu/Cargo.toml" ] && command -v cargo >/dev/null 2>&1; then
    (cd "$REPO_ROOT/nova-vgpu" && cargo build --release --bin open-nvidia-vgpud)
    OPEN_VGPUD="$REPO_ROOT/nova-vgpu/target/release/open-nvidia-vgpud"
  fi
  if [ -z "$OPEN_VGXCFG" ] && [ -f "$REPO_ROOT/open-vgxcfg/Makefile" ] && command -v gcc >/dev/null 2>&1; then
    make -C "$REPO_ROOT/open-vgxcfg" all
    OPEN_VGXCFG="$REPO_ROOT/open-vgxcfg/libopen-vgxcfg.so"
  fi
  if [ -z "$OPEN_XID_LOGD" ] && [ -f "$REPO_ROOT/open-xid-logd/Makefile" ] && command -v gcc >/dev/null 2>&1; then
    make -C "$REPO_ROOT/open-xid-logd" all
    OPEN_XID_LOGD="$REPO_ROOT/open-xid-logd/open-nvidia-xid-logd"
  fi
  if [ -z "$OPEN_VGPU_MGR" ] && [ -f "$REPO_ROOT/open-vgpu-mgr/Makefile" ] && command -v gcc >/dev/null 2>&1; then
    make -C "$REPO_ROOT/open-vgpu-mgr" all
    OPEN_VGPU_MGR="$REPO_ROOT/open-vgpu-mgr/open-nvidia-vgpu-mgr"
  fi
  if [ -f "$REPO_ROOT/open-nvml-smi/Makefile" ] && command -v gcc >/dev/null 2>&1; then
    make -C "$REPO_ROOT/open-nvml-smi" all
  fi
  if [ "$WITH_EXPERIMENTAL" -eq 1 ]; then
    if [ -f "$REPO_ROOT/experimental/open-vgpu-plugin/Makefile" ] && command -v gcc >/dev/null 2>&1; then
      make -C "$REPO_ROOT/experimental/open-vgpu-plugin" all
    fi
    if [ -f "$REPO_ROOT/experimental/open-host-rm/Makefile" ] && command -v gcc >/dev/null 2>&1; then
      make -C "$REPO_ROOT/experimental/open-host-rm" all
    fi
  fi
else
  echo "[plan] Resolve/build stable host daemons: open-nvidia-vgpud, libopen-vgxcfg.so, open-nvidia-xid-logd, open-nvidia-vgpu-mgr, open-nvml-smi"
  if [ "$WITH_EXPERIMENTAL" -eq 1 ]; then
    echo "[plan] Also build experimental/: libopen-nvidia-vgpu.so, libopen-host-rm-gp104.so"
  fi
fi

if [ "$DRY_RUN" -eq 0 ]; then
  for req_bin in "$OPEN_VGPUD" "$OPEN_VGXCFG" "$OPEN_XID_LOGD" "$OPEN_VGPU_MGR"; do
    if [ -z "$req_bin" ] || [ ! -f "$req_bin" ]; then
      echo "Missing open-source host daemon artifact ($req_bin). Pass --open-* or install cargo+gcc." >&2
      exit 1
    fi
  done
fi

# 3. Extract NVIDIA .run payload & register DKMS
if [ "$DRY_RUN" -eq 1 ]; then
  echo "[dry-run] Extract ${RUN_FILE:-NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run} -> ${DKMS_SRC}"
  echo "[dry-run] Patch _nv060499rm RSA check in nv-kernel.o_binary (0xc85b7) for Tesla P4 vgpuConfig.xml"
  echo "[dry-run] Patch nvidia-vgpu-vfio.c BAR1 page-fault race via tools/patch_r580_vfio_bar1_fault.py"
  echo "[dry-run] Patch /usr/share/nvidia/vgpu/vgpuConfig.xml via tools/patch_r580_vgpu_config_xml.py (10de:1bb3 / SUBSYS_11D8)"
  echo "[dry-run] Write ${DKMS_SRC}/dkms.conf (nvidia + nvidia-vgpu-vfio -> /updates/dkms)"
  echo "[dry-run] dkms add -m ${PKG_NAME} -v ${PKG_VER} && dkms build -m ${PKG_NAME} -v ${PKG_VER} && dkms install -m ${PKG_NAME} -v ${PKG_VER}"
  echo "[dry-run] Install ${OPT_DIR}/{nvidia-vgpu-mgr,nvidia-smi,open-nvidia-vgpud->nvidia-vgpud,open-nvidia-xid-logd->nvidia-xid-logd} and lib/"
  if [ "$WITH_EXPERIMENTAL" -eq 1 ]; then
    echo "[dry-run] Install experimental/ libs (libopen-nvidia-vgpu.so with distinct SONAME, libopen-host-rm-gp104.so)"
  fi
  echo "[dry-run] Configure /etc/modprobe.d/blacklist-nouveau.conf and /etc/modules-load.d/nvidia-vgpu.conf"
  echo "[dry-run] Install /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh, /etc/apt/apt.conf.d/99-nvidia-vgpu-dkms, and systemd units: nvidia-vgpu-dkms-ensure.service, nvidia-vgpud.service (Type=oneshot), nvidia-vgpu-mgr.service (clean LD_LIBRARY_PATH), nvidia-xid-logd.service"
  exit 0
fi

TMP_EXTRACT="$(mktemp -d /tmp/vgpu580_dkms.XXXXXX)"
trap 'rm -rf "$TMP_EXTRACT"' EXIT
bash "$RUN_FILE" --extract-only --target "$TMP_EXTRACT/pkg" >/dev/null

# Remove any prior DKMS registration of this version cleanly
if dkms status -m "$PKG_NAME" -v "$PKG_VER" | grep -q "$PKG_NAME"; then
  dkms remove -m "$PKG_NAME" -v "$PKG_VER" --all || true
fi
rm -rf "$DKMS_SRC"
mkdir -p "$DKMS_SRC"
cp -a "$TMP_EXTRACT/pkg/kernel/." "$DKMS_SRC/"

# Bypass _nv060499rm RSA signature validation at file offset 0xc85b7 (.text+0xc8577)
# so Tesla P4 (10de:1bb3) vgpuConfig.xml profiles load cleanly on 580.196.09.
python3 - "${DKMS_SRC}/nvidia/nv-kernel.o_binary" <<'PY'
import sys
path = sys.argv[1]
off = 0xc85b7
expected = bytes.fromhex("31d2be80000000488d7d50")
patch = bytes.fromhex("4531ede9c9000000909090")
with open(path, "r+b") as f:
    f.seek(off)
    cur = f.read(11)
    assert cur == expected, f"Unexpected bytes at {hex(off)}: {cur.hex()} != {expected.hex()}"
    f.seek(off)
    f.write(patch)
PY

if [ -f "$REPO_ROOT/tools/patch_r580_vfio_bar1_fault.py" ]; then
  python3 "$REPO_ROOT/tools/patch_r580_vfio_bar1_fault.py" "${DKMS_SRC}/nvidia-vgpu-vfio/nvidia-vgpu-vfio.c"
fi

cat >"${DKMS_SRC}/dkms.conf" <<EOF
PACKAGE_NAME="${PKG_NAME}"
PACKAGE_VERSION="${PKG_VER}"
AUTOINSTALL="yes"
# Quote 'make' so DKMS does not inject KERNELRELEASE= and prematurely trigger Kbuild.
MAKE[0]="'make' -j\$(nproc) KERNEL_UNAME=\${kernelver} SYSSRC=\${kernel_source_dir} modules"
CLEAN="'make' KERNEL_UNAME=\${kernelver} SYSSRC=\${kernel_source_dir} clean"
BUILT_MODULE_NAME[0]="nvidia"
BUILT_MODULE_LOCATION[0]="./"
DEST_MODULE_LOCATION[0]="/updates/dkms"
BUILT_MODULE_NAME[1]="nvidia-vgpu-vfio"
BUILT_MODULE_LOCATION[1]="./"
DEST_MODULE_LOCATION[1]="/updates/dkms"
EOF

# Remove unmanaged duplicates under extra/ before and after DKMS install so updates/dkms/ wins
rm -f "/lib/modules/${KVER}/extra/nvidia.ko"* "/lib/modules/${KVER}/extra/nvidia-vgpu-vfio.ko"*
dkms add -m "$PKG_NAME" -v "$PKG_VER"
dkms build -m "$PKG_NAME" -v "$PKG_VER" -k "$KVER"
dkms install --force -m "$PKG_NAME" -v "$PKG_VER" -k "$KVER"
depmod -a "$KVER"

# 4. Install userspace runtime in /opt/nvidia-vgpu-580 (open daemons + libnvidia-vgpu.so)
mkdir -p "${OPT_DIR}/lib" /usr/share/nvidia/vgpu /usr/share/nvidia/vgx
install -m 0755 "$OPEN_VGPUD" "${OPT_DIR}/nvidia-vgpud"
install -m 0755 "$OPEN_XID_LOGD" "${OPT_DIR}/nvidia-xid-logd"
install -m 0755 "$OPEN_VGPU_MGR" "${OPT_DIR}/nvidia-vgpu-mgr"
install -m 0755 "$OPEN_VGXCFG" "${OPT_DIR}/lib/libnvidia-vgxcfg.so.${PKG_VER}"
ln -sf "libnvidia-vgxcfg.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-vgxcfg.so.1"
ln -sf "libnvidia-vgxcfg.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-vgxcfg.so"
if [ -f "$REPO_ROOT/open-nvml-smi/open-nvidia-smi" ] && [ -f "$REPO_ROOT/open-nvml-smi/libopen-nvidia-ml.so" ]; then
  install -m 0755 "$REPO_ROOT/open-nvml-smi/open-nvidia-smi" "${OPT_DIR}/nvidia-smi"
  install -m 0755 "$REPO_ROOT/open-nvml-smi/libopen-nvidia-ml.so" "${OPT_DIR}/lib/libnvidia-ml.so.${PKG_VER}"
  ln -sf "libnvidia-ml.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-ml.so.1"
  ln -sf "libnvidia-ml.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-ml.so"
fi
if [ "$WITH_EXPERIMENTAL" -eq 1 ]; then
  if [ -f "$REPO_ROOT/experimental/open-vgpu-plugin/libopen-nvidia-vgpu.so" ]; then
    install -m 0755 "$REPO_ROOT/experimental/open-vgpu-plugin/libopen-nvidia-vgpu.so" "${OPT_DIR}/lib/libopen-nvidia-vgpu.so"
    if command -v readelf >/dev/null 2>&1 && readelf -d "${OPT_DIR}/lib/libopen-nvidia-vgpu.so" 2>/dev/null | grep -q "SONAME.*\[libnvidia-vgpu\.so\]"; then
      if command -v patchelf >/dev/null 2>&1; then
        patchelf --set-soname libopen-nvidia-vgpu.so "${OPT_DIR}/lib/libopen-nvidia-vgpu.so"
      fi
    fi
  fi
  if [ -f "$REPO_ROOT/experimental/open-host-rm/libopen-host-rm-gp104.so" ]; then
    install -m 0755 "$REPO_ROOT/experimental/open-host-rm/libopen-host-rm-gp104.so" "${OPT_DIR}/lib/libopen-host-rm-gp104.so"
  fi
fi

# Install R580 vmiop plugin from .run (fallback nvidia-smi/libnvidia-ml if open builds absent)
if [ ! -f "${OPT_DIR}/nvidia-smi" ]; then
  install -m 0755 "$TMP_EXTRACT/pkg/nvidia-smi" "${OPT_DIR}/nvidia-smi"
fi
install -m 0755 "$TMP_EXTRACT/pkg/libnvidia-vgpu.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-vgpu.so.${PKG_VER}"
ln -sf "libnvidia-vgpu.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-vgpu.so.1"
ln -sf "libnvidia-vgpu.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-vgpu.so"
if [ ! -f "${OPT_DIR}/lib/libnvidia-ml.so.${PKG_VER}" ]; then
  install -m 0755 "$TMP_EXTRACT/pkg/libnvidia-ml.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-ml.so.${PKG_VER}"
  ln -sf "libnvidia-ml.so.${PKG_VER}" "${OPT_DIR}/lib/libnvidia-ml.so.1"
fi

if [ -f "$TMP_EXTRACT/pkg/vgpuConfig.xml" ] && [ ! -f /usr/share/nvidia/vgpu/vgpuConfig.xml ]; then
  install -m 0644 "$TMP_EXTRACT/pkg/vgpuConfig.xml" /usr/share/nvidia/vgpu/vgpuConfig.xml
fi
if [ -f /usr/share/nvidia/vgpu/vgpuConfig.xml ] && [ -f "$REPO_ROOT/tools/patch_r580_vgpu_config_xml.py" ]; then
  python3 "$REPO_ROOT/tools/patch_r580_vgpu_config_xml.py" --xml /usr/share/nvidia/vgpu/vgpuConfig.xml
fi
if [ -f "$TMP_EXTRACT/pkg/nvVgxConfig.xml" ]; then
  install -m 0644 "$TMP_EXTRACT/pkg/nvVgxConfig.xml" /usr/share/nvidia/vgx/nvVgxConfig.xml
fi

ln -sf "${OPT_DIR}/nvidia-smi" /usr/bin/nvidia-smi
ln -sf "${OPT_DIR}/nvidia-vgpud" /usr/bin/nvidia-vgpud
ln -sf "${OPT_DIR}/nvidia-vgpu-mgr" /usr/bin/nvidia-vgpu-mgr
ln -sf "${OPT_DIR}/lib/libnvidia-ml.so.${PKG_VER}" /usr/lib/x86_64-linux-gnu/libnvidia-ml.so.1
printf '%s\n' "${OPT_DIR}/lib" > /etc/ld.so.conf.d/nvidia-vgpu-580.conf
ldconfig
if [ "$(readlink "${OPT_DIR}/lib/libnvidia-vgpu.so" || true)" != "libnvidia-vgpu.so.${PKG_VER}" ]; then
  echo "ERROR: ldconfig clobbered ${OPT_DIR}/lib/libnvidia-vgpu.so (expected libnvidia-vgpu.so.${PKG_VER}, got '$(readlink "${OPT_DIR}/lib/libnvidia-vgpu.so" || true)'). Check DT_SONAME of libopen-nvidia-vgpu.so." >&2
  exit 1
fi

# 5. Clean kernel modprobe/autoload config (remove stale bare-metal R580 configs)
rm -f /etc/modules-load.d/nvidia-p4.conf
cat > /etc/modprobe.d/blacklist-nouveau.conf <<'EOF'
# Tesla P4 KVM vGPU host: keep nouveau unbound so DKMS nvidia + nvidia-vgpu-vfio own 10de:1bb3.
blacklist nouveau
blacklist lbm-nouveau
options nouveau modeset=0
alias nouveau off
alias lbm-nouveau off
EOF

cat > /etc/modules-load.d/nvidia-vgpu.conf <<'EOF'
nvidia
nvidia-vgpu-vfio
vfio-pci
mdev
EOF

# 6. Install DKMS/symlink APT hook, boot guard, and systemd units
cat > /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh <<EOF
#!/usr/bin/env bash
set -euo pipefail

PKG_NAME="${PKG_NAME}"
PKG_VER="${PKG_VER}"
OPT_DIR="${OPT_DIR}"
MODE="\${1:---apt-hook}"
EOF
cat >> /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh <<'EOF'

log_msg() {
  echo "[nvidia-vgpu-dkms-ensure] $*" >&2
  command -v logger >/dev/null 2>&1 && logger -t nvidia-vgpu-dkms-ensure "$*" || true
}

fix_plugin_symlink() {
  local open_so="${OPT_DIR}/lib/libopen-nvidia-vgpu.so"
  local vendor_so="${OPT_DIR}/lib/libnvidia-vgpu.so.${PKG_VER}"
  local link_so="${OPT_DIR}/lib/libnvidia-vgpu.so"
  local link_so1="${OPT_DIR}/lib/libnvidia-vgpu.so.1"
  local need_ldconfig=0

  if [ -f "$open_so" ] && command -v readelf >/dev/null 2>&1; then
    if readelf -d "$open_so" 2>/dev/null | grep -q "SONAME.*\[libnvidia-vgpu\.so\]"; then
      if command -v patchelf >/dev/null 2>&1; then
        log_msg "Patching duplicate SONAME on ${open_so} -> libopen-nvidia-vgpu.so"
        patchelf --set-soname libopen-nvidia-vgpu.so "$open_so"
        need_ldconfig=1
      else
        log_msg "WARNING: ${open_so} has SONAME libnvidia-vgpu.so and patchelf is missing"
      fi
    fi
  fi

  if [ -f "$vendor_so" ]; then
    local cur_so="" cur_so1=""
    [ -L "$link_so" ] && cur_so="$(readlink "$link_so" || true)"
    [ -L "$link_so1" ] && cur_so1="$(readlink "$link_so1" || true)"
    if [ "$cur_so" != "libnvidia-vgpu.so.${PKG_VER}" ] || [ "$cur_so1" != "libnvidia-vgpu.so.${PKG_VER}" ]; then
      log_msg "Restoring ${link_so}{,.1} -> libnvidia-vgpu.so.${PKG_VER}"
      ln -sf "libnvidia-vgpu.so.${PKG_VER}" "$link_so"
      ln -sf "libnvidia-vgpu.so.${PKG_VER}" "$link_so1"
      need_ldconfig=1
    fi
  fi

  if [ "$need_ldconfig" -eq 1 ]; then
    ldconfig
  fi
}

has_vgpu_modules() {
  local kver="$1"
  modinfo -k "$kver" -n nvidia >/dev/null 2>&1 && \
    modinfo -k "$kver" -n nvidia_vgpu_vfio >/dev/null 2>&1
}

ensure_kver() {
  local kver="$1"
  if [ ! -d "/lib/modules/${kver}/build" ] || [ ! -f "/lib/modules/${kver}/modules.dep" ]; then
    return 0
  fi
  if has_vgpu_modules "$kver"; then
    return 0
  fi
  log_msg "Building/installing ${PKG_NAME}/${PKG_VER} for kernel ${kver}"
  dkms autoinstall -k "$kver" || \
    dkms install --force -m "$PKG_NAME" -v "$PKG_VER" -k "$kver"
  depmod -a "$kver"
}

case "$MODE" in
  --apt-hook)
    fix_plugin_symlink
    if [ -d /lib/modules ]; then
      for d in /lib/modules/*; do
        [ -d "$d" ] || continue
        kver="$(basename "$d")"
        if [ ! -d "/lib/modules/${kver}/build" ] || [ ! -f "/lib/modules/${kver}/modules.dep" ]; then
          if [ -d "/lib/modules/${kver}/kernel" ] && ! has_vgpu_modules "$kver"; then
            log_msg "WARNING: Skipping ${kver} (missing /lib/modules/${kver}/build or modules.dep)"
          fi
          continue
        fi
        ensure_kver "$kver"
      done
    fi
    ;;
  --boot)
    fix_plugin_symlink
    KVER="$(uname -r)"
    if ! has_vgpu_modules "$KVER"; then
      if [ -d "/lib/modules/${KVER}/build" ]; then
        ensure_kver "$KVER"
      else
        log_msg "ERROR: Missing kernel headers for ${KVER}; install matching headers package"
        exit 1
      fi
    fi
    if ! lsmod | grep -q '^nvidia '; then
      modprobe nvidia || true
    fi
    if ! lsmod | grep -q '^nvidia_vgpu_vfio '; then
      modprobe nvidia_vgpu_vfio || true
    fi
    ;;
  *)
    echo "Usage: $0 [--apt-hook|--boot]" >&2
    exit 2
    ;;
esac
EOF
chmod 0755 /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh

cat > /etc/apt/apt.conf.d/99-nvidia-vgpu-dkms <<'EOF'
DPkg::Post-Invoke { "if [ -x /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh ]; then /usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --apt-hook; fi"; };
EOF

cat > /etc/systemd/system/nvidia-vgpu-dkms-ensure.service <<'EOF'
[Unit]
Description=Ensure NVIDIA vGPU DKMS Modules & Plugin Symlink Before vGPU Daemons
After=local-fs.target systemd-modules-load.service
Before=nvidia-vgpud.service nvidia-xid-logd.service nvidia-vgpu-mgr.service

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --boot

[Install]
WantedBy=multi-user.target
EOF

cat > /etc/systemd/system/nvidia-vgpud.service <<EOF
[Unit]
Description=Open-Source NVIDIA vGPU Registration Daemon (${PKG_VER} DKMS)
After=systemd-modules-load.service nvidia-vgpu-dkms-ensure.service
Wants=systemd-modules-load.service nvidia-vgpu-dkms-ensure.service

[Service]
Type=oneshot
RemainAfterExit=yes
Environment=NV_VGPU_CFG_FILE=/usr/share/nvidia/vgpu/vgpuConfig.xml
ExecStartPre=/bin/sh -c 'test -c /dev/nvidiactl || mknod -m 666 /dev/nvidiactl c 195 255; for i in 0 1 2 3; do test -c "/dev/nvidia\$i" || mknod -m 666 "/dev/nvidia\$i" c 195 "\$i"; done'
ExecStart=${OPT_DIR}/nvidia-vgpud
ExecStartPost=/sbin/modprobe nvidia_vgpu_vfio

[Install]
WantedBy=multi-user.target
EOF

cat > /etc/systemd/system/nvidia-vgpu-mgr.service <<EOF
[Unit]
Description=Open-Source NVIDIA vGPU Manager Daemon (${PKG_VER})
After=nvidia-vgpud.service
Requires=nvidia-vgpud.service

[Service]
Type=forking
Environment=LD_LIBRARY_PATH=${OPT_DIR}/lib
# Uses ${OPT_DIR}/lib/libnvidia-vgpu.so -> libnvidia-vgpu.so.${PKG_VER} by default.
# Optional VRPC hybrid tracing: add OPEN_VGPU_PLUGIN_LIB=libopen-nvidia-vgpu.so and OPEN_VGPU_VENDOR_LIB=${OPT_DIR}/lib/libnvidia-vgpu.so.${PKG_VER}.
ExecStart=${OPT_DIR}/nvidia-vgpu-mgr
ExecStopPost=/bin/rm -rf /var/run/nvidia-vgpu-mgr

[Install]
WantedBy=multi-user.target
EOF

cat > /etc/systemd/system/nvidia-xid-logd.service <<EOF
[Unit]
Description=Open-Source NVIDIA XID Logger Daemon (${PKG_VER})
After=systemd-modules-load.service nvidia-vgpu-dkms-ensure.service
Wants=nvidia-vgpu-dkms-ensure.service

[Service]
Type=forking
RuntimeDirectory=nvidia-xid-logd
Environment=LD_LIBRARY_PATH=${OPT_DIR}/lib
ExecStart=${OPT_DIR}/nvidia-xid-logd

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable nvidia-vgpu-dkms-ensure.service nvidia-vgpud.service nvidia-vgpu-mgr.service nvidia-xid-logd.service
echo "=== Installed ${PKG_NAME}/${PKG_VER} DKMS + open host daemons cleanly ==="
