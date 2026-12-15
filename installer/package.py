"""Packs a finished build for sharing, into ../dist.

    python installer/package.py            (run build.cmd first)

Makes the program zip, the source zip that the GPL asks for, and, when Inno Setup 6 is installed,
the setup program. Nothing from this PC's settings, presets or downloaded tones is picked up.
"""
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = ROOT.parent                                  # holds stompbox-rack and sonobus
JUCE = CODE / "sonobus" / "deps" / "juce"
ASIO = CODE / "sonobus" / "ASIO-SDK_2.3.4_2025-10-15" / "ASIOSDK"
NAM = ROOT / "third_party" / "NeuralAmpModelerCore"
EIGEN = ROOT / "third_party" / "eigen"
WEBVIEW = ROOT / "third_party" / "webview2"

VERSION = re.search(r"project\(StompboxRack VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text("utf-8")).group(1)
BUILT = ROOT / "build" / "StompboxRack_artefacts" / "Release"
STAGE = ROOT / "build" / "stage"
DIST = ROOT / "dist"


def text(path):
    return path.read_text("utf-8", errors="replace")


def third_party():
    sections = [
        ("JUCE (used under the GPL, version 3)", JUCE / "LICENSE.md"),
        ("Steinberg ASIO SDK (used under the GPL, version 3)", ASIO / "LICENSE.txt"),
        ("NeuralAmpModelerCore (MIT)", NAM / "LICENSE"),
        ("Eigen (MPL 2.0)", EIGEN / "COPYING.MPL2"),
        ("Microsoft Edge WebView2 SDK", WEBVIEW / "LICENSE.txt"),
    ]
    out = ["Stompbox Rack includes the following.",
           "The VST3 SDK that comes with JUCE is used under the GPL, version 3.",
           "JSON for Modern C++ by Niels Lohmann is used under the MIT licence (notice in its source)."]
    for title, path in sections:
        out += ["", "=" * 78, title, "=" * 78, "", text(path).strip()]
    return "\n".join(out) + "\n"


def stage():
    exe = BUILT / "Standalone" / "Stompbox Rack.exe"
    vst = BUILT / "VST3" / "Stompbox Rack.vst3"
    for needed in (exe, vst):
        if not needed.exists():
            sys.exit(f"Missing {needed}. Run build.cmd first.")
    shutil.rmtree(STAGE, ignore_errors=True)
    STAGE.mkdir(parents=True)
    shutil.copy2(exe, STAGE / exe.name)
    shutil.copytree(vst, STAGE / vst.name)
    # Notepad-friendly line endings
    for name, body in (("README.txt", text(ROOT / "installer" / "README.txt")),
                       ("LICENSE.txt", text(CODE / "sonobus" / "LICENSE")),
                       ("THIRD-PARTY.txt", third_party())):
        (STAGE / name).write_text(body, "utf-8", newline="\r\n")


def files_under(folder):
    for base, folders, names in os.walk(folder):
        folders[:] = [f for f in folders if f not in ("__pycache__", ".git")]
        for name in names:
            yield Path(base) / name


def program_zip():
    target = DIST / f"StompboxRack-{VERSION}-windows.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for path in files_under(STAGE):
            z.write(path, Path(f"StompboxRack-{VERSION}") / path.relative_to(STAGE))
    return target


def source_zip():
    """Everything needed to build it again, laid out so the default paths still work."""
    wanted = [ROOT / n for n in ("CMakeLists.txt", "README.md", "build.cmd", "dsp-test.cmd",
                                 "plugin", "src", "tests", "installer")]
    wanted += [NAM / n for n in ("LICENSE", "NAM", "Dependencies/nlohmann", "example_models")]
    wanted += [EIGEN / "Eigen", EIGEN / "unsupported" / "Eigen"] + sorted(EIGEN.glob("COPYING*"))
    wanted += [WEBVIEW / "LICENSE.txt", WEBVIEW / "NOTICE.txt", WEBVIEW / "build" / "native"]
    wanted += [JUCE / n for n in ("CMakeLists.txt", "LICENSE.md", "modules", "extras/Build")]
    wanted += [ASIO / "LICENSE.txt", ASIO / "common"]

    target = DIST / f"StompboxRack-{VERSION}-source.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for item in wanted:
            if not item.exists():
                sys.exit(f"Missing source: {item}")
            for path in ([item] if item.is_file() else files_under(item)):
                z.write(path, Path(f"StompboxRack-{VERSION}-source") / path.relative_to(CODE))
        z.writestr(f"StompboxRack-{VERSION}-source/LICENSE.txt", text(CODE / "sonobus" / "LICENSE"))
    return target


def installer():
    places = [os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles"),
              os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs")]
    compiler = next((c for c in (Path(p) / "Inno Setup 6" / "ISCC.exe" for p in places if p) if c.exists()), None)
    if compiler is None:
        print("Inno Setup 6 is not installed, so no setup program was made.")
        return None
    subprocess.run([str(compiler), "/Qp", f"/DAppVersion={VERSION}", str(ROOT / "installer" / "StompboxRack.iss")],
                   check=True)
    return DIST / f"StompboxRack-{VERSION}-setup.exe"


if __name__ == "__main__":
    DIST.mkdir(exist_ok=True)
    stage()
    for made in (program_zip(), source_zip(), installer()):
        if made:
            print(f"{made.relative_to(ROOT)}  {made.stat().st_size / 1e6:.1f} MB")
