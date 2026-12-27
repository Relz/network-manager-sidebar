# The "packages" build context contains the exact artifact to test and publish.
# Install it in a clean image before adding any VM or test dependencies.
ARG DISTRO=ubuntu
FROM ubuntu:26.04 AS install-ubuntu
RUN --mount=from=packages,target=/packages apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends /packages/*.deb

FROM debian:trixie-slim AS install-debian
RUN --mount=from=packages,target=/packages apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends /packages/*.deb

FROM fedora:44 AS install-fedora
RUN --mount=from=packages,target=/packages \
    dnf -y --disable-repo=fedora-cisco-openh264 --setopt=install_weak_deps=False install /packages/*.rpm

FROM almalinux:10 AS install-almalinux
# EL10 needs an external gtk4-layer-shell package. Supply that prerequisite
# explicitly and let DNF resolve the rest from the standard repositories.
ADD --checksum=sha256:9dd6c2bfc53b9dd1a7a03c9c18f381dcbd350a0abd692a9cae7377d658f852a1 \
    https://mirrors.kernel.org/fedora/releases/44/Everything/x86_64/os/Packages/g/gtk4-layer-shell-1.3.0-1.fc44.x86_64.rpm /gtk4-layer-shell.rpm
RUN --mount=from=packages,target=/packages \
    dnf -y --setopt=install_weak_deps=False install /gtk4-layer-shell.rpm /packages/*.rpm

FROM archlinux:base AS install-arch
RUN --mount=from=packages,target=/packages pacman -Syu --noconfirm && \
    pacman -U --noconfirm /packages/*.pkg.tar.zst

FROM alpine:3.23 AS install-alpine
RUN --mount=from=packages,target=/packages apk add --no-cache --allow-untrusted /packages/*.apk

FROM install-${DISTRO} AS smoke
COPY tests/integration/smoke.sh /smoke.sh
RUN sh /smoke.sh

FROM smoke AS guest-ubuntu
RUN DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    systemd-resolved udev kmod iproute2 nftables iptables procps \
    ca-certificates python3-venv && rm -rf /var/lib/apt/lists/*

FROM smoke AS guest-fedora
RUN dnf -y --disable-repo=fedora-cisco-openh264 --setopt=install_weak_deps=False install \
    systemd-resolved dbus-tools kmod iproute nftables iptables-nft procps-ng python3-pip && dnf clean all

FROM smoke AS guest-arch
RUN pacman -S --noconfirm --needed iproute2 nftables iptables procps-ng python

# Keep the test tools at the same upstream versions as the NixOS guest.
FROM alpine:3.23 AS tools
RUN apk add --no-cache build-base linux-headers go
RUN CGO_ENABLED=0 GOBIN=/tools go install github.com/amnezia-vpn/amneziawg-go/v3@v3.1.20260828
ADD --checksum=sha256:dbd8ce0748d835d18f30bb76720246b7bfc80bd09cd17c379b1c59f683a18493 \
    https://codeload.github.com/amnezia-vpn/amneziawg-tools/tar.gz/refs/tags/v3.1.20260812 /tools.tar.gz
WORKDIR /src
RUN tar xzf /tools.tar.gz --strip-components=1 && make -C src LDFLAGS=-static && \
    install -m755 src/wg /tools/awg && install -m755 src/wg-quick/linux.bash /tools/awg-quick

# Only the kernel and virtual hardware are shared. Each guest boots its own
# systemd, system bus, polkit, NetworkManager and resolver without a network NIC.
FROM alpine:3.23 AS hypervisor
RUN apk add --no-cache linux-virt mkinitfs e2fsprogs qemu-system-x86_64
# Ubuntu's kmod cannot load gzip-compressed modules. Keep the initramfs as
# built and supply uncompressed modules for tun and the firewall backends.
RUN find /lib/modules -name '*.ko.gz' -exec gunzip {} + && \
    depmod "$(basename /lib/modules/*-virt)"

FROM guest-${DISTRO} AS guest
WORKDIR /suite
COPY tests/integration/requirements.txt ./
RUN python3 -m venv /venv && /venv/bin/python -m pip install --no-cache-dir -r requirements.txt
COPY --from=tools /tools/ /usr/bin/
COPY --from=hypervisor /lib/modules/ /usr/lib/modules/
COPY tests/integration/pytest.ini tests/integration/*.py ./
COPY tests/integration/integration.service /etc/systemd/system/

FROM hypervisor AS vm
COPY --from=guest / /rootfs/
COPY tests/integration/boot.sh /boot.sh
CMD ["sh", "/boot.sh"]
