#!/system/bin/sh
# Sourced by KernelSU / APatch / Magisk module installers.
# Synthesizes the patched BCM4389 20.101.91 firmware directly on-device from the
# device's own stock /vendor/firmware/fw_bcmdhd.bin + the bundled NXP1 diff patch.

INFO=/sys/module/bcmdhd4389/parameters/info_string
TARGET=/vendor/firmware/fw_bcmdhd.bin
FW_ENV="$MODPATH/fw/fw.env"
NXP_FILE="$MODPATH/fw/fw_bcmdhd.nxp"
NXP_MON="$MODPATH/fw/fw_bcmdhd_mon.nxp"
OUT_FW="$MODPATH/fw/fw_bcmdhd.bin"
OUT_MON="$MODPATH/fw/fw_bcmdhd_mon.bin"
MONITOR_SHA=${MONITOR_SHA:-}
NEXINJECT="$MODPATH/bin/nexinject"

[ -f "$FW_ENV" ] || abort "! Missing $FW_ENV in module archive."
. "$FW_ENV"

[ -d /sys/module/bcmdhd4389 ] || abort "! bcmdhd4389 driver not detected (Pixel 7 Pro BCM4389 only)."
if grep -q 'Firmware:' "$INFO" 2>/dev/null; then
  if ! grep -q 'Chip: 4389' "$INFO" 2>/dev/null || ! grep -q 'version 20\.101\.91 ' "$INFO" 2>/dev/null; then
    abort "! This module supports Pixel 7 Pro (BCM4389) with firmware 20.101.91 only."
  fi
else
  ui_print "- Note: Wi-Fi has not loaded yet since boot; verifying via exact firmware SHA-256."
fi

set_perm "$NEXINJECT" 0 0 0755
set_perm "$MODPATH/bin/nexmode" 0 0 0755
set_perm "$MODPATH/post-fs-data.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
# nexmon_montx.ko (native radiotap0 TX) must match the running kernel: Android kernels reject a
# module with a different vermagic/CRC set and force-load is unavailable.
[ -f "$MODPATH/lib/nexmon_montx.ko" ] || abort "! Missing lib/nexmon_montx.ko (nexmon_montx companion module)."
set_perm "$MODPATH/lib/nexmon_montx.ko" 0 0 0644
set_perm "$MODPATH/lib/nexmon_montx.meta" 0 0 0644
MONTX_TARGET=$(sed -n 's/^MONTX_UNAME=//p' "$MODPATH/lib/nexmon_montx.meta" 2>/dev/null | tr -d '"' | head -1)
if [ -n "$MONTX_TARGET" ] && [ "$MONTX_TARGET" != "$(uname -r)" ]; then
  ui_print "! WARNING: nexmon_montx.ko was built for kernel $MONTX_TARGET but this device runs $(uname -r)."
  ui_print "! Native radiotap0 TX will be unavailable (nexmode skips insmod); monitor RX capture still works."
fi
ui_print "- nexmon_montx.ko target kernel: ${MONTX_TARGET:-unknown} (running: $(uname -r))"

[ -x "$NEXINJECT" ] || abort "! $NEXINJECT is not executable."
[ -f "$NXP_FILE" ] || abort "! Missing $NXP_FILE."

CUR_SHA=$(sha256sum "$TARGET" 2>/dev/null | cut -c1-64)
ui_print "- Checking $TARGET (sha256: ${CUR_SHA:-missing})"

if [ -n "$MONITOR_SHA" ] && [ "$CUR_SHA" = "$MONITOR_SHA" ]; then
  ui_print "- Monitor image is bind-mounted; revealing the stock firmware first..."
  umount "$TARGET" || abort "! Failed to unmount the monitor firmware from $TARGET."
  CUR_SHA=$(sha256sum "$TARGET" 2>/dev/null | cut -c1-64)
  [ "$CUR_SHA" = "$STOCK_SHA" ] || abort "! Revealed $TARGET sha256 ($CUR_SHA) != expected stock ($STOCK_SHA)."
  ui_print "- Patching stock firmware on-device with fw_bcmdhd.nxp..."
  "$NEXINJECT" fwpatch "$TARGET" "$NXP_FILE" "$OUT_FW" || abort "! On-device fwpatch failed."
