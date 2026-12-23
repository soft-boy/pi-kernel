#!/bin/sh
# Run on the Mac: builds the kernel inside the Multipass VM "remarkable-wolverine" (which has a
# native ARM64 gcc) and copies kernel8.img back next to this script.
set -e
cd "$(dirname "$0")"
VM=${VM:-remarkable-wolverine}

COPYFILE_DISABLE=1 tar cf - --no-xattrs --exclude build --exclude kernel8.img --exclude sdcard . |
    multipass exec "$VM" -- sh -c 'mkdir -p ~/pi-kernel && tar xmf - -C ~/pi-kernel'
multipass exec "$VM" -- make -C /home/ubuntu/pi-kernel "$@"
multipass exec "$VM" -- cat /home/ubuntu/pi-kernel/kernel8.img > kernel8.img
ls -l kernel8.img
