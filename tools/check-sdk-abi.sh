#!/bin/bash
# tools/check-sdk-abi.sh <libKodeSdk.dylib> <major>.<minor>
#
# Plugins load in any Kode with the same SDK major (docs/PLUGINS.md): a
# symbol the last released SDK of that major exported must still be here.
# Compares exported symbols (libabigail reads ELF, not Mach-O), so a change
# of a class's layout or a function's meaning still needs a reviewer's eye.
# Without a released SDK of this major (or gh), there is nothing to compare.
set -euo pipefail

library=$1
major=${2%%.*}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

asset=$(gh release list --limit 30 --json tagName --jq '.[].tagName' 2>/dev/null | while read -r tag; do
    gh release view "$tag" --json assets --jq ".assets[].name | select(test(\"^KodeSdk-${major}\\\\.[0-9]+\\\\.[0-9]+-macos-\"))" 2>/dev/null |
        sed "s|^|$tag |" | head -n 1
done | head -n 1)
if [ -z "$asset" ]; then
    echo "No released SDK ${major}.x to compare with."
    exit 0
fi
read -r tag name <<<"$asset"
gh release download "$tag" --pattern "$name" --dir "$work"
tar -C "$work" -xJf "$work/$name"
released=$(find "$work" -name "libKodeSdk.${major}.dylib" | head -n 1)

symbols() { nm -gUj "$1" | sort -u; }
missing=$(comm -23 <(symbols "$released") <(symbols "$library"))
if [ -n "$missing" ]; then
    echo "::error::The SDK lost symbols that ${name} (${tag}) exported; plugins built on it would not load:"
    echo "$missing" | c++filt
    exit 1
fi
echo "Every symbol of ${name} (${tag}) is still exported."
