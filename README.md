# VO-VE

**English** | [Русский](https://github.com/dercar2/VO-VE/blob/main/README.ru.md)

**View Only - View Everything**

**VO-VE** is an ultra-lightweight, fast viewer with a clean, straightforward interface. The concept rests on two principles: view only and view everything (View Only - View Everything). No graphics editing, tags or other junk features, now or ever.

**[Download VO-VE](https://github.com/dercar2/VO-VE/releases/latest)** · Current version: **[VO-VE 1.2.3](https://github.com/dercar2/VO-VE/releases/tag/v1.2.3)**.

- [Windows x64 installer](https://github.com/dercar2/VO-VE/releases/download/v1.2.3/VO-VE-1.2.3-windows-x64-setup.exe)
- [Linux amd64: DEB package](https://github.com/dercar2/VO-VE/releases/download/v1.2.3/vo-ve_1.2.3_amd64.deb)
- [SHA-256 checksums](https://github.com/dercar2/VO-VE/releases/download/v1.2.3/SHA256SUMS.txt)
- Website: [vo-ve.ru](https://vo-ve.ru)
- Report a problem: [GitHub Issues](https://github.com/dercar2/VO-VE/issues)

**[VO-VE for macOS 15+ · Alpha 3](https://github.com/dercar2/VO-VE/releases/tag/v1.2.3-macos-alpha.3)** · [Apple Silicon (DMG)](https://github.com/dercar2/VO-VE/releases/download/v1.2.3-macos-alpha.3/VO-VE-1.2.3-macOS-Alpha-3-Apple-Silicon.dmg) · [Intel (DMG)](https://github.com/dercar2/VO-VE/releases/download/v1.2.3-macos-alpha.3/VO-VE-1.2.3-macOS-Alpha-3-Intel.dmg) · [Installation guide](https://github.com/dercar2/VO-VE/releases/download/v1.2.3-macos-alpha.3/INSTALL-macOS.md)

Tested on an Intel VM only. Apple Silicon and NAS access are untested. Use local copies of your files. Neither build is notarized by Apple, and both failed Gatekeeper assessment. macOS may block launch.

![VO-VE in action](https://raw.githubusercontent.com/dercar2/VO-VE/406bde09c927f0b97768f7e559fffd4404a45731/Site/assets/images/vove-demo.gif)

## Why VO-VE Exists

An ordinary file manager shows names and standard low-resolution icons. A graphics editor can open a document, but it is too heavy for quickly browsing hundreds of pieces of artwork. Cataloguing tools require imports, a database, tags and a separately organised archive. The closest in spirit are XnView, FastStone, IrfanView or the more elite ACDSee, Adobe Bridge and others. But for a simple viewer, they all have too much functionality and support a limited range of graphics formats (cdr being the biggest problem).

## Main Features

1. Viewing most formats that matter in real work, including that shitty CDR we all hate,
   Adobe documents (including InDesign), Affinity and open graphics formats.
2. Fast browsing of local folders, SMB shares, servers and NAS devices without blocking the interface during slow operations.
3. Copying, moving, single and batch renaming of files and folders, deletion with explicit conflict handling and recovery of interrupted operations. Ctrl+C/Ctrl+V
   work with selected items through the system clipboard.
4. Instant local filtering by name in the current directory as you type.
5. Global filename search through the incomparable Everything on Windows, plocate on Linux or Spotlight on macOS.
6. Up to four designs on the folder icon and in the preview pane. If there are no previews in the folder itself, VO-VE looks up to two levels deeper.
7. Flip through PDF and DjVu pages, play animated GIFs and zoom with the mouse wheel.
8. We added a **New Window** button to the right of the address bar. It opens the current folder in a separate window.

**In version 1.2.3**, we added DjVu support. VO-VE can show a cover or jump to a page on a network drive without loading the entire book.

<details>
<summary>Supported Formats</summary>

| Formats | Viewing Method and Limits |
| --- | --- |
| JPG/JPEG/JFIF, PNG, BMP, GIF, ICO, TIFF | Raster decoding |
| WebP | Decode-only; no encoder or auxiliary tools |
| HEIF/HEIC, AVIF | Primary image, orientation, transparency and colour profile |
| JPEG XL | First composited SDR image and ICC profile |
| PDF | Thumbnails, large preview, page count and page navigation |
| DJVU, DJV | Single pages and bundled books. No external components or JPEG 2000 layers |
| PDF-compatible AI | Viewing through the MuPDF PDF pipeline |
| PS, EPS, classic AI | Full rendering with Ghostscript; supported binary EPS files can also show an embedded TIFF preview without it |
| CDR | Best embedded preview without launching CorelDRAW or full vector rendering |
| PSD, PSB | Flattened RGB/CMYK/Lab/Gray image; no layer recompositing |
| RAW: CR2, CR3, DNG, NEF, NRW, ORF, PEF, RAF, RW2, SRW, ARW | Embedded JPEG through PIEX; no sensor demosaicing |
| SVG, SVGZ | Isolated rendering through resvg |
| INDD, INDT | First preview saved inside the document; no InDesign layout rendering |
| IDML | First saved JPEG from XMP; no rendering of layouts, fonts or external references |
| afphoto, afdesign, afpub, af, aftemplate | PNG preview saved inside the Affinity document, if present |
| KRA, ORA | Saved composite image; no layer recompositing |
| XCF 0-19 | Compact embedded KImageFormats decoder; NONE/RLE/zlib, no GIMP installation |
| PLT, HPGL | A limited, verifiable set of commands through hp2xx and the SVG worker |
| DXF | ASCII DXF: embedded thumbnail or supported 2D outlines, including cubic splines |

A file extension is not considered proof of its format: the handler checks the signature and
container structure. If a document feature is unsupported, VO-VE should honestly refuse to display it rather than show a plausible but incorrect image.

Support for XCF versions 20 and above is deferred until effects, vector layers and linked layers can be safely recognised (an enthusiast is welcome to take this on). CPT and AKVIS are not currently included in the declared support.

</details>

VO-VE does not replace Photoshop, CorelDRAW, InDesign, Affinity, GIMP or CAD. Its job is to show files quickly and help you work with your existing directory structure.

<details>
<summary>Source code and components</summary>

- [Source code 1.2.3](https://github.com/dercar2/VO-VE/tree/v1.2.3/Source)
- [Licences and notices](https://github.com/dercar2/VO-VE/releases/download/v0.2.16/VO-VE-0.2.13-notices.zip)
- [Dependency sources](https://github.com/dercar2/VO-VE/releases/download/v0.2.16/VO-VE-0.2.13-dependency-sources.zip) (for building, not needed for a normal installation)
- [Zstd 1.5.7 source and license](https://github.com/dercar2/VO-VE/releases/download/v1.1.3/zstd-1.5.7.tar.gz)
- [BUILDING.md](Source/BUILDING.md)

- **Qt 6 Widgets** - interface;
- **MuPDF** - PDF and PDF-compatible AI;
- **DjVuLibre** - DjVu viewing;
- **Little CMS** - ICC profile conversion;
- **SQLite and QOI** - persistent cache index and data;
- **resvg** - SVG and SVGZ;
- **libheif, libde265 and dav1d** - HEIC and AVIF;
- **libjxl** - JPEG XL;
- **libwebp** - WebP;
- **PIEX** - embedded RAW previews;
- **pugixml** - limited parsing of InDesign metadata;
- **KImageFormats XCF reader** - embedded XCF viewing;
- **miniz** - compressed entries in CDR, KRA, ORA and XCF;
- **GNU hp2xx** - limited PLT/HPGL pipeline;
- **utf8proc** - correct handling of Unicode filenames.

Installed separately:

- **Ghostscript** - required for full rendering of PS, EPS and classic AI;
- **LINE Seed JP** - the chosen typeface for the interface;
- **Everything** on Windows - used for instant global search, with boundless gratitude and respect;
- **plocate** on Linux - global index-based search;
- **OpenSSL** from the Linux repository - update signature verification.

</details>

## Authors

- Idea and design: **dercar** - [mail@dercar.pro](mailto:mail@dercar.pro)
- Programming: **Rubilaks**

## Licence

VO-VE is distributed under **GPL-3.0-or-later**. You may use, study, copy, modify and distribute the program, including for peanuts, as long as you comply with the GPL. Derivative versions must also preserve the freedom to access the source code under the GPL.

Third-party components retain their own licences and notices.
In particular, the PDF worker includes MuPDF under AGPL-3.0-or-later; the terms for this part are not replaced by the project's GPL alone. Full texts and notices are available in `VO-VE-0.2.13-notices.zip` and must accompany the binaries when redistributed.
For the macOS alpha, use the `Licenses` folder on the DMG and the dependency sources linked from the [Mac release](https://github.com/dercar2/VO-VE/releases/tag/v1.2.3-macos-alpha.3).
