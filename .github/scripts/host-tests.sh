#!/usr/bin/env bash
# Tests of the code that needs no phone. Needs Qt 5 (qtbase5-dev); the app itself uses Qt 4.8.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
if ! pkg-config --exists Qt5Core; then
    echo "skipped: qtbase5-dev is not installed"
    exit 0
fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
tls=${MBEDTLS_DIR:-}
if [ -z "$tls" ]; then
    tls="$out/mbedtls"
    git clone -q -c advice.detachedHead=false --depth 1 -b v3.6.8 https://github.com/Mbed-TLS/mbedtls "$tls"
fi
make -s -j"$(nproc)" -C "$tls/library" CC=gcc CFLAGS="-O2 -fPIC" libmbedcrypto.a >/dev/null
src=app/src
# shellcheck disable=SC2046
g++ -std=c++11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fPIC -g -fsanitize=address,undefined \
    -I$src -Itests -Itests/mock -I"$tls/include" tests/test_clouds.cpp \
    $src/CloudService.cpp $src/CloudJson.cpp $src/DropboxApi.cpp $src/IcloudDrive.cpp $src/AppleSession.cpp $src/AppleCrypto.cpp \
    $(pkg-config --cflags --libs Qt5Core) "$tls/library/libmbedcrypto.a" -o "$out/clouds"
"$out/clouds"
# HOME: the service writes its log there.
# shellcheck disable=SC2046
g++ -std=c++11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fPIC -g -fsanitize=address,undefined \
    -I$src -Itests -Itests/mock -I"$tls/include" tests/test_files.cpp \
    $src/CloudTree.cpp $src/DavServer.cpp $src/FileSource.cpp \
    $(pkg-config --cflags --libs Qt5Core Qt5Xml) -lpthread -o "$out/files"
HOME="$out" "$out/files"
# shellcheck disable=SC2046
g++ -std=c++11 -Wall -Wextra -Werror -fPIC -g -fsanitize=address,undefined -I$src -Itests \
    tests/test_backup.cpp $src/BackupFormat.cpp $(pkg-config --cflags --libs Qt5Core) -o "$out/backup"
"$out/backup"
# shellcheck disable=SC2046
moc=$(pkg-config --variable=host_bins Qt5Core)/moc
"$moc" $src/CodePage.h -o "$out/moc_CodePage.cpp"
"$moc" tests/test_codepage.cpp -o "$out/test_codepage.moc"
# shellcheck disable=SC2046
g++ -std=c++11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fPIC -g -fsanitize=address,undefined \
    -I$src -Itests -I"$out" -I"$tls/include" tests/test_codepage.cpp $src/CodePage.cpp $src/AppleCrypto.cpp "$out/moc_CodePage.cpp" \
    $(pkg-config --cflags --libs Qt5Core Qt5Network) "$tls/library/libmbedcrypto.a" -o "$out/codepage"
"$out/codepage"

# What a feedback e-mail hides from the log
g++ -std=c++11 -Wall -Wextra -Werror -Wno-format-extra-args tests/test_logscrub.cpp app/src/LogScrub.cpp -o "$out/logscrub"
"$out/logscrub"
