"""Build the Windows panel's language-neutral graphics and private OFL font pair.

Rebuild with fonttools 4.61.1 and Pillow 12.1.1. Setup paints captions at runtime.
"""

import argparse
import hashlib
import io
import json
import re
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw


PINNED_SHA256 = {
    "design/Install.ai": "c73ded64ae3818ea59dc407fe993ea06ec1c84e8758d78cc289e949a12a63172",
    "packaging/windows/artwork/installer-OFL.txt":
        "2e877cb9d5c82b6f0e0c5da509eb905ae8e299467da73c32f7b80bb9ce51ab62",
    "design/Font/LINESeedJP-Regular.ttf":
        "167611a1f3dd3bc5b6a0beb47c20d15d930f63abdc0e5f035adbe1b4b6ef360d",
    "design/Font/LINESeedJP-Bold.ttf":
        "d7baef3d9d1b5d3144063128890f1f80c7d3c88225697d6a4bce4fe55957e31e",
    "src/ui/qt/artwork/logo-vanilla.png":
        "c24ca884bb14b0fcaa74044e6d925a644032ccbf80ded477720ceb6ec391b771",
}

SCALE = 2
SIZE = (540, 860)
BACKGROUND = "#F1E4BB"
PANEL = "#FFF9EA"
INK = "#213840"
CYAN = "#5EA5B6"
PALE = "#E8DDBB"



def scaled(value):
    return round(value * SCALE)


def verify_inputs(root):
    for relative, expected in PINNED_SHA256.items():
        path = root / relative
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != expected:
            raise ValueError(f"Approved installer input changed: {relative}")


def panel_font(root, style, license_text):
    """Include the English and Russian alphabets, punctuation and all version digits."""
    chars = {chr(i) for i in range(32, 127)} | {chr(i) for i in range(0x410, 0x450)}
    chars.update("Ёё")
    options = subset.Options()
    options.drop_tables += ["BASE", "vhea", "vmtx"]
    options.layout_features = ["kern"]
    with TTFont(root / "design" / "Font" / f"LINESeedJP-{style}.ttf",
                recalcTimestamp=False) as face:
        subsetter = subset.Subsetter(options)
        subsetter.populate(text="".join(sorted(chars)))
        subsetter.subset(face)
        names = face["name"]
        copyright_notice = names.getDebugName(0)
        if not copyright_notice or not license_text.startswith(copyright_notice):
            raise ValueError("Installer font copyright differs from the bundled OFL")
        family = "VO-VE Setup Text"
        ps_name = f"VOVESetupText-{style}"
        version = names.getDebugName(5)
        names.names.clear()
        for key, value in {
            0: copyright_notice, 1: family, 2: style, 3: f"{ps_name};{version}",
            4: f"{family} {style}", 5: version, 6: ps_name,
            10: "Modified subset of LINE Seed JP for VO-VE Setup.",
            13: license_text, 14: "https://openfontlicense.org/",
        }.items():
            names.setName(value, key, 3, 1, 0x409)
        output = io.BytesIO()
        face.save(output)
    data = output.getvalue()
    with TTFont(io.BytesIO(data)) as check:
        if (set(check.getBestCmap()) != set(map(ord, chars)) or
                check["name"].getDebugName(1) != family or
                check["name"].getDebugName(13) != license_text or
                check["OS/2"].usWeightClass != (700 if style == "Bold" else 400)):
            raise ValueError(f"Invalid panel font: {style}")
    return data


def background(root):
    image = Image.new("RGB", tuple(scaled(item) for item in SIZE), BACKGROUND)
    draw = ImageDraw.Draw(image)

    logo = Image.open(root / "src" / "ui" / "qt" / "artwork" / "logo-vanilla.png").convert(
        "RGBA")
    logo = logo.resize((scaled(416), scaled(80)), Image.Resampling.LANCZOS)
    image.paste(logo, (scaled(62), scaled(31)), logo)

    for y in (139, 279, 650):
        draw.line((scaled(36), scaled(y), scaled(504), scaled(y)), fill=CYAN, width=scaled(1))
    draw.rectangle((scaled(36), scaled(681), scaled(504), scaled(770)), fill=PANEL,
                   outline="#D8C47F", width=scaled(1))
    return image



def circle(selected):
    image = Image.new("RGB", (scaled(32), scaled(32)), BACKGROUND)
    draw = ImageDraw.Draw(image)
    color = CYAN if selected else PALE
    draw.ellipse((scaled(2), scaled(2), scaled(30), scaled(30)), fill=color)
    draw.ellipse((scaled(10), scaled(10), scaled(22), scaled(22)), fill=BACKGROUND)
    return image


def button(enabled):
    image = Image.new("RGB", (scaled(92), scaled(30)), BACKGROUND)
    draw = ImageDraw.Draw(image)
    fill = CYAN if enabled else "#B8B19A"
    outline = INK if enabled else "#888273"
    draw.rounded_rectangle(
        (0, scaled(2), image.width - 1, image.height - 1),
        radius=scaled(10), fill=outline)
    draw.rounded_rectangle(
        (scaled(1), 0, image.width - scaled(1) - 1, image.height - scaled(3)),
        radius=scaled(9), fill=fill, outline=outline, width=scaled(1))
    return image



def encode(image):
    output = io.BytesIO()
    image.save(output, "PNG", optimize=True)
    return output.getvalue()


def project_version(root):
    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"project\(VO_VE VERSION ([0-9]+\.[0-9]+\.[0-9]+) LANGUAGES", cmake)
    if not match:
        raise ValueError("Could not read the VO-VE version from CMakeLists.txt")
    return match.group(1)


def generate(root, version):
    verify_inputs(root)
    license_text = (root / "packaging/windows/artwork/installer-OFL.txt").read_text(
        encoding="utf-8")
    result = {
        "installer-background.png": encode(background(root)),
        "installer-toggle-on.png": encode(circle(True)),
        "installer-toggle-off.png": encode(circle(False)),
        "installer-action.png": encode(button(True)),
        "installer-action-disabled.png": encode(button(False)),
        "installer-regular.ttf": panel_font(root, "Regular", license_text),
        "installer-bold.ttf": panel_font(root, "Bold", license_text),
    }
    manifest = {
        "schema": 1,
        "version": version,
        "generator": {
            "path": "scripts/generate_installer_artwork.py",
            "sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        },
        "inputs": [
            {"path": path, "sha256": digest}
            for path, digest in sorted(PINNED_SHA256.items())
        ],
        "files": [
            {
                "path": name,
                "bytes": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
            }
            for name, data in sorted(result.items())
        ],
    }
    result["installer-artwork-manifest.json"] = (
        json.dumps(manifest, ensure_ascii=True, indent=2) + "\n"
    ).encode("ascii")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--version", help="Override the version read from CMakeLists.txt")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    version = args.version or project_version(args.root)
    destination = args.root / "packaging" / "windows" / "artwork"
    for name, data in generate(args.root, version).items():
        path = destination / name
        if args.check:
            if not path.is_file() or path.read_bytes() != data:
                raise ValueError(f"Generated installer artwork is out of date: {name}")
        else:
            destination.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        print(f"{name}: {len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
