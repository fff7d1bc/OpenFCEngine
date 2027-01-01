# Build against Debian 12 on both architectures to keep the glibc requirement
# below that of the GitHub hosts. Use the same Rust toolchain as the other jobs.
FROM docker.io/library/debian:bookworm-slim@sha256:8fc23199a66929a35c183c2592c022cd5a99f07fd512fc0e1b9cee4b7329fe2c

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    binutils gcc g++ git cmake ninja-build python3 pkg-config glslc libssl-dev libgl-dev libegl-dev \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev \
    libwayland-dev libwayland-bin libxkbcommon-dev libdecor-0-dev libdrm-dev libgbm-dev \
    libx11-dev libxext-dev libxrandr-dev libxi-dev libxcursor-dev libxfixes-dev libxss-dev libxtst-dev \
    && rm -rf /var/lib/apt/lists/*

ENV PATH="/opt/rust/bin:${PATH}" HOME=/tmp CARGO_HOME=/tmp/cargo \
    GIT_OPTIONAL_LOCKS=0 PYTHONDONTWRITEBYTECODE=1
WORKDIR /src
