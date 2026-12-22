"""Verify the generated bundles against the released D-20 identity."""
import json
import plistlib
import re
import sys
from pathlib import Path

BUNDLE = "org.rolandmidi.d20emulator"
CLASSES = {
    "Audio Module Class": "ABCDEF019182FAEB526D696444747765",
    "Component Controller Class": "ABCDEF011234ABCD526D696444747765",
}


def check(manifest, *plists):
    # Steinberg's manifest permits trailing commas.
    data = json.loads(re.sub(r",\s*([}\]])", r"\1", manifest.read_text(encoding="utf-8-sig")))
    classes = data["Classes"]
    if len(classes) != 2 or {c["Category"]: c["CID"] for c in classes} != CLASSES:
        raise ValueError("D-20 VST3 processor/controller identity changed")
    if data["Factory Info"]["Vendor"] != "MIDI Vintage" or data["Name"] != "D-20 Emulator":
        raise ValueError("D-20 VST3 manufacturer or name changed")
    if plists:
        vst, au = [plistlib.loads(p.read_bytes()) for p in plists]
        if any(p["CFBundleIdentifier"] != BUNDLE for p in (vst, au)):
            raise ValueError("D-20 bundle ID changed")
        components = [(c["type"], c["subtype"], c["manufacturer"]) for c in au["AudioComponents"]]
        if components != [("aumu", "Dtwe", "Rmid")]:
            raise ValueError("D-20 Audio Unit identity changed")


if __name__ == "__main__":
    check(*map(Path, sys.argv[1:]))
