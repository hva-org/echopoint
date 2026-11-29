#!/usr/bin/env python3
"""Collect source references and original notices for a firmware release."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import subprocess


PROJECT_DIR = Path(__file__).resolve().parent.parent
LIBRARY_NOTICES = {
    "Arduino-wolfSSL": ("LICENSING", "COPYING"),
    "ArduinoJson": ("LICENSE.txt",),
    "JPEGDEC": ("LICENSE",),
    "NimBLE-Arduino": ("LICENSE", "NOTICE"),
    "PNGdec": ("LICENSE",),
    "QRCode": ("LICENSE.txt",),
    "SdFat": ("LICENSE.md",),
    "WebSockets": ("LICENSE",),
}
# Vendored audio and speech libraries that the release build links.
VENDORED_NOTICES = {
    "lib/faad2": ("COPYING", "README"),
    "lib/minimp3": ("LICENSE",),
    "lib/sonic": ("LICENSE",),
    "lib/vtts": ("LICENSE", "NOTICE"),
}
# SDK libraries that only some boards link, by environment name prefix.
BOARD_NOTICES = {
    "metalio_eink4_plus": ("libs/display/epdiy", ("LICENSE", "FREEINK.md")),
}
# Board-only notices kept in this repository, in licenses/<prefix>/.
BOARD_LICENSE_DIRS = ("metalio_eink4_plus",)
# An LGPL library in the SDK that a board links, named in the LICENSE header.
BOARD_LGPL_LIBRARY = {"metalio_eink4_plus": ("EPDiy", "libs/display/epdiy")}


def git(*args: str) -> str:
    return subprocess.check_output(
        ["git", *args], cwd=PROJECT_DIR, text=True
    ).strip()


def sdk_source_url() -> str:
    # The pinned SDK commit may exist only in the fork that .gitmodules names.
    return git("config", "-f", ".gitmodules", "submodule.freeink-sdk.url").removesuffix(".git")


def chip(environment: str) -> str:
    return "esp32s31" if environment.startswith("metalio_eink4_plus") else "esp32s3"


def board_notices(environment: str) -> list[str]:
    """SDK files, relative to freeink-sdk, that the environment's board adds."""
    return [
        f"{directory}/{filename}"
        for prefix, (directory, filenames) in BOARD_NOTICES.items()
        if environment.startswith(prefix)
        for filename in filenames
    ]


def idf_build(packages_dir: Path) -> tuple[str, str]:
    """The ESP-IDF version and commit the installed Arduino libraries were built from."""
    # For example "6.1.0+sha.94639ab7251". framework-espidf does not follow the board's platform.
    package = packages_dir / "framework-arduinoespressif32-libs" / "package.json"
    if not package.is_file():
        raise ValueError(f"Missing ESP-IDF version: {package}")
    version, _, commit = json.loads(package.read_text(encoding="utf-8"))["version"].partition("+sha.")
    if not commit:
        raise ValueError(f"No ESP-IDF commit in {package}: {version}")
    return version, commit


def idf_source_url(packages_dir: Path) -> str:
    version, commit = idf_build(packages_dir)
    return f"https://github.com/espressif/esp-idf/tree/{commit} (ESP-IDF {version})"


def idf_package_matches(packages_dir: Path) -> bool:
    """Whether framework-espidf is the ESP-IDF the libraries were built from (a leftover of
    another platform is not)."""
    version_file = packages_dir / "framework-espidf" / "version.txt"
    return version_file.is_file() and version_file.read_text().strip() == idf_build(packages_dir)[0]


def check_libraries_chip(environment: str, packages_dir: Path) -> None:
    # A core directory shared by two platforms can hold the other board's libraries.
    if not (packages_dir / "framework-arduinoespressif32-libs" / chip(environment)).is_dir():
        raise ValueError(f"The installed Arduino libraries have no {chip(environment)}: run pio pkg install -e {environment}")


