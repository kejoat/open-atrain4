# Ephemeral GitHub Actions runner for the OpenA4 Linux CI jobs (see ci/runner/README.md).
# One container = one job: run-loop.sh starts it with a fresh just-in-time (JIT) registration and removes it after.
# The toolchain matches the "Install tools" steps of the linux/package-linux jobs in .github/workflows/ci.yml
# (Ubuntu 24.04 like the ubuntu-24.04 hosted image: GCC 13, Clang 18). Build with build-image.sh, which fills in the
# current runner release and its SHA-256.
FROM ubuntu:24.04

ARG RUNNER_VERSION
ARG RUNNER_SHA256
# sccache: pinned release (update version and hash together; hash = "digest" of the release asset on GitHub)
ARG SCCACHE_VERSION=0.20.1
ARG SCCACHE_SHA256=c9f6c5a3ae84d9da0956b28c357a365827bda33f3383647fc0b67484c74a5ea9
# Same pin as CLANG_FORMAT_SPEC in ci.yml (the format job stays on GitHub-hosted runners, but this keeps it movable)
ARG CLANG_FORMAT_SPEC="clang-format~=21.1.0"

ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    LC_ALL=C.UTF-8

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# Toolchain. The first block mirrors ci.yml; the second adds what the hosted image has preinstalled and a plain
# Ubuntu image lacks (perl for OpenSSL's configure, libclang-rt for ASan/UBSan/libFuzzer, llvm-symbolizer for
# readable sanitizer stack traces, clang-scan-deps from clang-tools: CMake needs it for C++20 with Clang).
# hadolint ignore=DL3008
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      ninja-build clang cmake pkg-config autoconf automake libtool autoconf-archive curl zip unzip tar \
      libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev \
      libwayland-dev libxkbcommon-dev libegl-dev libgl-dev libudev-dev \
      libltdl-dev libtool-bin gettext autopoint gperf bison flex python3-venv \
      file desktop-file-utils \
 && apt-get install -y --no-install-recommends \
      build-essential g++-13 clang-tools libclang-rt-18-dev llvm-18 ca-certificates git jq xz-utils bzip2 gzip patch perl \
      python3 python3-pip tini \
 && ln -sf /usr/bin/llvm-symbolizer-18 /usr/local/bin/llvm-symbolizer \
 && rm -rf /var/lib/apt/lists/*

# sccache (local disk cache in a persistent volume, see SCCACHE_DIR below)
RUN curl -fsSL -o /tmp/sccache.tgz \
      "https://github.com/mozilla/sccache/releases/download/v${SCCACHE_VERSION}/sccache-v${SCCACHE_VERSION}-x86_64-unknown-linux-musl.tar.gz" \
 && echo "${SCCACHE_SHA256}  /tmp/sccache.tgz" | sha256sum -c - \
 && tar -xzf /tmp/sccache.tgz -C /tmp \
 && install -m 755 "/tmp/sccache-v${SCCACHE_VERSION}-x86_64-unknown-linux-musl/sccache" /usr/local/bin/sccache \
 && rm -rf /tmp/sccache*

# clang-format from pip in its own venv (never into the system Python), only the binary goes on the PATH
RUN python3 -m venv /opt/clang-format \
 && /opt/clang-format/bin/pip install --no-cache-dir "${CLANG_FORMAT_SPEC}" \
 && ln -s /opt/clang-format/bin/clang-format /usr/local/bin/clang-format

# Unprivileged user that runs the runner and therefore every job step (no sudo: the image already has all tools)
RUN useradd --create-home --uid 1001 --shell /bin/bash runner

# GitHub Actions runner, checked against the SHA-256 of the release asset
WORKDIR /home/runner/actions-runner
RUN test -n "${RUNNER_VERSION}" && test -n "${RUNNER_SHA256}" \
 && curl -fsSL -o runner.tgz \
      "https://github.com/actions/runner/releases/download/v${RUNNER_VERSION}/actions-runner-linux-x64-${RUNNER_VERSION}.tar.gz" \
 && echo "${RUNNER_SHA256}  runner.tgz" | sha256sum -c - \
 && tar -xzf runner.tgz && rm runner.tgz \
 && ./bin/installdependencies.sh \
 && rm -rf /var/lib/apt/lists/* \
 && mkdir -p /home/runner/cache/sccache /home/runner/cache/opena4-local \
 && chown -R runner:runner /home/runner

COPY --chmod=755 entrypoint.sh /usr/local/bin/opena4-runner-entrypoint

# The jobs inherit these: build.sh and build-appimage.sh take vcpkg, its caches and the AppImage tools from
# OPENA4_LOCAL_DIR (a persistent volume), sccache uses its local disk cache (another volume).
ENV OPENA4_LOCAL_DIR=/home/runner/cache/opena4-local \
    SCCACHE_DIR=/home/runner/cache/sccache \
    SCCACHE_CACHE_SIZE=30G \
    VCPKG_DISABLE_METRICS=1

LABEL org.opena4.runner-version="${RUNNER_VERSION}"

USER runner
ENTRYPOINT ["/usr/bin/tini", "--", "/usr/local/bin/opena4-runner-entrypoint"]
