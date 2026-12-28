#!/bin/bash
# Local test distribution only. No signing identity, notarization or installation.
set -euo pipefail
[[ $(uname -s) == Darwin && $(id -u) != 0 && $# == 1 ]] || exit 2
root=$(cd "$1" && pwd -P)
src=$(cd "$(dirname "$0")/.." && pwd -P)
qt=${CMAKE_PREFIX_PATH:?Set CMAKE_PREFIX_PATH to the macOS Qt SDK}
bin="$root/release/src/ui/qt"
arch=${VOVE_MAC_ARCH:-$(uname -m)}
[[ $arch == x86_64 || $arch == arm64 ]] || exit 2
test -x "$qt/bin/macdeployqt"
test -x "$bin/vove-ui-qt"
stage=$(mktemp -d "$root/bundle.XXXXXX")
app="$stage/VO-VE.app"
contents="$app/Contents"
resources="$contents/Resources"
plugins="$contents/PlugIns"
mkdir -p "$resources/translations" "$contents/MacOS" "$plugins"/{platforms,imageformats,tls}
cp "$root/release/Info.plist" "$contents/"
plutil -lint "$contents/Info.plist"
cp "$bin"/translations/vove_{ru,zh_CN,ar}.qm "$resources/translations/"
cp "$src"/{LICENSE,THIRD_PARTY_NOTES.md} "$resources/"

icons="$stage/VO-VE.iconset"
mkdir "$icons"
clang++ -std=c++20 -O2 -I"$src/src/ui/qt" -F"$qt/lib" -Wl,-rpath,"$qt/lib" \
    -I"$qt/lib/QtCore.framework/Headers" -I"$qt/lib/QtGui.framework/Headers" \
    -framework QtCore -framework QtGui "$src/packaging/macos/iconset.cpp" -o "$stage/iconset"
"$stage/iconset" "$src/resources/artwork/application-icon-dark.png" "$icons"
iconutil -c icns -o "$resources/VO-VE.icns" "$icons"

extra=()
for exe in vove-ui-qt vove-{catalog,fileop,open,preview,spotlight}-helper \
           vove-{raster,xcf,cdr,document,svg}-worker; do
    install -m 755 "$bin/$exe" "$contents/MacOS/"
    if [[ $exe != vove-ui-qt ]]; then extra+=("-executable=$contents/MacOS/$exe"); fi
done
for plugin in platforms/libqcocoa imageformats/libq{gif,jpeg,tiff} tls/libqsecuretransportbackend; do
    cp "$qt/plugins/$plugin.dylib" "$plugins/$plugin.dylib"
    extra+=("-executable=$plugins/$plugin.dylib")
done
"$qt/bin/macdeployqt" "$app" -no-plugins "${extra[@]}"

# Do not ship the SDK's second architecture or let a development rpath hide a missing library.
binaries=()
for framework in "$contents"/Frameworks/*.framework; do
    name=$(basename "$framework" .framework)
    test -f "$framework/Versions/A/$name"
    binaries+=("$framework/Versions/A/$name")
done
for lib in "$contents"/Frameworks/*.dylib; do
    [[ -e "$lib" || -L "$lib" ]] || continue
    [[ -f "$lib" && ! -L "$lib" ]] || { echo "Unexpected library link: $lib" >&2; exit 1; }
    binaries+=("$lib")
done
for file in "${binaries[@]}" "$plugins"/*/*.dylib "$contents"/MacOS/*; do
    chmod u+w "$file"
    lipo "$file" -verify_arch "$arch"
    if [[ $(lipo -archs "$file") == *" "* ]]; then
        lipo "$file" -thin "$arch" -output "$file"
    fi
    while IFS= read -r path; do
        case "$path" in
            @*) ;;
            *) install_name_tool -delete_rpath "$path" "$file" ;;
        esac
    done < <(otool -l "$file" | awk '/cmd LC_RPATH/{p=1} p && $1=="path"{print $2; p=0}')
    if [[ $file == "$contents"/MacOS/* ]] &&
       ! otool -l "$file" | grep -F 'path @executable_path/../Frameworks ' >/dev/null; then
        install_name_tool -add_rpath '@executable_path/../Frameworks' "$file"
    fi
    [[ $(lipo -archs "$file") == "$arch" ]]
    dependencies=$(otool -L "$file")
    while IFS= read -r dep; do
        case "$dep" in
            /usr/lib/*|/System/Library/*) continue ;;
            @rpath/*) target="$contents/Frameworks/${dep#@rpath/}" ;;
            @executable_path/*) target="$contents/MacOS/${dep#@executable_path/}" ;;
            @loader_path/*) target="$(dirname "$file")/${dep#@loader_path/}" ;;
            *) echo "Unexpected dependency in $file: $dep" >&2; exit 1 ;;
        esac
        if [[ ! -f "$target" || $(realpath "$target") != "$contents/"* ]]; then
            echo "Missing or external dependency in $file: $dep" >&2
            exit 1
        fi
    done < <(awk 'NR > 1 {sub(/^\t/, ""); sub(/ \(compatibility version .*/, ""); print}' <<<"$dependencies")
    # Signing the main executable signs its enclosing bundle, including all workers.
    if [[ $file != "$contents/MacOS/vove-ui-qt" ]]; then
        codesign --force --sign - --timestamp=none "$file"
    fi
done
for framework in "$contents"/Frameworks/*.framework; do
    codesign --force --sign - --timestamp=none "$framework"
done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --deep --strict --verbose=2 "$app"
du -sh "$app"
echo "$app"
