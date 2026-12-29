#!/bin/bash
# Run as a normal macOS user, with Payload/{Licenses,README-RU.txt} next to this file.
set -euo pipefail
[[ $(uname -s) == Darwin && $(id -u) != 0 && $# == 3 ]] || exit 2
here=$(cd "$(dirname "$0")" && pwd -P)
out=$3
mkdir "$out"
out=$(cd "$out" && pwd -P)
work=$(mktemp -d "$out/check.XXXXXX")
mount="$work/mount"
mkdir "$mount"
mounted=0
unmount() {
    if [[ $mounted == 1 ]]; then
        hdiutil detach "$mount"
        mounted=0
    fi
}
trap unmount EXIT
for arch in x86_64 arm64; do
    if [[ $arch == x86_64 ]]; then
        app=$1
        label=Intel
    else
        app=$2
        label=Apple-Silicon
    fi
    [[ $app == */VO-VE.app && -d $app && ! -L $app ]]
    codesign --verify --deep --strict "$app"
    version=$(plutil -extract CFBundleShortVersionString raw "$app/Contents/Info.plist")
    [[ $version == 1.2.2 ]]
    stage="$work/$arch"
    ditto "$here/Payload" "$stage"
    test -s "$stage/README-RU.txt"
    test -s "$stage/Licenses/COMPONENTS.txt"
    ditto "$app" "$stage/VO-VE.app"
    ln -s /Applications "$stage/Applications"
    name="VO-VE-$version-macOS-Alpha-2-$label.dmg"
    hdiutil create -quiet -fs HFS+ -format UDZO -volname "VO-VE Alpha 2 $label" \
        -srcfolder "$stage" "$out/$name"
    hdiutil verify -quiet "$out/$name"
    hdiutil attach -quiet -nobrowse -readonly -mountpoint "$mount" "$out/$name"
    mounted=1
    test "$(readlink "$mount/Applications")" = /Applications
    diff -qr "$here/Payload/Licenses" "$mount/Licenses"
    cmp "$here/Payload/README-RU.txt" "$mount/README-RU.txt"
    copy="$work/install $arch/VO-VE.app"
    ditto "$mount/VO-VE.app" "$copy"
    unmount
    codesign --verify --deep --strict "$copy"
    diff -qr "$app" "$copy"
    count=0
    for binary in "$copy"/Contents/{MacOS/*,PlugIns/*/*.dylib,Frameworks/*.framework}; do
        if [[ -d $binary ]]; then
            framework=$(basename "$binary" .framework)
            binary="$binary/Versions/A/$framework"
        fi
        [[ $(lipo -archs "$binary") == "$arch" ]]
        count=$((count+1))
    done
    [[ $count == 21 ]]
    printf 'VERIFIED %s %d Mach-O files; copy=%s\n' "$arch" "$count" "$copy"
    (cd "$out" && shasum -a 256 "$name")
done