def lgpl_library_line(environment: str) -> str:
    for prefix, (name, path) in BOARD_LGPL_LIBRARY.items():
        if environment.startswith(prefix):
            url = git("config", "-f", "freeink-sdk/.gitmodules", f"submodule.{path}.url").removesuffix(".git")
            revision = git("-C", "freeink-sdk", "rev-parse", f"HEAD:{path}")
            return f"The image also links {name} under LGPL-3.0: {url}/tree/{revision}\n"
    return ""


def section(title: str, body: str) -> str:
    return f"\n{'=' * 72}\n{title}\n{'=' * 72}\n\n{body.rstrip()}\n"


def source_reference(directory: Path) -> str:
    metadata_path = directory / ".piopm"
    if metadata_path.is_file():
        metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
        spec = metadata["spec"]
        if spec.get("uri"):
            return spec["uri"]
        owner = spec["owner"]
        name = metadata["name"]
        version = metadata["version"]
        return (
            f"https://dl.registry.platformio.org/download/{owner}/library/"
            f"{name}/{version}/{name}-{version}.tar.gz"
        )
    # Git dependencies keep their exact URL and revision in platformio.ini.
    if directory.name == "JPEGDEC":
        return "See the JPEGDEC URL and commit in platformio.ini."
    raise ValueError(f"Missing source package metadata: {directory}")


def license_header(environment: str, repository: str) -> str:
    revision = git("rev-parse", "HEAD")
    sdk_revision = git("rev-parse", "HEAD:freeink-sdk")
    if git("-C", "freeink-sdk", "rev-parse", "HEAD") != sdk_revision:
        raise ValueError("The SDK checkout differs from the recorded source revision.")
    sdk_url = sdk_source_url()
    source_url = f"https://github.com/{repository}"
    return (
        "EchoPoint firmware licenses\n\n"
        "EchoPoint is a fork of CrossPoint Reader.\n"
        "Original CrossPoint code uses MIT, except where a file states other terms.\n"
        "Third-party code and assets keep their own licenses.\n"
        "The combined firmware executable uses GPLv3 because it includes wolfSSL.\n"
        f"{lgpl_library_line(environment)}\n"
        f"Firmware source revision: {revision}\n"
        f"Notice collection environment: {environment}\n"
        f"Source archive: {source_url}/archive/{revision}.tar.gz\n"
        f"Source and patches: {source_url}/tree/{revision}\n"
        f"SDK source: {sdk_url}/tree/{sdk_revision}\n"
        f"Build instructions: {source_url}/blob/{revision}/licenses/README.md\n\n"
        "GitHub's source archive omits SDK contents and downloaded libraries.\n"
        "Use the SDK revision and library source packages listed in this file.\n"
        "platformio.ini selects the platform, flags, and dependency patch scripts.\n"
    )


