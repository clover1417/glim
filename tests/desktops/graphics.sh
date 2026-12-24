#!/bin/bash
# Gives a machine without a graphics card a device to draw on. KWin does not start without one.
# The vgem module is part of Linux, but not of the kernel of GitHub's machines.
set -euo pipefail
if ! modprobe vgem 2> /dev/null; then
    release=$(uname -r)
    folder=$(mktemp -d)
    # Linux 6.15 moved the device to a bus that the libraries of Debian 13 do not know.
    for file in vgem_drv.c@v6.14 vgem_drv.h@v6.14 "vgem_fence.c@v${release%.*}"; do
        curl -fsSL --retry 3 -o "$folder/${file%@*}" \
            "https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git/plain/drivers/gpu/drm/vgem/${file%@*}?h=${file#*@}"
    done
    printf 'obj-m := vgem.o\nvgem-y := vgem_drv.o vgem_fence.o\n' > "$folder/Kbuild"
    make -C "/lib/modules/$release/build" M="$folder" modules
    modprobe drm_shmem_helper
    insmod "$folder/vgem.ko"
fi
udevadm settle
chmod a+rw /dev/dri/*
ls -l /dev/dri
