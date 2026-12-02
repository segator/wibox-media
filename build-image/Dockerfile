# WiBox base build image, built from public inputs only.
#
# Provides the layout the project Dockerfile and Makefiles expect:
#   /opt/4.6.1/usr/bin/arm-goke-linux-uclibcgnueabi-*  cross toolchain
#   /opt/pjproject-2.11.1                              PJSIP 2.11.1 (static, ARM)
#   /opt/gk710x/ap/user_wrappers/audio_process.h       libap.so interface
#   Debian bullseye pinned to snapshot.debian.org
#
# Toolchain: crosstool-NG 1.24.0, gcc 4.9.4, binutils 2.32, uClibc 0.9.33.2
# (NPTL), Linux 3.4 headers, from ghcr.io/duhow/wibox-crosstool pinned by digest.
# Compiler drivers are wrapped to default to the vendor target flags
# (-march=armv6k -mfpu=vfp -mfloat-abi=softfp). See docs/development.md.

ARG CROSSTOOL_IMAGE=ghcr.io/duhow/wibox-crosstool@sha256:8821acbf528ae2cb32fcf92bdca9b68f6fd5b2df01bd12d9744ff3f0baf4bcec
ARG DEBIAN_IMAGE=debian:bullseye

FROM ${CROSSTOOL_IMAGE} AS crosstool

FROM ${DEBIAN_IMAGE} AS base
ARG CROSS=arm-goke-linux-uclibcgnueabi
COPY sources.list /etc/apt/sources.list
RUN apt-get -o Acquire::Check-Valid-Until=false update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
       bash binutils bzip2 ca-certificates curl file gcc libc6-dev make patch \
       python3 rsync wget xz-utils zlib1g \
    && rm -rf /var/lib/apt/lists/*
COPY --from=crosstool /${CROSS} /${CROSS}
COPY toolchain-wrapper.sh /opt/4.6.1/usr/libexec/wibox-cc-wrapper
RUN set -eu; \
    chmod 0755 /opt/4.6.1/usr/libexec/wibox-cc-wrapper; \
    mkdir -p /opt/4.6.1/usr/bin; \
    for tool in /${CROSS}/bin/${CROSS}-*; do \
      name=$(basename "${tool}"); \
      case "${name}" in \
        ${CROSS}-gcc|${CROSS}-gcc-[0-9]*|${CROSS}-cc|${CROSS}-g++|${CROSS}-c++) \
          ln -s ../libexec/wibox-cc-wrapper "/opt/4.6.1/usr/bin/${name}" ;; \
        *) ln -s "${tool}" "/opt/4.6.1/usr/bin/${name}" ;; \
      esac; \
    done; \
    /opt/4.6.1/usr/bin/${CROSS}-gcc --version
ENV PATH=/opt/4.6.1/usr/bin:${PATH}

FROM base AS pjsip
ARG CROSS=arm-goke-linux-uclibcgnueabi
ARG PJSIP_VERSION=2.11.1
ARG PJSIP_SHA256=45f6604372df3f49293749cd7c0b42cb21c4fb666c66f8ed9765de004d1eae38
WORKDIR /opt/pjproject-${PJSIP_VERSION}
RUN curl -fsSL -o /tmp/pjproject.tar.gz \
      "https://github.com/pjsip/pjproject/archive/refs/tags/${PJSIP_VERSION}.tar.gz" \
    && echo "${PJSIP_SHA256}  /tmp/pjproject.tar.gz" | sha256sum -c - \
    && tar xzf /tmp/pjproject.tar.gz --strip-components=1 \
    && rm -f /tmp/pjproject.tar.gz
COPY pjsip/config_site.h pjlib/include/pj/config_site.h
RUN set -eu; \
    ./configure --host=${CROSS} CFLAGS="-O2" \
      --disable-ssl --disable-sound --disable-video --disable-libsrtp \
      --disable-speex-aec --disable-speex-codec --disable-gsm-codec \
      --disable-ilbc-codec --disable-g722-codec --disable-g7221-codec \
      --disable-l16-codec --disable-opencore-amr --disable-silk --disable-opus \
      --disable-bcg729 --disable-libyuv --disable-libwebrtc --disable-openh264 \
      --disable-vpx --disable-v4l2 --disable-ffmpeg --disable-sdl \
      --disable-pjsua2 --disable-resample; \
    make dep; \
    make lib; \
    for lib in pjsip/lib/libpjsip pjlib-util/lib/libpjlib-util pjlib/lib/libpj; do \
      test -s "${lib}-${CROSS}.a"; \
    done; \
    find . -type d -name output -prune -exec rm -rf {} +

FROM base
ARG CROSS=arm-goke-linux-uclibcgnueabi
ARG PJSIP_VERSION=2.11.1
LABEL org.opencontainers.image.source="https://github.com/acseven/wibox-media" \
      org.opencontainers.image.description="WiBox firmware base build image (public toolchain + PJSIP 2.11.1)" \
      org.opencontainers.image.licenses="GPL-3.0-or-later"
COPY --from=pjsip /opt/pjproject-${PJSIP_VERSION} /opt/pjproject-${PJSIP_VERSION}
COPY gk710x-ap /opt/gk710x/ap
# Unaligned accesses corrupt data on the GK7102S (see toolchain-wrapper.sh).
# Refuse to produce an image whose compiler wrapper or PJSIP enable them.
RUN set -eu; \
    printf 'int main(void) { return 0; }\n' > /tmp/unaligned-check.c; \
    ${CROSS}-gcc -c /tmp/unaligned-check.c -o /tmp/unaligned-check.o; \
    for f in /tmp/unaligned-check.o /opt/pjproject-${PJSIP_VERSION}/*/lib/*.a; do \
      if ${CROSS}-readelf -A "${f}" | grep -q Tag_CPU_unaligned_access; then \
        echo "${f}: built with unaligned access; the wrapper must pass -mno-unaligned-access" >&2; \
        exit 1; \
      fi; \
    done; \
    rm -f /tmp/unaligned-check.c /tmp/unaligned-check.o
WORKDIR /build
