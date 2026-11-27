#!/usr/bin/env python3
"""Sets the LIVI options WRX needs in ~/.config/LIVI/config.json.

Run with LIVI stopped (it rewrites its config on exit):
    python3 livi-config.py

- projectionWidth/Height/Fps: what LIVI asks the phone for. 800x480 is the
  car screen, so the picture is never scaled. 30 fps: the USB camera link
  carries about 17-21 fps at 800x480, so 60 would only cost decoding.
- mainScreenWidth/Height: LIVI's own window size.
- kiosk.main: full screen without window decorations (no title bar in the
  picture sent to the head unit).
"""
import json
import os

path = os.path.expanduser("~/.config/LIVI/config.json")
config = json.load(open(path)) if os.path.exists(path) else {}
config.update({
    "projectionWidth": 800,
    "projectionHeight": 480,
    "projectionFps": 30,
    "mainScreenWidth": 800,
    "mainScreenHeight": 480,
})
config.setdefault("kiosk", {})["main"] = True
os.makedirs(os.path.dirname(path), exist_ok=True)
json.dump(config, open(path, "w"), indent=2)
print("LIVI config: 800x480 projection at 30 fps, kiosk on")
