# VO-VE 1.2.2 for macOS · Alpha 2

The source kit for both DMGs is delivered in two parts:

1. Extract the [source tree for this tag](https://github.com/dercar2/VO-VE/archive/refs/tags/v1.2.2-macos-alpha.2.zip).
2. Extract [VO-VE-1.2.2-macOS-Alpha-1-Dependency-Sources.zip](https://github.com/dercar2/VO-VE/releases/download/v1.2.2-macos-alpha.1/VO-VE-1.2.2-macOS-Alpha-1-Dependency-Sources.zip) next to `Source/`, so that `Source/`, `Dependencies/` and `Payload/` share the same parent. The supplement includes the Mac-specific Qt modules and notices.

Supplement SHA-256: `7938b42d45ed04c9fdd0f9a2f3cfc4de7f66f901c24550e70b0a1970b7a3e1f7`.

Follow [BUILDING.txt](BUILDING.txt) from that parent directory. It lists prerequisites, native build commands and the Intel-to-arm64 cross-build procedure. Keep output directories separate. The SDK and build tools are not included.

To reproduce the images, merge `Payload/Licenses` from the unchanged Alpha 1 supplement into `Source/packaging/macos/alpha/Payload/Licenses`. Keep the Alpha 2 `COMPONENTS.txt` from this tag. On a Mac run:

```sh
bash Source/packaging/macos/alpha/images.sh /path/to/intel/VO-VE.app /path/to/arm64/VO-VE.app "$PWD/images"
```

Use an output directory that does not exist yet. The images use local app signatures, not Apple Developer ID or notarization. See `Payload/Licenses/COMPONENTS.txt` for component details. Keep both parts of the source kit available with redistributions.