def build_license(environment: str, repository: str, packages_dir: Path) -> str:
    text = license_header(environment, repository)
    text += section("CrossPoint MIT license", (PROJECT_DIR / "LICENSE").read_text())
    for path in sorted((PROJECT_DIR / "licenses").iterdir()):
        if path.is_file():
            text += section(f"licenses/{path.name}", path.read_text(encoding="utf-8"))
    for prefix in BOARD_LICENSE_DIRS:
        if environment.startswith(prefix):
            for path in sorted((PROJECT_DIR / "licenses" / prefix).iterdir()):
                text += section(f"licenses/{prefix}/{path.name}", path.read_text(encoding="utf-8"))
    for directory, filenames in VENDORED_NOTICES.items():
        for filename in filenames:
            notice = (PROJECT_DIR / directory / filename).read_text(encoding="utf-8")
            text += section(f"{directory}/{filename}", notice)

    dependencies = PROJECT_DIR / ".pio" / "libdeps" / environment
    dependency_sources = []
    for name, filenames in LIBRARY_NOTICES.items():
        directory = dependencies / name
        dependency_sources.extend(
            path for path in (directory / "src").rglob("*")
            if path.suffix in {".h", ".c", ".cpp"}
        )
        text += section(f"{name}: source package", source_reference(directory))
        for filename in filenames:
            text += section(
                f"{name}/{filename}",
                (directory / filename).read_text(encoding="utf-8-sig"),
            )
        for path in sorted(directory.rglob("*")):
            if path.is_file() and path.name.upper() in {"LICENSE", "NOTICE", "COPYING"}:
                if path.parent != directory:
                    text += section(f"{name}/{path.relative_to(directory)}", path.read_text())

    check_libraries_chip(environment, packages_dir)
    framework = packages_dir / "framework-arduinoespressif32"
    text += section("Arduino-ESP32: source package", source_reference(framework))
    if idf_package_matches(packages_dir):
        text += section("ESP-IDF: source package", source_reference(packages_dir / "framework-espidf"))
    text += section(
        "ESP-IDF source",
        f"{idf_source_url(packages_dir)}\n"
        "Some platform libraries arrive as binaries. Their source obligations remain open.\n"
        "See licenses/README.md for the remaining license questions.",
    )

    sdk = PROJECT_DIR / "freeink-sdk"
    for filename in (
        "LICENSE", "NOTICE", "libs/assets/Icons/lucide/LICENSE",
        "libs/font/FreeInkFont/third_party/freetype/LICENSE.TXT",
        "libs/font/FreeInkFont/third_party/freetype/FTL.TXT",
        *board_notices(environment),
    ):
        text += section(f"FreeInk SDK/{filename}", (sdk / filename).read_text())
    text += section(
        "FreeType credit",
        "This software is based in part on the work of the FreeType Team.",
    )

    # Preserve notices that vendored libraries keep in source comments.
    paths = [
        *PROJECT_DIR.glob("lib/expat/*.[ch]"),
        *PROJECT_DIR.glob("lib/miniz/third_party/*.[ch]"),
        *PROJECT_DIR.glob("lib/uzlib/src/*.[ch]"),
        *PROJECT_DIR.glob("lib/sonic/*.[ch]"),
        sdk / "libs/font/FreeInkFont/third_party/stb/stb_truetype.h",
        sdk / "libs/font/FreeInkFont/third_party/freetype/src/base/fthash.c",
        sdk / "libs/font/FreeInkFont/third_party/freetype/include/freetype/internal/fthash.h",
        *framework.glob("cores/esp32/**/*.[ch]"),
        *framework.glob("cores/esp32/**/*.cpp"),
        *dependency_sources,
    ]
    tinyusb = (
        packages_dir / "framework-arduinoespressif32-libs" / chip(environment)
        / "include/arduino_tinyusb/tinyusb/src/tusb.h"
    )
    if tinyusb.is_file():
        paths.append(tinyusb)
    for name in (
        "AsyncUDP", "DNSServer", "ESPmDNS", "Ethernet", "FS", "Hash", "Network",
        "NetworkClientSecure", "Preferences", "SPI", "WebServer", "WiFi", "Wire",
    ):
        paths.extend((framework / "libraries" / name / "src").rglob("*.h"))
        paths.extend((framework / "libraries" / name / "src").rglob("*.cpp"))
    notices = set()
    for path in sorted(paths):
        source = path.read_text(encoding="utf-8")
        for match in re.finditer(r"/\*.*?\*/", source, re.DOTALL):
            notice = match.group()
            if re.search(r"copyright|permission is|ALTERNATIVE [AB]", notice, re.IGNORECASE):
                if notice not in notices:
                    if path.is_relative_to(framework):
                        label = Path("Arduino-ESP32") / path.relative_to(framework)
                    elif path.is_relative_to(packages_dir):
                        label = path.relative_to(packages_dir)
                    else:
                        label = path.relative_to(PROJECT_DIR)
                    text += section(str(label), notice)
                    notices.add(notice)
    return text


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--env", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--packages-dir", type=Path,
        default=Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "packages",
    )
    parser.add_argument(
        "--repository",
        default=os.environ.get("GITHUB_REPOSITORY", "hva-org/echopoint"),
    )
    args = parser.parse_args()
    text = build_license(args.env, args.repository, args.packages_dir)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(text, encoding="utf-8")


if __name__ == "__main__":
    main()
