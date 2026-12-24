#!/bin/bash
# Gives a machine without a graphics card a device to draw on. KWin does not start without one.
# Linux has one in its vgem module, which moved to a bus in 6.15 that the libraries of Debian 13 do not
# know. This is the module from before.
set -euo pipefail
release=$(uname -r)
folder=$(mktemp -d)
for file in vgem_drv.c@v6.14 vgem_drv.h@v6.14 "vgem_fence.c@v${release%.*}"; do
    curl -fsSL --retry 3 -o "$folder/${file%@*}" \
        "https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/plain/drivers/gpu/drm/vgem/${file%@*}?h=${file#*@}"
done
printf 'obj-m := vgem.o\nvgem-y := vgem_drv.o vgem_fence.o\n' > "$folder/Kbuild"
make -C "/lib/modules/$release/build" M="$folder" modules
modprobe drm_shmem_helper
insmod "$folder/vgem.ko"
udevadm settle
chmod a+rw /dev/dri/*
ls -l /dev/dri /sys/bus/platform/devices/vgem
