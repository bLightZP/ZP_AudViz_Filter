"""Exercise install, upgrade, and uninstall using a private HKCU build on Windows."""
import ctypes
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
FIXTURE = rf"Software\Classes\CLSID\{PROFILE}"
CLASSES = rf"{FIXTURE}\CLSID"
USER_CLASSES = rf"{FIXTURE}\User\CLSID"
PRODUCT = rf"Software\ZPAudVizInstallerTests\{PROFILE}"
FILTER = "{E8DCDF26-7B71-4275-B4C7-22848D2BEB34}"
PAGE = "{78309286-3529-4658-8127-773263B316C1}"
CATEGORY = "{083863F1-70DE-11D0-BD40-00A0C911CE86}"
INSTANCE = rf"{CLASSES}\{CATEGORY}\Instance\{FILTER}"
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
    os.environ["LOCALAPPDATA"] = str(WORK / "profile")
    machine = WORK / "machine"
    machine.mkdir()
    os.environ["ProgramData"] = str(machine)
    library = machine / "ZP AudViz Effects"
    custom = library / PROFILE / "My preset.milk"
    hidden = library / "hidden-3494707201.off"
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
    for bits, view in VIEWS:
        # A stale developer registration shadows the machine-wide property page.
        key = rf"{USER_CLASSES}\{PAGE}\InprocServer32"
        with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, key, access=winreg.KEY_SET_VALUE | view) as server:
            winreg.SetValueEx(server, "", 0, winreg.REG_SZ, str(WORK / f"missing{bits}.dll"))
    run(setup, f"/D={DEST}")
    assert library.is_dir(), "Installer did not provision the shared library"
    # Inspect the actual ACL by SID, independent of Windows display language.
    security = ctypes.windll.advapi32
    size = ctypes.c_uint32()
    security.GetFileSecurityW(str(library), 4, None, 0, ctypes.byref(size))
    descriptor = ctypes.create_string_buffer(size.value)
    assert security.GetFileSecurityW(str(library), 4, descriptor, size, ctypes.byref(size))
    sddl = ctypes.c_wchar_p()
    assert security.ConvertSecurityDescriptorToStringSecurityDescriptorW(
        descriptor, 1, 4, ctypes.byref(sddl), None)
    try:
        assert "0x1301bf;;;BU" in sddl.value and "0x1200af;;;BU" in sddl.value, sddl.value
    finally:
        ctypes.windll.kernel32.LocalFree(sddl)
    custom.parent.mkdir()
    custom.write_bytes(b"[preset00]")
    hidden.touch()
    assert read(PRODUCT, "InstallLocation", VIEWS[0][1]) == str(DEST)
    for bits, view in VIEWS:
        arch = "x86" if bits == 32 else "x64"
        build = ROOT / f"out/{arch}-release"
        dll = DEST / f"ZPAudViz{bits}.dll"
        plugin = Path(f"Plugins/projectM/{arch}/ZPAudVizProjectM.dll")
        assert dll.read_bytes() == (build / "ZPAudViz.dll").read_bytes()
        assert (DEST / plugin).read_bytes() == (build / plugin).read_bytes()
        assert read(rf"{USER_CLASSES}\{PAGE}\InprocServer32", "", view) is None
        assert read(INSTANCE, "CLSID", view) == FILTER
        assert read(INSTANCE, "FriendlyName", view) == "ZP AudViz"
        data = read(INSTANCE, "FilterData", view)
        assert (int.from_bytes(data[:4], "little"), int.from_bytes(data[4:8], "little"),
                int.from_bytes(data[8:12], "little")) == (2, 0x200000, 3)
        manifest_classes = []
        for clsid, model in [(FILTER, "Both"), (PAGE, "Apartment")]:
            key = rf"{CLASSES}\{clsid}\InprocServer32"
            assert read(key, "", view) == str(dll)
            threading = read(key, "ThreadingModel", view)
            assert threading == model
            manifest_classes.append(f'<comClass clsid="{clsid}" threadingModel="{threading}"/>')
        manifest = DEST / f"test-{bits}.manifest"
        manifest.write_text('<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">'
                            '<assemblyIdentity type="win32" name="AudViz.SetupProbe" version="1.0.0.0"/>'
                            f'<file name="{dll.name}">' + "".join(manifest_classes) + '</file></assembly>', encoding="utf-8")
        try:
            subprocess.run([build / "audviz_tests.exe", dll, "registration-catalog", FIXTURE, manifest],
                           check=True, timeout=30)
        finally:
            manifest.unlink()
        subprocess.run([build / "audviz_tests.exe", dll, "property-page"], check=True, timeout=45)
    pack = DEST / "Plugins/projectM"
    assert sorted(p.name for p in (pack / "presets").iterdir()) == ["Memories of Green.milk", "Resonant Tide.milk"]
    assert len(list(effects.glob("*.hlsl"))) == 28  # Twenty-seven shipped scripts plus our personal script.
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
    live_key = rf"{USER_CLASSES}\{PAGE}\InprocServer32"
    with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, live_key, access=winreg.KEY_SET_VALUE | VIEWS[0][1]) as server:
        winreg.SetValueEx(server, "", 0, winreg.REG_SZ, str(DEST / "ZPAudViz32.dll"))
    order = library / "effect-order.bin"
    saved_order = bytes.fromhex("01 00 4d d0 01 00 00 00")  # Resonant Tide, then Stereo Ribbon
    order.write_bytes(saved_order)
    run(setup, "")  # An upgrade reuses the filter's own recorded location.
    assert read(live_key, "", VIEWS[0][1]) == str(DEST / "ZPAudViz32.dll"), "valid per-user override lost"
    assert order.read_bytes() == saved_order, "Upgrade changed the playback order"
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
    assert read(live_key, "", VIEWS[0][1]) is None, "dangling per-user registration after uninstall"
    assert {p for p in DEST.rglob("*") if p.is_file()} == set(keep + edited)
    assert all(file.read_bytes() == b"pre-existing file" for file in keep)
    for bits, view in VIEWS:
        assert read(INSTANCE, "CLSID", view) is None
        assert read(rf"{CLASSES}\{FILTER}\InprocServer32", "", view) is None
        assert read(replaced, "", view) == (other if bits == 32 else None)
    # Remove the isolated test views, including empty DirectShow category ancestors.
    def remove_fixture(key, view):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key, access=winreg.KEY_READ | view) as parent:
            children = [winreg.EnumKey(parent, i) for i in range(winreg.QueryInfoKey(parent)[0])]
        for child in children:
            remove_fixture(key + chr(92) + child, view)
        winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, key, view)
    for _, view in VIEWS:
        remove_fixture(FIXTURE, view)
    assert order.read_bytes() == saved_order, "Uninstall changed the playback order"
    assert custom.read_bytes() == b"[preset00]" and hidden.exists(), "Installer modified shared library"
    print(f"Verified isolated install, upgrade and uninstall in {WORK}")


if __name__ == "__main__":
    main()
