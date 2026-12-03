#!/system/bin/sh
TARGET=/vendor/firmware/fw_bcmdhd.bin
umount "$TARGET" 2>/dev/null
rm -f /data/adb/ksu/bin/nexmode /data/adb/ksu/bin/nexinject \
      /data/adb/ap/bin/nexmode /data/adb/ap/bin/nexinject \
      /data/local/tmp/nexmon-bcm4389-boot.log
echo "nexmon-bcm4389: module removed, $TARGET unmounted if active" > /dev/kmsg 2>/dev/null
exit 0
