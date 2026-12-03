#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
VERSION=${VERSION:-v2.0.0}
STOCK_FW=${STOCK_FW:-}
PATCHED_FW=${PATCHED_FW:-}
MONITOR_FW=${MONITOR_FW:-}
# nexmon_montx.ko: a prebuilt module (already --strip-debug'd) or an auto-build against a
# prepared kernel tree (KERNEL_SRC + KERNEL_OUT + LLVM_DIR). MONTX_UNAME is the `uname -r`
# the module was built for; nexmode refuses to insmod on another kernel unless forced.
MONTX_KO=${MONTX_KO:-}
MONTX_UNAME=${MONTX_UNAME:-}
KERNEL_SRC=${KERNEL_SRC:-}
KERNEL_OUT=${KERNEL_OUT:-}
LLVM_DIR=${LLVM_DIR:-}

if [ -z "$STOCK_FW" ] || [ -z "$PATCHED_FW" ] || [ -z "$MONITOR_FW" ]; then
    cat >&2 <<'EOF'
Usage:
  STOCK_FW=/path/to/stock/fw_bcmdhd.bin \
  PATCHED_FW=/path/to/fw_bcmdhd.daily.bin \
  MONITOR_FW=/path/to/fw_bcmdhd.mon.bin \
  MONTX_KO=/path/to/nexmon_montx.ko MONTX_UNAME="$(uname -r of the phone)" \
  [ANDROID_NDK_HOME=/path/to/android-ndk] \
  ./scripts/build_module.sh

  Instead of MONTX_KO, pass KERNEL_SRC= KERNEL_OUT= LLVM_DIR= to build nexmon_montx.ko
  from kernel-module/ against the kernel tree (ARCH=arm64, LLVM=1).
EOF
    exit 1
fi

BUILD_DIR="$ROOT_DIR/build"
STAGE_DIR="$BUILD_DIR/stage"
DIST_DIR="$ROOT_DIR/dist"
OUT_ZIP="$DIST_DIR/nexmon-bcm4389-${VERSION}.zip"

[ -f "$STOCK_FW" ] || { echo "error: STOCK_FW not found: $STOCK_FW" >&2; exit 1; }
[ -f "$PATCHED_FW" ] || { echo "error: PATCHED_FW not found: $PATCHED_FW" >&2; exit 1; }
[ -f "$MONITOR_FW" ] || { echo "error: MONITOR_FW not found: $MONITOR_FW" >&2; exit 1; }

rm -rf "$STAGE_DIR"
mkdir -p "$BUILD_DIR" "$STAGE_DIR" "$DIST_DIR"

echo "[1/5] Building native ARM64 nexinject CLI..."
make -C "$ROOT_DIR/cli" clean all
mv "$ROOT_DIR/cli/nexinject" "$BUILD_DIR/nexinject"
chmod 755 "$BUILD_DIR/nexinject"

echo "[2/5] Preparing nexmon_montx.ko (native radiotap0 TX companion module)..."
STRIP=${STRIP:-${LLVM_DIR:+$LLVM_DIR/llvm-strip}}; STRIP=${STRIP:-llvm-strip}
READELF=${READELF:-${LLVM_DIR:+$LLVM_DIR/llvm-readelf}}; READELF=${READELF:-llvm-readelf}
if [ -z "$MONTX_KO" ]; then
    if [ -z "$KERNEL_SRC" ] || [ -z "$KERNEL_OUT" ] || [ -z "$LLVM_DIR" ]; then
        echo "error: pass MONTX_KO=<prebuilt nexmon_montx.ko> or KERNEL_SRC/KERNEL_OUT/LLVM_DIR to build it" >&2
        exit 1
    fi
    make -C "$KERNEL_SRC" O="$KERNEL_OUT" M="$ROOT_DIR/kernel-module" ARCH=arm64 LLVM=1 LLVM_IAS=1 modules
    MONTX_KO="$ROOT_DIR/kernel-module/nexmon_montx.ko"
fi
[ -f "$MONTX_KO" ] || { echo "error: MONTX_KO not found: $MONTX_KO" >&2; exit 1; }
[ -n "$MONTX_UNAME" ] || { echo "error: MONTX_UNAME (uname -r of the target kernel) is required" >&2; exit 1; }
cp "$MONTX_KO" "$BUILD_DIR/nexmon_montx.ko"
"$STRIP" --strip-debug "$BUILD_DIR/nexmon_montx.ko"
[ -x "$BUILD_DIR/nexmon_montx.ko" ] || chmod 0644 "$BUILD_DIR/nexmon_montx.ko"
VERMAGIC=$("$READELF" -p .modinfo "$BUILD_DIR/nexmon_montx.ko" | sed -n 's/^.*vermagic=//p' | head -1)
case "$VERMAGIC" in
    *" modversions aarch64") ;;
    *) echo "error: nexmon_montx.ko vermagic '$VERMAGIC' lacks 'modversions aarch64' (built without CONFIG_MODVERSIONS?)" >&2; exit 1 ;;
