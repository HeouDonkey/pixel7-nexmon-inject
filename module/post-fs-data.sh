#!/system/bin/sh
# nexmon-bcm4389 - post-fs-data stage. Runs early in the global mount namespace
# before bcmdhd4389 initializes (~3.75s) and before Android Wi-Fi loads firmware (~7.8s).
# Never modifies /vendor (read-only ext4); stages on /dev tmpfs with vendor_fw_file
# and bind-mounts read-only over /vendor/firmware/fw_bcmdhd.bin after checking the OTA guard.

MODDIR=$(cd "${0%/*}" 2>/dev/null && pwd -P)
[ -n "$MODDIR" ] || MODDIR=/data/adb/modules/nexmon-bcm4389
LOG=/data/local/tmp/nexmon-bcm4389-boot.log
TARGET=/vendor/firmware/fw_bcmdhd.bin
SRC="$MODDIR/fw/fw_bcmdhd.bin"
SRC_MON="$MODDIR/fw/fw_bcmdhd_mon.bin"
FW_ENV="$MODDIR/fw/fw.env"
STAGE_DIR=/dev/.nexmon_fw
STAGE="$STAGE_DIR/fw_bcmdhd.bin"
STOCK_SHA=3a6dbf5a726304f83e154ff1b265a06c77d669506eb5c784fd864f10bdda6533
[ -f "$FW_ENV" ] && . "$FW_ENV"

log() {
  echo "$*" >> "$LOG" 2>/dev/null
  echo "nexmon-bcm4389: $*" > /dev/kmsg 2>/dev/null
}

log "=== post-fs-data $(date '+%Y-%m-%d %H:%M:%S') ==="
log "MODDIR=$MODDIR KSU=${KSU:-} KSU_VER=${KSU_VER:-} APATCH=${APATCH:-} MAGISK_VER=${MAGISK_VER:-}"

chmod 0755 "$MODDIR/bin/nexmode" "$MODDIR/bin/nexinject" 2>/dev/null
for BIN_DIR in /data/adb/ksu/bin /data/adb/ap/bin; do
  BASE_DIR=${BIN_DIR%/bin}
  if [ -d "$BASE_DIR" ]; then
    mkdir -p "$BIN_DIR"
    ln -sfn "$MODDIR/bin/nexmode" "$BIN_DIR/nexmode" && log "symlink $BIN_DIR/nexmode"
    ln -sfn "$MODDIR/bin/nexinject" "$BIN_DIR/nexinject" && log "symlink $BIN_DIR/nexinject"
  fi
done

[ -f "$SRC" ] || { log "ERROR: $SRC missing, nothing mounted"; exit 0; }

SRC_SHA=$(sha256sum "$SRC" | cut -c1-64)
TGT_SHA=$(sha256sum "$TARGET" 2>/dev/null | cut -c1-64)
log "src sha256=$SRC_SHA ($(wc -c < "$SRC") bytes)"
log "target sha256=$TGT_SHA"

if [ "$TGT_SHA" = "$SRC_SHA" ]; then
  log "target already provides the patched image (bind mount present), nothing to do"
  exit 0
fi
if [ "$TGT_SHA" != "$STOCK_SHA" ]; then
  log "OTA GUARD: $TARGET is neither known stock ($STOCK_SHA) nor patched ($SRC_SHA);"
  log "  skipping mount so Wi-Fi stays on the OTA stock image."
  exit 0
fi

rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR" || { log "ERROR: mkdir $STAGE_DIR failed"; exit 0; }
chmod 0755 "$STAGE_DIR"
cp "$SRC" "$STAGE" || { log "ERROR: copy to $STAGE failed"; exit 0; }
if [ -f "$SRC_MON" ] && [ -n "${MONITOR_SHA:-}" ]; then
  cp "$SRC_MON" "$STAGE_DIR/fw_bcmdhd_mon.bin" && log "staged monitor image $(sha256sum "$STAGE_DIR/fw_bcmdhd_mon.bin" | cut -c1-64)"
fi
chown 0:0 "$STAGE"
chmod 0644 "$STAGE"
chcon u:object_r:vendor_fw_file:s0 "$STAGE" || log "WARNING: chcon $STAGE failed"
chown 0:0 "$STAGE_DIR/fw_bcmdhd_mon.bin" 2>/dev/null; chmod 0644 "$STAGE_DIR/fw_bcmdhd_mon.bin" 2>/dev/null
chcon u:object_r:vendor_fw_file:s0 "$STAGE_DIR/fw_bcmdhd_mon.bin" 2>/dev/null
STAGE_SHA=$(sha256sum "$STAGE" | cut -c1-64)
if [ "$STAGE_SHA" != "$SRC_SHA" ]; then
  log "ERROR: staged copy sha256 $STAGE_SHA != $SRC_SHA, nothing mounted"
  rm -rf "$STAGE_DIR"
  exit 0
fi

if mount -o bind "$STAGE" "$TARGET"; then
  mount -o remount,ro,bind "$TARGET"
  log "bind mount: $(grep -F " $TARGET " /proc/mounts)"
  log "target now: $(ls -laZ "$TARGET") sha256=$(sha256sum "$TARGET" | cut -c1-64)"
else
  log "ERROR: mount -o bind $STAGE $TARGET failed"
  rm -rf "$STAGE_DIR"
fi
exit 0
