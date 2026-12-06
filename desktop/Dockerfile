# The Windows build of GBAdhoc XMB (desktop/build.sh): mingw-w64, python3 for
# embedding the UI and drawing the app icon, and for GBAdhoc Link's driver
# installer (libwdi): a native gcc for libwdi's embedder and msitools to unpack
# Microsoft's WDK 8.0 redistributable (the WinUSB co-installers).
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        gcc-mingw-w64-x86-64 g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64 \
        make python3 ca-certificates gcc libc6-dev msitools \
    && rm -rf /var/lib/apt/lists/*
