#!/bin/sh
# Test the committed distribution without any research sources or
# prebuilt programs. An optional argument selects the commit to verify.
set -eu
revision=$(git rev-parse --verify --end-of-options "${1:-HEAD}^{commit}")
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
git archive -o "$d/package.tar" "$revision" Makefile include src kernels library tools tests examples
mkdir "$d/package"
tar -xf "$d/package.tar" -C "$d/package"
(
    cd "$d/package"
    test ! -e proto
    test ! -e build
    make -s -j6 all production-test
    test ! -e build/quad-plan
    test ! -e proto
    ./build/quad run examples/observation-history.quad --trace examples/observation-history.trace --verify --quiet
)
echo "Standalone production suite passed at $revision"
