#!/bin/bash
# Local macOS build. No downloads, system installs, signing identities or publication.
set -euo pipefail
[[ $(uname -s) == Darwin && $(id -u) != 0 ]] || { echo "Run on macOS as a regular user" >&2; exit 2; }
src=$(cd "$(dirname "$0")/.." && pwd -P)
host=$(uname -m)
arch=${VOVE_MAC_ARCH:-$host}
case "$host:$arch" in
    x86_64:x86_64|arm64:arm64|x86_64:arm64) ;;
    *) echo "Unsupported macOS build: $host -> $arch" >&2; exit 2 ;;
esac
# /tmp and /var are system symlinks. Catalog tests intentionally reject
# symlink traversal, so create their fixtures under the physical user temp path.
tmp=$(cd "${TMPDIR:-$(getconf DARWIN_USER_TEMP_DIR)}" && pwd -P)
[[ -d "$tmp" && -w "$tmp" && "$tmp" != / ]] || exit 2
export TMPDIR="$tmp/"
root=${VOVE_MAC_BUILD_DIR:-"$src/out/macos-$arch"}
if [[ $arch != "$host" ]]; then
    # Never reuse the native CMake caches, third-party archives or test binaries.
    root="$root/cross-$arch"
    case "${1:-}" in
        verify|verify-core|test-desktop|test-package)
            echo "Run the $arch acceptance checks on a native $arch Mac" >&2
            exit 2 ;;
    esac
fi
dist=${VOVE_MAC_ARCHIVES:-"$src/.tools/stage4-dist"}
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-3}
export CMAKE_BUILD_PARALLEL_LEVEL=$jobs
export MACOSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-15.0}
# Meson invokes the CLT compiler by its full path, outside the xcrun shim.
SDKROOT=${SDKROOT:-$(xcrun --sdk macosx --show-sdk-path)}
export SDKROOT
export ZERO_AR_DATE=1
mkdir -p "$root"
root=$(cd "$root" && pwd -P)
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release)
if [[ $arch != "$host" ]]; then common+=("-DCMAKE_OSX_ARCHITECTURES=$arch"); fi
mupdf="$root/mupdf"
pdf_archive="$dist/mupdf-1.28.0-source.tar.gz"
pdf_source="$mupdf/mupdf-1.28.0-source"
export CARGO_TARGET_DIR="$root/resvg"
resvg_lib="$CARGO_TARGET_DIR/production/libvove_resvg_bridge.a"
if [[ $arch != "$host" ]]; then
    rust_target=aarch64-apple-darwin
    resvg_lib="$CARGO_TARGET_DIR/$rust_target/production/libvove_resvg_bridge.a"
fi

clear_test_inputs() {
    # Never inherit an opt-in to a real share or production corpus from the
    # invoking shell. Run explicitly approved SMB tests separately with CTest.
    while IFS= read -r name; do
        case "$name" in
            VOVE_TEST_*|VOVE_BASIC_DIRECTORY_TRANSFER_*|VOVE_*_CORPUS_ROOT|VOVE_*_ONLY) unset "$name" ;;
        esac
    done < <(compgen -e)
}

local_tests() (
    clear_test_inputs
    ctest --test-dir "$1" --output-on-failure --no-tests=error
)

test_desktop() (
    clear_test_inputs
    [[ $(stat -f %u /dev/console) == "$(id -u)" ]] || {
        echo "Run the Cocoa checks as the active desktop user" >&2
        exit 2
    }
    export QT_QPA_PLATFORM=cocoa
    unset QT_PLUGIN_PATH QT_SCALE_FACTOR QT_SCREEN_SCALE_FACTORS
    local cases
    cases=$(mktemp -d "$root/desktop.XXXXXX")
    trap 'rm -f "$cases/Макет 1.png" "$cases/Макет 2.xcf"; rmdir "$cases"' EXIT
    cp "$src/tests/handlers/fixtures/xcf/birthday.png" "$cases/Макет 1.png"
    cp "$src/tests/handlers/fixtures/xcf/birthday.xcf" "$cases/Макет 2.xcf"
    cd "$root/verify/src/ui/qt"
    ./vove-interface-font-tests
    if [[ -n ${1:-} ]]; then ./vove-interface-font-tests "$1"; fi
    ./vove-window-controls-tests
    ./vove-qt-shell-tests --read-only-windows "$cases"
    VOVE_SORT_UI_ONLY=1 ./vove-qt-shell-tests
    VOVE_MODIFIED_TIME_ONLY=1 ./vove-qt-shell-tests
    VOVE_TEST_GIF_UI_ONLY=1 ./vove-preview-pane-tests
)

build_core() {
    cmake -S "$src" -B "$root/core" "${common[@]}" \
        -DVOVE_BUILD_BENCHMARKS=OFF -DVOVE_BUILD_QT_APP=OFF
    cmake --build "$root/core" "$@"
}

