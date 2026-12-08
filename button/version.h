// Firmware version. build.sh writes version_gen.h from the git tag.
#pragma once
#if __has_include("version_gen.h")
#include "version_gen.h"
#else
#define FIRMWARE_VERSION "dev"
#define UPDATE_REPO "rcastberg/seeed-awsbutton-custom-firmware"
#endif

// The marker lets an update check read the version out of an image file before installing it.
#define VERSION_PREFIX "AWSBTN-VERSION:"
static const char versionMarker[] = VERSION_PREFIX FIRMWARE_VERSION;
static const char *const firmwareVersion = versionMarker + sizeof(VERSION_PREFIX) - 1;
