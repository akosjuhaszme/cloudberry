#!/bin/bash
# Fetches Mbed TLS (Apache-2.0) at a pinned tag into app/3rdparty/mbedtls and
# bundles its license into the .bar assets. Safe to run more than once.
set -euo pipefail
TAG=v3.6.8
DIR=app/3rdparty/mbedtls
if [ ! -f "$DIR/library/ssl_tls.c" ]; then
  rm -rf "$DIR"
  git clone --quiet --depth 1 --branch "$TAG" https://github.com/Mbed-TLS/mbedtls.git "$DIR"
fi
mkdir -p app/assets/licenses
cp "$DIR/LICENSE" app/assets/licenses/mbedtls-LICENSE.txt
