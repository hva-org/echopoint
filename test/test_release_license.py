"""Source package references must match the installed dependency version."""

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location(
    "release_license", Path(__file__).resolve().parents[1] / "scripts/build_release_license.py"
)
release_license = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release_license)


class SourceReferenceTest(unittest.TestCase):
    def test_registry_source_uses_installed_version(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary)
            (path / ".piopm").write_text(json.dumps({
                "name": "Arduino-wolfSSL", "version": "5.7.2",
                "spec": {"owner": "wolfssl", "uri": None},
            }))
            self.assertEqual(
                release_license.source_reference(path),
                "https://dl.registry.platformio.org/download/wolfssl/library/"
                "Arduino-wolfSSL/5.7.2/Arduino-wolfSSL-5.7.2.tar.gz",
            )

    def test_framework_source_preserves_exact_archive_url(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary)
            source_url = "https://example.org/core-3.3.11.tar.xz"
            (path / ".piopm").write_text(json.dumps({"spec": {"uri": source_url}}))
            self.assertEqual(release_license.source_reference(path), source_url)

    def test_missing_metadata_does_not_silently_omit_source(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaisesRegex(ValueError, "Missing source package metadata"):
                release_license.source_reference(Path(temporary))

    def test_sdk_mismatch_does_not_label_unrelated_sources_as_corresponding(self):
        with patch.object(release_license, "git", side_effect=["reader-sha", "pinned-sdk", "other-sdk"]):
            with self.assertRaisesRegex(ValueError, "SDK checkout differs"):
                release_license.build_license("default", "owner/reader", Path("packages"))

    def test_sdk_source_line_names_the_gitmodules_fork(self):
        # A pinned SDK commit may exist only in a fork, so the LICENSE must link that fork.
        answers = {
            ("rev-parse", "HEAD"): "reader-sha",
            ("rev-parse", "HEAD:freeink-sdk"): "sdk-sha",
            ("-C", "freeink-sdk", "rev-parse", "HEAD"): "sdk-sha",
            ("config", "-f", ".gitmodules", "submodule.freeink-sdk.url"): "https://github.com/fork-owner/freeink-sdk.git",
        }
        with patch.object(release_license, "git", side_effect=lambda *args: answers[args]):
            header = release_license.license_header("default", "owner/reader")
        self.assertIn("SDK source: https://github.com/fork-owner/freeink-sdk/tree/sdk-sha\n", header)


class BoardNoticeTest(unittest.TestCase):
    def test_plus_release_adds_the_epdiy_license_and_fork_notes(self):
        self.assertEqual(
            release_license.board_notices("metalio_eink4_plus-audiobook-gh_release"),
            ["libs/display/epdiy/LICENSE", "libs/display/epdiy/FREEINK.md"],
        )
        self.assertEqual(release_license.chip("metalio_eink4_plus-audiobook-gh_release"), "esp32s31")

    def test_eink4_release_links_no_epdiy(self):
        self.assertEqual(release_license.board_notices("metalio_eink4-audiobook-gh_release"), [])
        self.assertEqual(release_license.chip("metalio_eink4-audiobook-gh_release"), "esp32s3")


class IdfSourceTest(unittest.TestCase):
    def test_idf_link_follows_the_installed_framework(self):
        with tempfile.TemporaryDirectory() as temporary:
            libs = Path(temporary) / "framework-arduinoespressif32-libs"
            libs.mkdir()
            (libs / "package.json").write_text(json.dumps({"version": "6.1.0+sha.94639ab7251"}))
            self.assertEqual(
                release_license.idf_source_url(Path(temporary)),
                "https://github.com/espressif/esp-idf/tree/94639ab7251 (ESP-IDF 6.1.0)",
            )

    def test_idf_version_without_commit_is_an_error(self):
        with tempfile.TemporaryDirectory() as temporary:
            libs = Path(temporary) / "framework-arduinoespressif32-libs"
            libs.mkdir()
            (libs / "package.json").write_text(json.dumps({"version": "6.1.0"}))
            with self.assertRaisesRegex(ValueError, "No ESP-IDF commit"):
                release_license.idf_source_url(Path(temporary))

    def test_missing_idf_version_is_an_error(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaisesRegex(ValueError, "Missing ESP-IDF version"):
                release_license.idf_source_url(Path(temporary))


def write_libs(packages: Path, version: str, chips=("esp32s3",)) -> None:
    libs = packages / "framework-arduinoespressif32-libs"
    for name in chips:
        (libs / name).mkdir(parents=True)
    (libs / "package.json").write_text(json.dumps({"version": version}))


class IdfPackageTest(unittest.TestCase):
    def test_leftover_idf_package_of_another_platform_is_not_listed(self):
        with tempfile.TemporaryDirectory() as temporary:
            packages = Path(temporary)
            write_libs(packages, "6.1.0+sha.94639ab7251", ("esp32s31",))
            (packages / "framework-espidf").mkdir()
            (packages / "framework-espidf" / "version.txt").write_text("5.5.5\n")
            self.assertFalse(release_license.idf_package_matches(packages))

    def test_matching_idf_package_is_listed(self):
        with tempfile.TemporaryDirectory() as temporary:
            packages = Path(temporary)
            write_libs(packages, "5.5.5+sha.b774170ff46")
            (packages / "framework-espidf").mkdir()
            (packages / "framework-espidf" / "version.txt").write_text("5.5.5\n")
            self.assertTrue(release_license.idf_package_matches(packages))

    def test_libraries_without_the_boards_chip_are_an_error(self):
        with tempfile.TemporaryDirectory() as temporary:
            packages = Path(temporary)
            write_libs(packages, "5.5.5+sha.b774170ff46", ("esp32s3",))
            with self.assertRaisesRegex(ValueError, "no esp32s31"):
                release_license.check_libraries_chip("metalio_eink4_plus-audiobook-gh_release", packages)
            release_license.check_libraries_chip("metalio_eink4-audiobook-gh_release", packages)


class LgplLineTest(unittest.TestCase):
    def test_plus_header_names_epdiy_and_its_commit(self):
        answers = {
            ("config", "-f", "freeink-sdk/.gitmodules", "submodule.libs/display/epdiy.url"):
                "https://github.com/Free-Ink/epdiy.git",
            ("-C", "freeink-sdk", "rev-parse", "HEAD:libs/display/epdiy"): "epdiy-sha",
        }
        with patch.object(release_license, "git", side_effect=lambda *args: answers[args]):
            line = release_license.lgpl_library_line("metalio_eink4_plus-audiobook-gh_release")
        self.assertEqual(
            line, "The image also links EPDiy under LGPL-3.0: https://github.com/Free-Ink/epdiy/tree/epdiy-sha\n"
        )
        self.assertEqual(release_license.lgpl_library_line("metalio_eink4-audiobook-gh_release"), "")


if __name__ == "__main__":
    unittest.main()
