"""Prepare the verified SDK or build a portable Windows release from a clean checkout."""
import argparse
import hashlib
import re
import shutil
import subprocess
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "dependencies/streamline"
BIN = ROOT / "bin"
URL = "https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip"
SHA256 = "32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b"
RUNTIME = (
    "NvLowLatencyVk.dll", "nvngx_dlss.dll", "nvngx_dlssg.dll", "sl.common.dll",
    "sl.dlss.dll", "sl.dlss_g.dll", "sl.interposer.dll", "sl.pcl.dll", "sl.reflex.dll",
)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def prepare(archive):
    SDK.mkdir(exist_ok=True)
    if archive is None:
        archive = SDK / URL.split("/")[-1]
        if not archive.exists() or digest(archive) != SHA256:
            with urllib.request.urlopen(URL, timeout=90) as source, archive.open("wb") as out:
                shutil.copyfileobj(source, out)
    if digest(archive) != SHA256:
        raise ValueError("Streamline SDK checksum mismatch")
    with zipfile.ZipFile(archive) as sdk:
        for name in sdk.namelist():
            if name.startswith("include/") and name.endswith(".h"):
                sdk.extract(name, SDK)
        for name in RUNTIME:
            path = BIN / "streamline" / name
            data = sdk.read("bin/x64/" + name)
            if not path.exists() or path.read_bytes() != data:
                path.write_bytes(data)
    print("Streamline 2.14.16 verified and installed")


def package(version):
    if not re.fullmatch(r"[1-9][0-9]*\.[0-9]+", version):
        raise ValueError("Expected major.minor")
    output = ROOT / "out"
    output.mkdir(exist_ok=True)
    target = output / f"cemu-rtx-{version}-windows-x64.zip"
    tracked = subprocess.check_output(
        ["git", "ls-files", "-z", "bin/resources", "bin/gameProfiles/default"],
        cwd=ROOT, encoding="utf-8",
    ).strip("\0").split("\0")
    files = {name[4:]: ROOT / name for name in tracked}
    for name in ("license.txt", "nvngx_dlss.license.txt", "reflex.license.txt", "MFGUnlocker.license.txt"):
        files["streamline/" + name] = BIN / "streamline" / name
    unlocker = BIN / "streamline/MFGUnlocker.dll"
    if digest(unlocker) != "a9b1c01727fa72763bef8f604e44ec165ce1c98272de00719572b766a11cf28f":
        raise ValueError("MFG Unlocker 1.7.2 checksum mismatch")
    files["streamline/MFGUnlocker.dll"] = unlocker
    files["LICENSE.txt"] = ROOT / "LICENSE.txt"
    files["README.md"] = ROOT / "README.md"
    files["BotwMatch.txt"] = ROOT / "dist/BotwMatch.txt"
    files["portable/graphicPacks/BotwRTXLab/rules.txt"] = ROOT / "dist/BotwRTXLab/rules.txt"
    # Replace the executable last during an in-place update.
    files["Cemu.exe"] = BIN / "Cemu_release.exe"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, source in files.items():
            archive.write(source, f"CemuRTX_{version}/{name}")
    with zipfile.ZipFile(target) as archive:
        if archive.testzip() or "resources/es/cemu-rtx.mo" not in files:
            raise ValueError("Invalid release archive")
    target.with_suffix(".zip.sha256").write_text(f"{digest(target)}  {target.name}\n", encoding="ascii")
    print(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--prepare", action="store_true")
    action.add_argument("--package", metavar="VERSION")
    parser.add_argument("--sdk", type=Path, help="Use a local Streamline SDK archive")
    args = parser.parse_args()
    if args.prepare:
        prepare(args.sdk)
    else:
        package(args.package)
