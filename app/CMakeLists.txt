# SPDX-License-Identifier: MIT
# CloudBerry (BB10 client for MEGA, Dropbox and iCloud Drive).
# Built in CI with ghcr.io/xiazy/blackberry10-toolchain (bb10-build, BB10_CONFIGURATION=Device-CMake).
cmake_minimum_required(VERSION 3.20)
project(cloudberry LANGUAGES C CXX)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/arm/o.le-v7-g")
include(BB10Qt4)

# Mbed TLS (Apache-2.0), fetched by .github/scripts/fetch-mbedtls.sh into 3rdparty/mbedtls (pinned tag).
# BB10's system TLS cannot talk to many current servers; this gives TLS 1.2 + 1.3 and MEGA's crypto.
set(MBEDTLS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/mbedtls")
if(NOT EXISTS "${MBEDTLS_DIR}/library/ssl_tls.c")
    message(FATAL_ERROR "Mbed TLS missing: run .github/scripts/fetch-mbedtls.sh")
endif()
file(GLOB MBEDTLS_SOURCES "${MBEDTLS_DIR}/library/*.c")
add_library(mbedtls_bundled STATIC ${MBEDTLS_SOURCES})
target_include_directories(mbedtls_bundled PUBLIC "${MBEDTLS_DIR}/include" PRIVATE "${MBEDTLS_DIR}/library")

# Shared by the app and its background program.
add_library(cloudcore STATIC src/MegaApi.cpp src/MegaCrypto.cpp src/DriveSync.cpp src/TlsHttp.cpp src/SyncLock.cpp
    src/CloudService.cpp src/CloudStore.cpp src/CloudJson.cpp src/DropboxApi.cpp src/IcloudDrive.cpp
    src/AppleSession.cpp src/AppleCrypto.cpp src/DavServer.cpp src/FileSource.cpp)
target_include_directories(cloudcore PUBLIC src)
target_link_libraries(cloudcore PUBLIC mbedtls_bundled)

qt4_wrap_cpp(MOC_SOURCES src/MegaClient.h src/CloudClient.h src/BackgroundTimer.h src/OnlineDrive.h src/PhoneBackup.h src/CodePage.h src/Feedback.h)
add_executable(cloudberry src/main.cpp src/MegaClient.cpp src/BackgroundTimer.cpp src/LocalFiles.cpp
    src/CloudClient.cpp src/CodePage.cpp src/Feedback.cpp src/LogScrub.cpp src/OnlineDrive.cpp src/PhoneBackup.cpp src/BackupFormat.cpp ../third_party/qrcodegen/qrcodegen.c ${MOC_SOURCES})
target_include_directories(cloudberry PRIVATE src ../third_party/qrcodegen)
# Dropbox's app key is public by design (OAuth with PKCE, no secret), but it belongs to
# whoever builds the app: CI passes it in. Without it the app asks for a key.
if("$ENV{DROPBOX_APP_KEY}" MATCHES "^[A-Za-z0-9]+$")
    target_compile_definitions(cloudberry PRIVATE "DROPBOX_APP_KEY=\"$ENV{DROPBOX_APP_KEY}\"")
else()
    message(WARNING "No DROPBOX_APP_KEY: Dropbox will ask for an app key")
endif()
target_link_libraries(cloudberry PRIVATE cloudcore
    bbcascades bbcascadespickers bps bbdevice bbplatform bbsystem bbdata bbpim bb QtDeclarative QtScript QtSvg QtSql QtXmlPatterns QtGui QtNetwork socket QtCore)

qt4_wrap_cpp(HEADLESS_MOC src/HeadlessRunner.h)
add_executable(cloudberry-headless src/headless.cpp src/HeadlessRunner.cpp ${HEADLESS_MOC})
target_include_directories(cloudberry-headless PRIVATE src)
target_link_libraries(cloudberry-headless PRIVATE cloudcore
    bbsystem bbdata bb QtDeclarative QtScript QtSvg QtSql QtXmlPatterns QtGui QtNetwork socket QtCore)

# Serves the clouds to the File Manager; stays in the background while it is switched on.
add_executable(cloudberry-files src/files.cpp src/CloudTree.cpp src/MegaDrive.cpp)
target_include_directories(cloudberry-files PRIVATE src)
target_link_libraries(cloudberry-files PRIVATE cloudcore
    bbsystem bbdata bb QtDeclarative QtScript QtSvg QtSql QtXmlPatterns QtGui QtNetwork socket QtCore)
