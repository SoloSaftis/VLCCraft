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
assert budget(True, 1000000, 0, 0, False) == (78000, 320, "fallback")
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
select = module["select"]
pages = {
    "groups": "<tr><td>24TV_PREMIUM4</td><td>S90DD, S90D, Q80D</td></tr>",
    "uhd": '<h2 id="24TV_PREMIUM4-(UHD)">UHD</h2><table><tr><td>HEVC (H.265 - Main)</td><td>4096x2160</td><td>60</td><td>80</td></tr></table>',
    "cast": '<h3 id="google_tv_streamer">Google TV Streamer</h3><ul>HEVC Main and Main10 Profiles up to level 5.1</ul>',
    "google": "Ethernet (10/100/1,000 Mbps)",
    "onkyo": "TX-RZ70 Apple AirPlay",
}
with patch.dict(select.__globals__, page=pages.get):
    assert module["lookup"]("Samsung S90D OLED") == ("Samsung", None, 80, False)
    assert module["lookup"]("Samsung S90") is None
    assert module["lookup"]("Google TV Streamer") == ("Google", 1000, None, True)
    assert module["lookup"]("TX-RZ70") == ("Onkyo", None, None)
    assert select("127.0.0.1", "Q80D")[2:] == ("Samsung", 64000, 0, 80, 0)
    with patch.dict(pages, uhd=pages["uhd"].replace("Main)", "Main, Main10)")):
        assert select("::1", "Q80D")[-1] == 1
    with patch.dict(pages, groups=""):
        assert select("::1", "Samsung S90D")[3:] == (64000, 0, 80, 1)
        assert select("::1", "Samsung S90DX")[-1] == 0
    assert select("::1", "Unknown")[2:] == ("fallback", 78000, 0, 0, 0)
    with patch.dict(select.__globals__, check=lambda *_: (500000, 320, "measured")):
        assert select("::1", "Google TV Streamer")[3:] == (64000, 1000, 0, 1)
    with patch.dict(pages, cast=""), patch.dict(select.__globals__, check=lambda *_: (22000, 192, "measured")):
        assert select("::1", "Google TV Streamer")[3:] == (22000, 0, 0, 1)
    with patch.dict(select.__globals__, check=lambda *_: (0, 128, "measured")):
        assert select("::1", "Unknown") == (0, 128, "measured", 0, 0, 0, 0)
print("Device table and 4K headroom tests passed")
