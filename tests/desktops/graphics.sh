#!/bin/bash
# Gives a machine without a graphics card a device to draw on. KWin does not start without one.
# The vgem module is part of Linux, but not of the kernel of GitHub's machines.
set -euo pipefail
if ! modprobe vgem 2> /dev/null; then
    release=$(uname -r)
    folder=$(mktemp -d)
    for name in vgem_drv.c vgem_drv.h vgem_fence.c; do
        curl -fsSL --retry 3 -o "$folder/$name" \
            "https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/plain/drivers/gpu/drm/vgem/$name?h=v${release%.*}"
    done
    printf 'obj-m := vgem.o\nvgem-y := vgem_drv.o vgem_fence.o\n' > "$folder/Kbuild"
    make -C "/lib/modules/$release/build" M="$folder" modules
    modprobe drm_shmem_helper
    insmod "$folder/vgem.ko"
fi
udevadm settle
chmod a+rw /dev/dri/*
ls -l /dev/dri
