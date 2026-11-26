#!/bin/bash
set -e

# Install build tools and dev libs for fuckfirefox on Ubuntu 24
apt-get update
apt-get install -y \
    gcc \
    make \
    pkg-config \
    libgtk-3-dev \
    libwebkit2gtk-4.1-dev \
    libssl-dev

echo "Setup complete. Run 'make' to build."
