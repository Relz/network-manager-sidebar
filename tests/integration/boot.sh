#!/bin/sh
set -eu

# Build a fresh disk without loop devices or host filesystem mounts.
test -f /rootfs/etc/systemd/system/integration.service
cd "$(mktemp -d)"
mkfs.ext4 -q -F -d /rootfs guest.img 3G
timeout 300 qemu-system-x86_64 \
    -accel kvm -cpu host -smp 2 -m 1536 -no-reboot -nic none \
    -display none -serial stdio -serial file:result \
    -kernel /boot/vmlinuz-virt -initrd /boot/initramfs-virt \
    -drive file=guest.img,format=raw,if=virtio \
    -append 'root=/dev/vda rootfstype=ext4 rootflags=rw console=ttyS0 quiet panic=1 init=/usr/lib/systemd/systemd systemd.firstboot=no systemd.unit=integration.service'

# Poweroff alone says nothing about the result. The guest's ExecStartPost
# writes to a dedicated serial port only after pytest exits successfully.
if [ "$(tr -d '\r\n' < result)" != passed ]; then
    echo "The guest shut down without a successful system test result." >&2
    exit 1
fi
