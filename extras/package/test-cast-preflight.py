# SPDX-License-Identifier: LGPL-2.1-or-later
from pathlib import Path
import runpy
from unittest.mock import patch
import os

module = runpy.run_path(str(Path(__file__).with_name("cast-preflight")))
budget = module["budget"]
check = module["check"]
assert budget(True, 1000000, 900000, 0, False) == (500000, 320, "measured")
assert budget(False, 1000000, 900000, 0, False)[0] == 200000
assert budget(True, 100000, 800000, 0, False)[0] == 78000
assert budget(True, 1000000, 0, 0, False) == (50000, 320, "fallback")
assert budget(False, 0, 0, 300000, False) == (78000, 320, "estimated")
assert budget(False, 0, 0, 300000, True) == (38000, 320, "estimated-loss")
assert budget(False, 0, 900, 0, False)[1] == 192
assert budget(False, 0, 400, 0, False)[1] == 128
assert check("::1", "")[2] == "fallback"
calls = []
def query(args, timeout):
    calls.append(args[0])
    if args[0].endswith("iperf3"):
        return '{"end":{"sum_received":{"bits_per_second":700000000}}}'
    if "tcp_metrics" in args:
        return "192.0.2.1 age 90.0sec cwnd 10 rtt 2000us fo_mss 1400"
    return ""

with patch.dict(check.__globals__, run=query), patch.dict(os.environ, VLCCRAFT_IPERF3_RECEIVERS="192.0.2.1"):
    assert check("192.0.2.2", "TV") == (42800, 320, "estimated")
    assert "/usr/bin/iperf3" not in calls
    assert check("192.0.2.1", "Living Room TV (Google TV Streamer)") == (500000, 320, "measured")
    assert check("192.0.2.1", "S90D")[0] == 200000
print("Cast preflight tests passed")
