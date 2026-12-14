#!/bin/zsh
# Fetches the third-party trees the build uses into external-sources/ (not in git) at the pinned commits and applies
# Purplish's changes. Safe to re-run: an existing tree is left alone.
#
#   tools/fetch-external-sources.sh [DIR]     DIR default: external-sources/ next to this repo's native/
#
#   dynarmic  git submodule: github.com/olliemunday/dynarmic (branch purplish; azahar-emu/dynarmic a466015 + Purplish
#             changes, 0BSD), its externals/oaknut from github.com/olliemunday/oaknut. Initialised here, not cloned.
#   StikJIT   github.com/StikDebug/StikJIT a9ccad9 (MPL-2.0): the iPhone app's built-in JIT helper (optional)
#   speex     github.com/xiph/speex Speex-1.2.1 (BSD): Siri stand-in's decoder (optional)
set -e
REPO=${0:A:h:h}
DIR=${1:-$REPO/external-sources}
mkdir -p $DIR
fetch() {   # fetch NAME URL COMMIT
    [[ -d $DIR/$1 ]] && { echo "$1: present, left alone"; return 1; }
    git clone -q $2 $DIR/$1
    git -C $DIR/$1 -c advice.detachedHead=false checkout -q $3
}
git -C $REPO submodule update -q --init external-sources/dynarmic
git -C $REPO/external-sources/dynarmic submodule update -q --init externals/fmt externals/mcl externals/oaknut externals/robin-map
echo "dynarmic: $(git -C $REPO/external-sources/dynarmic rev-parse --short HEAD)"
fetch StikJIT https://github.com/StikDebug/StikJIT.git a9ccad90c7a8cb547f77ff338890e6633a65ac43 && echo "StikJIT: a9ccad9"
fetch speex https://github.com/xiph/speex.git Speex-1.2.1 && echo "speex: 1.2.1"
true