elif [ "$CUR_SHA" = "$STOCK_SHA" ]; then
  ui_print "- Patching stock firmware on-device with fw_bcmdhd.nxp..."
  "$NEXINJECT" fwpatch "$TARGET" "$NXP_FILE" "$OUT_FW" || abort "! On-device fwpatch failed."
elif [ "$CUR_SHA" = "$PATCHED_SHA" ]; then
  ui_print "- Reusing active patched firmware image (sha256 matches $PATCHED_SHA)..."
  cp "$TARGET" "$OUT_FW" || abort "! Failed to copy active firmware."
  GOT_SHA=$("$NEXINJECT" sha256 "$OUT_FW" | awk '{print $1}')
  [ "$GOT_SHA" = "$PATCHED_SHA" ] || abort "! Copied firmware SHA-256 mismatch ($GOT_SHA)."
elif grep -qF " $TARGET " /proc/mounts 2>/dev/null; then
  ui_print "- Previous patched firmware bind mount detected; revealing stock firmware..."
  umount "$TARGET" || abort "! Failed to unmount previous module firmware from $TARGET."
  REVEALED_SHA=$(sha256sum "$TARGET" 2>/dev/null | cut -c1-64)
  [ "$REVEALED_SHA" = "$STOCK_SHA" ] || abort "! Revealed $TARGET sha256 ($REVEALED_SHA) != expected stock ($STOCK_SHA)."
  ui_print "- Patching stock firmware on-device with fw_bcmdhd.nxp..."
  "$NEXINJECT" fwpatch "$TARGET" "$NXP_FILE" "$OUT_FW" || abort "! On-device fwpatch failed."
else
  abort "! Unsupported $TARGET (sha256: $CUR_SHA). Expected stock 20.101.91 ($STOCK_SHA)."
fi

set_perm "$OUT_FW" 0 0 0644 u:object_r:vendor_fw_file:s0

# Second image: the daily image plus the "monitor " capability, used by `nexmode on` only.
[ -n "$MONITOR_SHA" ] && [ -f "$NXP_MON" ] || abort "! Monitor capability patch missing (fw_bcmdhd_mon.nxp)."
ui_print "- Deriving the monitor-capable image from the daily image (fw_bcmdhd_mon.nxp)..."
"$NEXINJECT" fwpatch "$OUT_FW" "$NXP_MON" "$OUT_MON" || abort "! On-device fwpatch of the monitor image failed."
GOT_MON=$("$NEXINJECT" sha256 "$OUT_MON" | awk '{print $1}')
[ "$GOT_MON" = "$MONITOR_SHA" ] || abort "! Monitor image SHA-256 mismatch ($GOT_MON != $MONITOR_SHA)."
set_perm "$OUT_MON" 0 0 0644 u:object_r:vendor_fw_file:s0

for BIN_DIR in /data/adb/ksu/bin /data/adb/ap/bin; do
  BASE_DIR=${BIN_DIR%/bin}
  if [ -d "$BASE_DIR" ]; then
    mkdir -p "$BIN_DIR"
    ln -sfn "$MODPATH/bin/nexmode" "$BIN_DIR/nexmode"
    ln -sfn "$MODPATH/bin/nexinject" "$BIN_DIR/nexinject"
  fi
done

ui_print "- Verified patched firmware sha256: $PATCHED_SHA"
ui_print "- Native CLI (nexmode / nexinject) + WebUI ready; nexmode on = monitor image (RX capture + native radiotap0 TX)."
ui_print "- Reboot to load the patched firmware cleanly."
