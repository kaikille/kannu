# What builds and runs the Linux library without Qt, on any machine with Docker, and what the network
# lab and TURN need. Marmot C and WebRTC have no build for Linux on ARM, so build it with --platform
# linux/amd64 everywhere.
FROM ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates clang cmake coturn g++ iproute2 libdrm-dev libgbm-dev libglib2.0-dev \
      libgtest-dev libpulse-dev libssl-dev libx11-dev nftables ninja-build pkg-config python3 \
    && rm -rf /var/lib/apt/lists/*
