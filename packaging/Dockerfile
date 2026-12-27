# Build one release artifact against the target distribution's libraries.
ARG PACKAGER=deb
FROM debian:trixie-slim AS build-deb
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential meson ninja-build pkg-config libglib2.0-dev libjson-glib-dev \
    libgtk-4-dev libadwaita-1-dev libnm-dev libpolkit-gobject-1-dev \
    libgraphene-1.0-dev libgtk4-layer-shell-dev

FROM fedora:44 AS build-rpm
RUN dnf -y --disable-repo=fedora-cisco-openh264 --setopt=install_weak_deps=False install \
    gcc meson ninja-build pkgconf-pkg-config glib2-devel json-glib-devel \
    gtk4-devel libadwaita-devel NetworkManager-libnm-devel polkit-devel \
    gtk4-layer-shell-devel

FROM archlinux:base AS build-archlinux
RUN pacman -Syu --noconfirm --needed base-devel meson ninja glib2 json-glib \
    gtk4 libadwaita libnm polkit gtk4-layer-shell

FROM alpine:3.23 AS build-apk
RUN apk add --no-cache build-base linux-headers meson ninja pkgconf glib-dev \
    json-glib-dev gtk4.0-dev libadwaita-dev networkmanager-dev polkit-dev \
    gtk4-layer-shell-dev

FROM build-${PACKAGER} AS build
WORKDIR /src
COPY meson.build meson.options nm-sidebar.css LICENSE ./
COPY src src
COPY data data
COPY tests/functional/meson.build tests/functional/
COPY tests/functional/drivers tests/functional/drivers
ARG PACKAGE_VERSION
RUN if [ -n "$PACKAGE_VERSION" ]; then \
      version=$(meson introspect --projectinfo meson.build | python3 -c 'import json, sys; print(json.load(sys.stdin)["version"])'); \
      test "$version" = "$PACKAGE_VERSION" || { echo "Meson version $version does not match tag v$PACKAGE_VERSION" >&2; exit 1; }; \
    fi
RUN meson setup build --prefix=/usr --libdir=lib --libexecdir=libexec \
      --buildtype=release -Dsystemd=enabled -Ddevelopment-css=false && \
    meson compile -C build && DESTDIR=/package-root meson install -C build

FROM alpine:3.23 AS package
RUN apk add --no-cache nfpm findutils
WORKDIR /src
COPY --from=build /package-root package-root
COPY packaging/files packaging/nfpm.yaml packaging/
COPY README.md LICENSE ./
RUN find package-root/usr ! -type d -printf '%m %P\n' | LC_ALL=C sort > staged-files && \
    diff -u packaging/files staged-files
ARG PACKAGER
ARG PACKAGE_VERSION
ARG PACKAGE_HOMEPAGE=https://github.com/Relz/network-manager-sidebar
RUN mkdir /dist && PACKAGE_VERSION="${PACKAGE_VERSION:-0.0.0}" PACKAGE_RELEASE=1 PACKAGE_ARCH=amd64 \
    nfpm package --config packaging/nfpm.yaml --packager "$PACKAGER" --target /dist/

FROM scratch
COPY --from=package /dist/ /
