"""Build the ASI in a VS developer shell and package an Amethyst override."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[2]
PLUGIN = "RedemptionEditor.asi"


def package(binary, target):
    if binary.name != PLUGIN:
        raise ValueError(f"Expected {PLUGIN}")
    data = binary.read_bytes()
    if len(data) < 64 or data[:2] != b"MZ":
        raise ValueError("Missing Windows executable header")
    pe = struct.unpack_from("<I", data, 60)[0]
    if (pe < 64 or pe + 26 > len(data) or data[pe:pe+6] != b"PE\0\0\x64\x86"
            or not struct.unpack_from("<H", data, pe+22)[0] & 0x2000
            or data[pe+24:pe+26] != b"\x0b\x02"):
        raise ValueError("Expected an x64 PE32+ DLL")
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as scratch:
        tmp = Path(scratch) / "override.zip"
        with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr(PLUGIN, data)
        with zipfile.ZipFile(tmp) as z:
            if z.namelist() != [PLUGIN] or z.read(PLUGIN) != data:
                raise ValueError("Archive verification failed")
        tmp.replace(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package-only", type=Path, metavar="ASI",
                        help="skip compilation and use an explicitly selected binary")
    args = parser.parse_args()
    binary = args.package_only
    if binary is None:
        if not shutil.which("msbuild"):
            parser.error("Run in a Visual Studio 2022 Developer Command Prompt")
        if not (ROOT / "external/reshade/deps/minhook/include/MinHook.h").is_file():
            parser.error("Run git submodule update --init external/reshade first")
        subprocess.run(["msbuild", "ReplayProbe.vcxproj", "/m", "/t:Rebuild",
                        "/p:Configuration=Release", "/p:Platform=x64",
                        "/p:DeployAfterBuild=false", "/p:RedemptionDeploy=false"],
                       cwd=ROOT, check=True)
        binary = ROOT / "bin/Release" / PLUGIN
    target = ROOT / "bin/Release/RedemptionEditor-Proton-Override.zip"
    package(binary, target)
    print(target)


if __name__ == "__main__":
    main()
