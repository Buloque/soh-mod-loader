"""Zip packages that must load or be rejected.

    cmake --build build --config Release --target package_loader_harness
    python tests/test_package_loader.py build/Release/package_loader_harness.exe

Everything is written inside a temporary folder, including the files the bad zips try to place outside the cache.
"""
import pathlib
import subprocess
import sys
import tempfile
import zipfile


def run_package(harness, entries, backslashes=False, zip_name="test.zip"):
    """Loads one package; returns (plugins found, True if anything was written outside the cache)."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
        root = pathlib.Path(temporary).resolve()
        game = root / "game"
        (game / "mods").mkdir(parents=True)
        outside = root / "outside.txt"
        rooted = outside.as_posix()[len(outside.drive):]  # "/Users/.../outside.txt"
        names = [name.replace("{rooted}", rooted).replace("{drive}", outside.drive) for name in entries]
        package = game / "mods" / zip_name
        with zipfile.ZipFile(package, "w") as archive:
            for name in names:
                archive.writestr(zipfile.ZipInfo(name), b"" if name.endswith("/") else b"data")
        if backslashes:
            data = package.read_bytes()
            for name in names:
                data = data.replace(name.encode(), name.replace("/", "\\").encode())
            package.write_bytes(data)
        result = subprocess.run([harness, str(game)], capture_output=True, encoding="utf-8", errors="replace")
        if result.returncode:
            return [f"crash {result.returncode:#x}"], False
        plugins = [line[7:] for line in result.stdout.splitlines() if line.startswith("plugin ")]
        cache = game / ".soh-mod-loader"
        expected = {game, game / "mods", package, cache}
        escaped = any(path not in expected and cache not in path.parents for path in root.rglob("*"))
        return plugins, escaped


DLL = "plugins/a.dll"
CASES = [
    # name, entries, loads, backslashes
    ("files only", [DLL, "readme.txt"], True, False),
    ("directory entries", ["plugins/", DLL, "docs/", "docs/a.txt"], True, False),
    ("directory entries with backslash", ["plugins/", DLL], True, True),
    ("rooted with slash", [DLL, "{rooted}"], False, False),
    ("rooted with backslash", [DLL, "{rooted}"], False, True),
    ("drive absolute", [DLL, "{drive}{rooted}"], False, False),
    ("parent folder", [DLL, "../../../../outside.txt"], False, False),
    ("parent folder with backslash", [DLL, "../../../../outside.txt"], False, True),
    ("drive relative", [DLL, "{drive}outside.txt"], False, False),
    ("dots and space", [DLL, ".. /.. /outside.txt"], False, False),
    ("root directory entry", [DLL, "/"], False, False),
    ("parent directory entry", [DLL, "../"], False, False),
    ("names outside the ANSI page", ["plugins/", DLL, "docs/\u8aac\u660e.txt", "readme \U0001f600.txt"], True, False),
    ("decomposed accents", [DLL, "instruc\u0327a\u0303o.txt"], True, False),
    ("trailing dot or space", [DLL, "docs/notes.", "docs/other ", "v1./readme.txt"], True, False),
]


def main():
    harness = str(pathlib.Path(sys.argv[1]).resolve())
    failures = 0
    for name, entries, loads, backslashes in CASES:
        plugins, escaped = run_package(harness, entries, backslashes)
        passed = plugins == (["a.dll"] if loads else []) and not escaped
        failures += not passed
        print("PASS" if passed else "FAIL", name, "" if passed else f"(plugins={plugins}, escaped={escaped})")
    plugins, escaped = run_package(harness, [DLL], zip_name="mod \u8aac\u660e \U0001f600.zip")
    passed = plugins == ["a.dll"] and not escaped
    failures += not passed
    print("PASS" if passed else "FAIL", "zip name outside the ANSI page", "" if passed else f"(plugins={plugins})")
    print(f"{len(CASES) + 1 - failures}/{len(CASES) + 1} passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
