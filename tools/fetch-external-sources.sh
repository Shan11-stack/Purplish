#!/bin/zsh
# Initialises the third-party trees the build uses. All four are git submodules under external-sources/:
#
#   dynarmic  github.com/olliemunday/dynarmic, branch purplish (azahar-emu/dynarmic a466015 + Purplish changes, 0BSD);
#             its externals/oaknut is github.com/olliemunday/oaknut
#   StikJIT   github.com/olliemunday/StikJIT, branch purplish (StikDebug/StikJIT a9ccad9 + a fix, MPL-2.0): the iPhone
#             app's built-in JIT helper (optional)
#   speex     github.com/xiph/speex Speex-1.2.1 (BSD): Siri stand-in's decoder (optional)
#   mbedtls   github.com/Mbed-TLS/mbedtls v3.6.8 (Apache-2.0): TLS 1.3/1.2 for iOS 4 guests (apprt/ios/guest/tls)
#
# Safe to re-run. external-sources/ also holds reference-only trees (xnu, libdispatch, libpthread) that no build reads.
set -e
REPO=${0:A:h:h}
git -C $REPO submodule update -q --init external-sources/dynarmic external-sources/StikJIT external-sources/speex external-sources/mbedtls
git -C $REPO/external-sources/dynarmic submodule update -q --init externals/fmt externals/mcl externals/oaknut externals/robin-map
for t in dynarmic StikJIT speex mbedtls; do echo "$t: $(git -C $REPO/external-sources/$t rev-parse --short HEAD)"; done
