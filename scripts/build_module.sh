#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
VERSION=${VERSION:-v2.0.0}
STOCK_FW=${STOCK_FW:-}
PATCHED_FW=${PATCHED_FW:-}
MONITOR_FW=${MONITOR_FW:-}

if [ -z "$STOCK_FW" ] || [ -z "$PATCHED_FW" ] || [ -z "$MONITOR_FW" ]; then
    cat >&2 <<'EOF'
Usage:
  STOCK_FW=/path/to/stock/fw_bcmdhd.bin \
  PATCHED_FW=/path/to/fw_bcmdhd.daily.bin \
  MONITOR_FW=/path/to/fw_bcmdhd.mon.bin \
  [ANDROID_NDK_HOME=/path/to/android-ndk] \
  ./scripts/build_module.sh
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

echo "[1/4] Building native ARM64 nexinject CLI..."
make -C "$ROOT_DIR/cli" clean all
mv "$ROOT_DIR/cli/nexinject" "$BUILD_DIR/nexinject"
chmod 755 "$BUILD_DIR/nexinject"

echo "[2/4] Generating NXP1 diff patches (stock -> daily image, daily -> monitor image)..."
python3 "$ROOT_DIR/scripts/make_nxp.py" "$STOCK_FW" "$PATCHED_FW" "$BUILD_DIR/fw_bcmdhd.nxp"
python3 "$ROOT_DIR/scripts/make_nxp.py" "$PATCHED_FW" "$MONITOR_FW" "$BUILD_DIR/fw_bcmdhd_mon.nxp"

STOCK_SHA=$(sha256sum "$STOCK_FW" | awk '{print $1}')
PATCHED_SHA=$(sha256sum "$PATCHED_FW" | awk '{print $1}')
MONITOR_SHA=$(sha256sum "$MONITOR_FW" | awk '{print $1}')
strings -n 20 "$PATCHED_FW" | grep -q 'nexmon.org: .*[0-9])$' || { echo "error: daily image carries the monitor cap" >&2; exit 1; }
strings -n 20 "$MONITOR_FW" | grep -q 'nexmon.org: .* monitor)$' || { echo "error: monitor image lacks the monitor cap tag" >&2; exit 1; }

echo "[3/4] Staging universal Root module..."
cp -R "$ROOT_DIR/module/." "$STAGE_DIR/"
mkdir -p "$STAGE_DIR/bin" "$STAGE_DIR/fw"
cp "$BUILD_DIR/nexinject" "$STAGE_DIR/bin/nexinject"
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

echo "[4/4] Packing $OUT_ZIP..."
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
