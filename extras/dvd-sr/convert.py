# SPDX-License-Identifier: LGPL-2.1-or-later
"""Convert PianoNic LiveActionSR to output-vector-major GPU constants."""
import hashlib
import json
from pathlib import Path
import sys

data = Path(sys.argv[1]).read_bytes()
revisions = {
    "0fe460d240295ff3bf8471b9901a4e12fd6e88348d6f6fe6af8578d0c8e7b17b": "Balanced",
    "33f754ab4bf0158a313e095179dfb0eb3b05ac98ffc339776a802b9496e151ee": "Quality",
}
variant = revisions.get(hashlib.sha256(data).hexdigest())
if not variant:
    raise ValueError("unexpected LiveActionSR revision")
filename = "liveaction_quality.h" if variant == "Quality" else "liveaction_weights.h"
layers = json.loads(data)["layers"][:7]
root = Path(__file__).resolve().parents[2] / "modules/video_output"
license_text = Path(__file__).with_name("LICENSE.LiveActionSR").read_text()
notice = f"/* Generated from LiveActionSR {variant} by extras/dvd-sr/convert.py\n" + license_text.strip() + "\n*/\n"
with (root / filename).open("w", newline="\n") as f:
    f.write(notice)
    for layer in layers:
        f.write("{\n")
        for group in range(0, layer["out"], 4):
            values = layer["bias"][group:group+4]
            for tap in range(9):
                for channel in range(layer["in"]):
                    for out in range(group, group+4):
                        values.append(layer["weights"][(out * layer["in"] + channel)*9 + tap])
            for i in range(0, len(values), 8):
                f.write("    " + ", ".join(f"{x:.9e}f" for x in values[i:i+8]) + ",\n")
        f.write("},\n")
