#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The install bundle: the firmware package, the installer, the rescue tool, INSTALL.md and the licence
# in one zip, build/fm1cpc-VERSION.zip (VERSION: the commit, or the first argument).
#   tools/make_bundle.sh [VERSION] [PACKAGE]      (PACKAGE: build/fm1cpc.fwsc by default; ./build.sh makes it)
set -e
cd "$(dirname "$0")/.."
V="${1:-$(git rev-parse --short HEAD)}"
P="${2:-build/fm1cpc.fwsc}"
[ -f "$P" ] || { echo "no package $P: run ./build.sh first" >&2; exit 1; }
D="build/bundle/fm1cpc-$V"
rm -rf "$D" "build/fm1cpc-$V.zip"
mkdir -p "$D"
cp "$P" "$D/fm1cpc.fwsc"
cp tools/fm1_install.py tools/fm1_rescue.py INSTALL.md LICENSE "$D/"
(cd build/bundle && python3 -c "import shutil, sys; shutil.make_archive('../fm1cpc-' + sys.argv[1], 'zip', '.', 'fm1cpc-' + sys.argv[1])" "$V")
echo "bundle: build/fm1cpc-$V.zip ($P)"
