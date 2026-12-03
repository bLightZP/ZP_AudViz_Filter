"""Exercise install, upgrade, and uninstall using a private HKCU build on Windows."""
import os
from pathlib import Path
import subprocess
import time
import uuid
import winreg

ROOT = Path(__file__).resolve().parents[1]
PROFILE = "{" + str(uuid.uuid4()) + "}"
WORK = ROOT / "out" / "installer-test" / PROFILE
DEST = WORK / "install root"
CLASSES = rf"Software\Classes\CLSID\{PROFILE}"
PRODUCT = rf"Software\ZPAudVizInstallerTests\{PROFILE}"
FILTER = "{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}"
PAGE = "{78309286-3529-4658-8127-773263B316C1}"
VIEWS = [(32, winreg.KEY_WOW64_32KEY)]
if os.environ.get("ProgramFiles(x86)"):
    VIEWS.append((64, winreg.KEY_WOW64_64KEY))


def read(key, value, view):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key, access=winreg.KEY_READ | view) as handle:
            return winreg.QueryValueEx(handle, value)[0]
    except FileNotFoundError:
        return None


def run(exe, args, expected=0):
    # NSIS requires its raw /D= path to be last and unquoted.
    result = subprocess.run(f'"{exe}" /S {args}', cwd=WORK, timeout=60,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    assert result.returncode == expected, (exe, result.returncode, expected)


def main():
    makensis = Path(os.environ["ProgramFiles(x86)"]) / "NSIS/makensis.exe"
    WORK.mkdir(parents=True)
    subprocess.run([makensis, "/V2", "/DPRODUCT_VERSION=0.0.0", f"/DTEST_PROFILE={PROFILE}",
                    ROOT / "installer/ZPAudViz.nsi"], check=True)
    setup = WORK / "ZPAudViz-Test.exe"
    run(setup, "", expected=42)  # The fixture records the real default and refuses to install there.
    program_files = Path(os.environ.get("ProgramW6432", os.environ["ProgramFiles"]))
    proposed = (WORK / "proposed-directory.txt").read_text(encoding="utf-16")
    assert Path(proposed) == program_files / "ZP AudViz", proposed
    uninstall = DEST / "Uninstall-ZPAudViz.exe"
    effects = DEST / "VizEffects"
    effects.mkdir(parents=True)
    # A custom installation directory can already contain the user's files.
    keep = [DEST / "personal.txt", effects / "My effect.hlsl", effects / "VoltageArcade.hlsl"]
    for file in keep:
        file.write_bytes(b"pre-existing file")
    run(setup, f"/D={DEST}")
    assert read(PRODUCT, "InstallLocation", VIEWS[0][1]) == str(DEST)
    for bits, view in VIEWS:
        arch = "x86" if bits == 32 else "x64"
        build = ROOT / f"out/{arch}-release"
        dll = DEST / f"ZPAudViz{bits}.dll"
        plugin = Path(f"Plugins/projectM/{arch}/ZPAudVizProjectM.dll")
        assert dll.read_bytes() == (build / "ZPAudViz.dll").read_bytes()
        assert (DEST / plugin).read_bytes() == (build / plugin).read_bytes()
        for clsid, model in [(FILTER, "Both"), (PAGE, "Apartment")]:
            key = rf"{CLASSES}\{clsid}\InprocServer32"
            assert read(key, "", view) == str(dll)
            assert read(key, "ThreadingModel", view) == model
        subprocess.run([build / "audviz_tests.exe", dll, "property-page"], check=True, timeout=45)
    pack = DEST / "Plugins/projectM"
    assert sorted(p.name for p in (pack / "presets").iterdir()) == ["Memories of Green.milk", "Resonant Tide.milk"]
    assert len(list(effects.glob("*.hlsl"))) == 16  # Fifteen shipped scripts plus our personal script.
    for installed in effects.iterdir():
        if installed not in keep:
            assert installed.read_bytes() == (ROOT / "VizEffects" / installed.name).read_bytes(), installed.name
    original_license = ROOT / "plugins/projectM/Preset-Licenses.txt"
    assert (pack / original_license.name).read_bytes() == original_license.read_bytes()
    edited = [effects / "LiquidChrome.hlsl", pack / "presets/Resonant Tide.milk"]
    for file in edited:
        file.write_bytes(b"user edits")
    repair = effects / "BasaltChoir.hlsl"
    repair.unlink()
    run(setup, "")  # An upgrade reuses the filter's own recorded location.
    assert repair.read_bytes() == (ROOT / "VizEffects" / repair.name).read_bytes()
    assert all(file.read_bytes() == b"user edits" for file in edited)
    # Simulate a newer COM server taking ownership before uninstall.
    other = r"C:\different\ZPAudViz32.dll"
    replaced = rf"{CLASSES}\{PAGE}\InprocServer32"
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, replaced, access=winreg.KEY_SET_VALUE | VIEWS[0][1]) as key:
        winreg.SetValueEx(key, "", 0, winreg.REG_SZ, other)
    # NSIS relaunches the uninstaller from TEMP so it can delete its own installed executable.
    run(uninstall, "")
    deadline = time.monotonic() + 30
    while uninstall.exists() and time.monotonic() < deadline:
        time.sleep(0.1)
    assert read(PRODUCT, "InstallLocation", VIEWS[0][1]) is None
    assert {p for p in DEST.rglob("*") if p.is_file()} == set(keep + edited)
    assert all(file.read_bytes() == b"pre-existing file" for file in keep)
    for bits, view in VIEWS:
        assert read(rf"{CLASSES}\{FILTER}\InprocServer32", "", view) is None
        assert read(replaced, "", view) == (other if bits == 32 else None)
    # Only empty fixture keys and the simulated replacement remain.
    winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, replaced, VIEWS[0][1])
    winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, rf"{CLASSES}\{PAGE}", VIEWS[0][1])
    for _, view in VIEWS:
        winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, CLASSES, view)
    print(f"Verified isolated install, upgrade and uninstall in {WORK}")


if __name__ == "__main__":
    main()
