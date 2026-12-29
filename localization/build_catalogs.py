"""Build and verify the wxWidgets catalogs for the RTX Lab UI."""
import argparse
import gettext
import io
import json
import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent
RESOURCES = ROOT.parent / "bin" / "resources"
PLACEHOLDER = re.compile(r"%(?:\d+\$)?[ds]")


def make_catalog(language, messages):
    entries = {"": f"Content-Type: text/plain; charset=UTF-8\nLanguage: {language}\n"}
    entries.update(messages)
    values = sorted((key.encode("utf-8"), value.encode("utf-8")) for key, value in entries.items())
    count = len(values)
    originals_offset = 28
    translations_offset = originals_offset + 8 * count
    strings_offset = translations_offset + 8 * count

    tables = bytearray()
    strings = bytearray()
    for column in (0, 1):
        for entry in values:
            value = entry[column]
            tables.extend(struct.pack("<II", len(value), strings_offset + len(strings)))
            strings.extend(value + b"\0")

    header = struct.pack("<7I", 0x950412DE, 0, count, originals_offset, translations_offset, 0, 0)
    return header + tables + strings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify the shipped catalogs")
    args = parser.parse_args()
    reference = json.loads((ROOT / "es.json").read_text(encoding="utf-8-sig"))
    base_catalogs = sorted(RESOURCES.glob("*/cemu.mo"))
    for base in base_catalogs:
        language = base.parent.name
        messages = json.loads((ROOT / f"{language}.json").read_text(encoding="utf-8-sig"))
        if messages.keys() != reference.keys():
            raise ValueError(f"Different message keys in {language}: {messages.keys() ^ reference.keys()}")
        for key, value in messages.items():
            if not value.strip() or PLACEHOLDER.findall(key) != PLACEHOLDER.findall(value):
                raise ValueError(f"Missing translation or invalid placeholders for {key!r} ({language})")

        content = make_catalog(language, messages)
        catalog = gettext.GNUTranslations(io.BytesIO(content))
        if any(catalog.gettext(key) != value for key, value in messages.items()):
            raise ValueError(f"Catalog round trip failed for {language}")
        path = base.with_name("cemu-rtx.mo")
        if args.check:
            if not path.is_file() or path.read_bytes() != content:
                raise SystemExit(f"Stale or missing catalog: {path}")
        else:
            path.write_bytes(content)
    print(f"{len(reference)} messages in {len(base_catalogs)} catalogs verified.")


if __name__ == "__main__":
    main()