check_decoder() {
    local codec=$1 lib
    local target="vove-$codec-decode-verify"
    if [[ $arch != "$host" ]]; then target="vove-$codec-decode-audit"; fi
    cmake --build "$root/$codec" --target "$target"
    for lib in "$root/$codec"/install/lib/*.a; do
        [[ $(lipo -archs "$lib") == "$arch" ]] || { echo "Wrong architecture: $lib" >&2; exit 1; }
    done
}

build_heic() {
    local meson="$dist/meson"
    if [[ ! -f "$meson/mesonbuild/mesonmain.py" ]]; then
        meson=$(python3 -c 'import mesonbuild, pathlib; print(pathlib.Path(mesonbuild.__file__).parent.parent)')
    fi
    cmake -S "$src/cmake/stage4" -B "$root/heic" "${common[@]}" \
        -DVOVE_HEIC_ARCHIVE_DIR="$dist" -DVOVE_HEIC_MESON_MODULE_DIR="$meson" \
        -DVOVE_HEIC_PYTHON="$(command -v python3)" -DVOVE_HEIC_NASM="$(command -v nasm)" \
        -DVOVE_HEIC_BUILD_JOBS="$jobs"
    check_decoder heic
}

build_webp() {
    cmake -S "$src/cmake/stage4-webp" -B "$root/webp" "${common[@]}" \
        -DVOVE_WEBP_ARCHIVE_DIR="$dist"
    check_decoder webp
}

build_jxl() {
    build_core --target vove-lcms2
    cmake -S "$src/cmake/jpegxl" -B "$root/jxl" "${common[@]}" \
        -DVOVE_JPEGXL_ARCHIVE_DIR="$dist" -DVOVE_JPEGXL_BUILD_JOBS="$jobs" \
        -DVOVE_JPEGXL_LCMS2_LIBRARY="$root/core/libvove-lcms2.a"
    cmake --build "$root/jxl" --target vove-jpegxl-stage
}

build_mupdf() {
    local hash lib flags='-DFZ_ENABLE_HYPHEN=0 -DFZ_ENABLE_CBZ=0 -DFZ_ENABLE_IMG=0'
    if [[ $arch == arm64 ]]; then flags="$flags -arch arm64"; fi
    hash=$(shasum -a 256 "$pdf_archive" | cut -d' ' -f1)
    [[ $hash == 21c7f064903154f1c3a7458bee81f130fc36f9b5147ea13328f9980e02d2dea2 ]] ||
        { echo "MuPDF archive mismatch" >&2; exit 1; }
    mkdir -p "$mupdf/build"
    if [[ ! -d "$pdf_source" ]]; then tar -xzf "$pdf_archive" -C "$mupdf"; fi
    make -C "$pdf_source" -j "$jobs" build=small shared=no USE_SYSTEM_LIBS=no \
        mujs=no html=no xps=no svg=no extract=no brotli=no tesseract=no barcode=no \
        archive=no tofu=yes tofu_cjk=yes tofu_cjk_ext=yes tofu_cjk_lang=yes \
        HAVE_GLUT=no HAVE_X11=no HAVE_CURL=no HAVE_LIBCRYPTO=no threading=no \
        XCFLAGS="$flags" \
        CC=clang CXX=clang++ AR=ar RANLIB=ranlib OUT="$mupdf/build" libs
    for lib in "$mupdf"/build/{libmupdf,libmupdf-third}.a; do
        [[ $(lipo -archs "$lib") == "$arch" ]] || { echo "Wrong architecture: $lib" >&2; exit 1; }
    done
    shasum -a 256 "$mupdf/build/libmupdf.a" "$mupdf/build/libmupdf-third.a"
}

compare_mupdf() {
    local check lib
    check=$(mktemp -d "$root/recheck.XXXXXX")
    echo "Independent MuPDF build in $check"
    (
        mupdf="$check"
        pdf_source="$check/mupdf-1.28.0-source"
        build_mupdf
    )
    for lib in libmupdf.a libmupdf-third.a; do
        cmp "$mupdf/build/$lib" "$check/build/$lib"
    done
    echo "Both MuPDF archives match. The platform lock is checked separately."
}

build_resvg() {
    [[ $(rustc --version) == 'rustc 1.98.0 '* ]] || { echo 'Rust 1.98.0 required' >&2; exit 1; }
    local cargo_options=(--frozen)
    if [[ -d "$dist/vendor" ]]; then
        cargo_options+=(--config 'source.crates-io.replace-with="vendored"'
            --config "source.vendored.directory=\"$dist/vendor\"")
    fi
    cd "$src/third_party/resvg_bridge"
    if [[ $arch == "$host" ]]; then
        cargo "${cargo_options[@]}" test -j "$jobs"
        cargo "${cargo_options[@]}" build -j "$jobs" --profile production
    else
        cargo "${cargo_options[@]}" test -j "$jobs" --target "$rust_target" --no-run
        cargo "${cargo_options[@]}" build -j "$jobs" --target "$rust_target" --profile production
    fi
    [[ $(lipo -archs "$resvg_lib") == "$arch" ]]
}

build_app() {
    local mode=$1 tests=ON release=OFF
    # The standalone HPGL CMake project otherwise tries a network download.
    [[ -f "$dist/hp2xx-3.4.4.tar.gz" ]] || { echo "Missing hp2xx source archive" >&2; exit 1; }
    if [[ $mode == release ]]; then tests=OFF; release=ON; fi
    cmake -S "$src" -B "$root/$mode" "${common[@]}" \
        -DVOVE_BUILD_TESTS="$tests" -DBUILD_TESTING="$tests" -DVOVE_RELEASE_BUILD="$release" \
        -DVOVE_BUILD_BENCHMARKS=OFF -DVOVE_BUILD_QT_APP=ON -DVOVE_EXPECT_STRICT_SANDBOX=ON \
        -DVOVE_BUILD_MUPDF_DOCUMENT_WORKER=ON -DVOVE_BUILD_RESVG_SVG_WORKER=ON \
        -DVOVE_MUPDF_SOURCE_ARCHIVE="$pdf_archive" -DVOVE_MUPDF_SOURCE_ROOT="$pdf_source" \
        -DVOVE_MUPDF_LIBRARY="$mupdf/build/libmupdf.a" \
        -DVOVE_MUPDF_THIRD_LIBRARY="$mupdf/build/libmupdf-third.a" \
        -DVOVE_RESVG_BRIDGE_LIBRARY="$resvg_lib" \
        -DVOVE_HEIC_DECODE_ROOT="$root/heic/install" -DVOVE_WEBP_DECODE_ROOT="$root/webp/install" \
        -DVOVE_HEIC_TEST_SOURCE_ROOT="$root/heic/source/libheif" \
        -DVOVE_WEBP_TEST_SOURCE_ROOT="$root/webp/source/libwebp" \
        -DVOVE_JPEGXL_DECODE_ROOT="$root/jxl/install" \
        -DVOVE_HP2XX_SOURCE_ARCHIVE="$dist/hp2xx-3.4.4.tar.gz"
    cmake --build "$root/$mode"
    if [[ $mode == verify ]]; then
        local_tests "$root/$mode"
    fi
}

test_package() (
    local app qt run
    app=$(cd "${1:?pass the local VO-VE.app path}" && pwd -P)
    [[ $app == */VO-VE.app && -x "$app/Contents/MacOS/vove-ui-qt" ]] || exit 2
    [[ $(lipo -archs "$app/Contents/MacOS/vove-ui-qt") == "$host" ]] || exit 2
    codesign --verify --deep --strict "$app"
    qt=${CMAKE_PREFIX_PATH:?set the Qt SDK prefix}
    run=$(mktemp -d "$root/packaged-test.XXXXXX")
    unset QT_PLUGIN_PATH QT_QPA_PLATFORM DYLD_FRAMEWORK_PATH DYLD_LIBRARY_PATH
    "$root/verify/src/ui/qt/vove-preview-client-tests" --macos-bundle "$app" \
        "$src/tests/handlers/fixtures/xcf/birthday.xcf"
    clang++ -std=c++20 -O2 -I"$src/include" -I"$src/src/platform" -I"$src/third_party/qoi" \
        -F"$qt/lib" -I"$qt/lib/QtCore.framework/Headers" -framework QtCore -Wl,-rpath,"$qt/lib" \
        "$src/scripts/linux_probe/packaged_gif_test.cpp" "$src/src/worker/protocol.cpp" \
        -o "$run/packaged-gif-test"
    "$run/packaged-gif-test" "$app/Contents/MacOS/vove-preview-helper" "$run"
)

case ${1:-} in
    core) shift; build_core "$@" ;;
    verify-core) build_core; local_tests "$root/core" ;;
    heic|webp|jxl|mupdf|resvg) "build_$1" ;;
    compare-mupdf) compare_mupdf ;;
    deps) build_webp; build_heic; build_jxl; build_mupdf; build_resvg ;;
    verify|release) build_app "$1" ;;
    test-desktop) test_desktop "${2:-}" ;;
    package) VOVE_MAC_ARCH="$arch" bash "$src/scripts/package_macos.sh" "$root" ;;
    test-package) test_package "${2:-}" ;;
    *) echo "usage: $0 core|verify-core|heic|webp|jxl|mupdf|compare-mupdf|resvg|deps|verify|test-desktop [absolute-font-path]|release|package|test-package <app>" >&2; exit 2 ;;
esac