esac
"$READELF" -S "$BUILD_DIR/nexmon_montx.ko" | grep -q '__versions' || { echo "error: nexmon_montx.ko has no __versions section" >&2; exit 1; }
if "$READELF" --dyn-syms "$BUILD_DIR/nexmon_montx.ko" 2>/dev/null | grep -qE ' (dhd_|wl_|wldev_)' || "$READELF" -s "$BUILD_DIR/nexmon_montx.ko" | grep -qE 'UND .*(dhd_|wldev_)'; then
    echo "error: nexmon_montx.ko imports bcmdhd4389 symbols; it must only use vmlinux symbols" >&2; exit 1
fi
if [ -f "$KERNEL_OUT/Module.symvers" ]; then
    python3 "$ROOT_DIR/scripts/check_modversions.py" "$BUILD_DIR/nexmon_montx.ko" "$KERNEL_OUT/Module.symvers" "$READELF"
fi
printf 'MONTX_UNAME="%s"\nMONTX_VERMAGIC="%s"\n' "$MONTX_UNAME" "$VERMAGIC" > "$BUILD_DIR/nexmon_montx.meta"
echo "nexmon_montx.ko: $(wc -c < "$BUILD_DIR/nexmon_montx.ko") bytes, vermagic '$VERMAGIC', target $MONTX_UNAME"

echo "[3/5] Generating NXP1 diff patches (stock -> daily image, daily -> monitor image)..."
python3 "$ROOT_DIR/scripts/make_nxp.py" "$STOCK_FW" "$PATCHED_FW" "$BUILD_DIR/fw_bcmdhd.nxp"
python3 "$ROOT_DIR/scripts/make_nxp.py" "$PATCHED_FW" "$MONITOR_FW" "$BUILD_DIR/fw_bcmdhd_mon.nxp"

STOCK_SHA=$(sha256sum "$STOCK_FW" | awk '{print $1}')
PATCHED_SHA=$(sha256sum "$PATCHED_FW" | awk '{print $1}')
MONITOR_SHA=$(sha256sum "$MONITOR_FW" | awk '{print $1}')
strings -n 20 "$PATCHED_FW" | grep -q 'nexmon.org: .*[0-9])$' || { echo "error: daily image carries the monitor cap" >&2; exit 1; }
strings -n 20 "$MONITOR_FW" | grep -q 'nexmon.org: .* monitor)$' || { echo "error: monitor image lacks the monitor cap tag" >&2; exit 1; }

echo "[4/5] Staging universal Root module..."
cp -R "$ROOT_DIR/module/." "$STAGE_DIR/"
mkdir -p "$STAGE_DIR/bin" "$STAGE_DIR/fw" "$STAGE_DIR/lib"
cp "$BUILD_DIR/nexinject" "$STAGE_DIR/bin/nexinject"
cp "$BUILD_DIR/nexmon_montx.ko" "$STAGE_DIR/lib/nexmon_montx.ko"
cp "$BUILD_DIR/nexmon_montx.meta" "$STAGE_DIR/lib/nexmon_montx.meta"
cp "$BUILD_DIR/fw_bcmdhd.nxp" "$STAGE_DIR/fw/fw_bcmdhd.nxp"
cp "$BUILD_DIR/fw_bcmdhd_mon.nxp" "$STAGE_DIR/fw/fw_bcmdhd_mon.nxp"
cat > "$STAGE_DIR/fw/fw.env" <<EOF
STOCK_SHA=$STOCK_SHA
PATCHED_SHA=$PATCHED_SHA
MONITOR_SHA=$MONITOR_SHA
EOF

chmod 755 "$STAGE_DIR/bin/nexinject" "$STAGE_DIR/bin/nexmode" \
    "$STAGE_DIR/post-fs-data.sh" "$STAGE_DIR/uninstall.sh" \
    "$STAGE_DIR/customize.sh"
chmod 0644 "$STAGE_DIR/lib/nexmon_montx.ko" "$STAGE_DIR/lib/nexmon_montx.meta"

echo "[5/5] Packing $OUT_ZIP..."
rm -f "$OUT_ZIP"
(cd "$STAGE_DIR" && zip -r -9 -q "$OUT_ZIP" .)

# Sanity assertions: no proprietary firmware binary inside release zip, size < 400 KB
if unzip -Z1 "$OUT_ZIP" 2>/dev/null | grep -q 'fw_bcmdhd\.bin$' || unzip -l "$OUT_ZIP" | grep -q 'fw_bcmdhd\.bin$'; then
    echo "error: proprietary fw_bcmdhd.bin leaked into $OUT_ZIP!" >&2
    exit 1
fi
ZIP_SIZE=$(wc -c < "$OUT_ZIP")
if [ "$ZIP_SIZE" -ge 409600 ]; then
    echo "error: $OUT_ZIP size ($ZIP_SIZE bytes) exceeds 400 KB limit!" >&2
    exit 1
fi

echo "Built $OUT_ZIP ($ZIP_SIZE bytes)"
echo "STOCK_SHA=$STOCK_SHA"
echo "PATCHED_SHA=$PATCHED_SHA"
echo "MONITOR_SHA=$MONITOR_SHA"
