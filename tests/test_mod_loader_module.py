"""The module "aao" of the Flame Mod Loader (mod-loader) keeps up with AAO's version of Flame. Nothing is built.

AAO's standalone build calls AAO from files of Flame; the module makes the same calls from events of the loader. A call
that is added to Flame and forgotten in the module would leave the module package without a part of AAO, silently.
"""

import json
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "mod-loader"
FLAME = ROOT / "Flame"


def read(path):
    return path.read_text(encoding="utf-8")


def without_comments(text):
    return "\n".join(re.sub(r"//.*", "", line) for line in text.splitlines())


def manifest():
    text = "\n".join(line for line in read(MODULE / "MODULE_SOURCES.psd1").splitlines() if not line.lstrip().startswith("#"))
    cut = re.findall(r"File = '([^']+)';?\s+First = '([^']+)'", text)
    reasons = re.search(r"NotInModule = @\{(.*?)\n    \}", text, re.S).group(1)
    return cut, re.findall(r"^\s+'([^']+)'\s+=", reasons, re.M)


def cut_function(name, first):
    lines = read(FLAME / "src" / name.replace("\\", "/")).splitlines()
    start = lines.index(first)
    return "\n".join(lines[start:lines.index("}", start) + 1])


class ModuleKeepsUp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.patch = subprocess.run(["git", "-C", str(FLAME), "diff", "-U0", "HEAD", "--", "src"], check=True,
                                       capture_output=True, text=True, encoding="utf-8").stdout
        except (OSError, subprocess.CalledProcessError) as error:
            raise unittest.SkipTest(f"Git cannot read the Flame checkout: {error}")
        cls.cut, cls.left_out = manifest()
        cls.module = without_comments(read(MODULE / "module.cpp"))

    def test_every_call_of_aao_in_flame_has_its_place(self):
        replaced = without_comments("\n".join(cut_function(*one) for one in self.cut))
        added = without_comments("\n".join(line[1:] for line in self.patch.splitlines()
                                           if line.startswith("+") and not line.startswith("+++")))
        calls = set(re.findall(r"\baao::((?:\w+::)*\w+)", added))
        self.assertGreater(len(calls), 100, "the calls of AAO in its version of Flame were not found")
        missing = sorted(call for call in calls
                         if not re.search(rf"\baao::{re.escape(call)}\b", self.module + replaced)
                         and not any(call.startswith(prefix) for prefix in self.left_out))
        self.assertEqual(missing, [], "calls of AAO in Flame that the module neither makes nor names as left out")

    def test_nothing_is_named_as_left_out_that_is_gone(self):
        calls = set(re.findall(r"\baao::((?:\w+::)*\w+)", self.patch))
        for prefix in self.left_out:
            self.assertTrue(any(call.startswith(prefix) for call in calls), prefix)

    def test_the_replaced_functions_are_claimed(self):
        self.assertEqual(len(self.cut), 4)
        for name, first in self.cut:
            function = re.search(r"dk2::(?:\w+::)?(\w+)\(", first).group(1)
            self.assertRegex(self.module, rf'/EXPORT:\?{function}@', f"{function} of {name}")

    def test_the_lobby_has_the_same_controls(self):
        """The buttons AAO adds to the Skirmish window, field by field where they are placed."""
        window = read(FLAME / "src/dk2/gui/main/single_player/win_skirmish.cpp")
        for control, place in (("teamHeader", "548, 460, 408, 80"), ("colourButton", "64, 892, 660, 108")):
            for text in (window, self.module):
                at = text.index(f"aao::lobby::{control}")
                self.assertIn(place, " ".join(text[at:at + 420].split()), control)
        tops = [int(top) for top in re.findall(r"548, (\d+), 408, 75, 0, 0, 408, 75", window)]
        self.assertEqual(tops, [536 + 75 * item for item in range(5)])
        self.assertIn("548, int16_t(536 + 75 * item), 408, 75", self.module)

    def test_the_loader_is_pinned(self):
        loader = json.loads(read(MODULE / "loader.json"))
        self.assertRegex(loader["developer_kit_sha256"], r"^[0-9a-f]{64}$")
        self.assertIn(loader["version"], loader["developer_kit"])
        self.assertTrue(loader["url"].endswith("/v" + loader["version"] + "/" + loader["developer_kit"]))
        mod = read(MODULE / "package/mod.json")
        self.assertIn('"version": "@AAO_VERSION@"', mod)
        self.assertIn('"loader": "@LOADER_VERSION@"', mod)

    def test_both_builds_have_one_source(self):
        """The player's files are the one thing the module's build reads elsewhere."""
        for path in sorted((ROOT / "src").glob("*")):
            if path.is_file():
                self.assertEqual(read(path).count("AAO_FLAME_MODULE"), 2 if path.name == "native_keeper.cpp" else 0, path.name)
        self.assertFalse(list(MODULE.glob("**/*.patch")), "the module is built from AAO's sources as they are")

    def test_a_release_needs_both_packages(self):
        release = read(ROOT / "tools/Build-Release.ps1")
        self.assertIn("'Build-ModLoaderPackage.ps1') @moduleArguments", release)
        self.assertNotIn("SkipSourceCheck", release, "a release never skips the comparison of the sources")
        self.assertIn("Add-Check 'the package for the Flame Mod Loader' $moduleReady", release)
        self.assertLess(release.index("Remove-Item -LiteralPath $releaseSums"), release.index("$moduleOutput = "))
        self.assertGreater(release.index("WriteAllText($releaseSums"), release.index("if ($failedCount) {"))
        snapshot = read(ROOT / "tools/release/Build-SourceSnapshot.ps1")
        self.assertIn("foreach ($required in $archive, $moduleArchive, $releaseSums, $notices)", snapshot)


if __name__ == "__main__":
    unittest.main()