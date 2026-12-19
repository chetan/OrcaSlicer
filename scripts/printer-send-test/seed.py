"""Generate only synthetic settings for a disposable, network-isolated container."""

import json
import os
import shutil
from pathlib import Path

root = Path("/config/.config/OrcaSlicer")
user = root / "user" / "default" / "machine"
user.mkdir(parents=True, exist_ok=True)
name = "Loopback Centauri"
filament = "Elegoo PLA @ECC"
(root / "OrcaSlicer.conf").write_text(
    json.dumps(
        {
            "app": {
                "remote_api_enabled": True,
                "remote_api_allow_sensitive": True,
                "remote_api_notify": False,
                "remote_api_bind_lan": False,
                "installed_networking": False,
                "version": "2.5.4.0",
                "enable_presets_update": False,
                "check_stable_update_only": False,
                "remote_api_token": "isolated-offline-test",
            },
            "firstguide": {"finish": True},
            "models": [
                {
                    "model": "Elegoo Centauri Carbon",
                    "nozzle_diameter": "0.4",
                    "vendor": "Elegoo",
                }
            ],
            "filaments": [filament],
            "presets": {"machine": name, "filaments": [filament]},
            "orca_presets": [
                {
                    "machine": name,
                    "filament": filament,
                    "process": "0.20mm Standard @Elegoo CC 0.4 nozzle",
                }
            ],
        }
    )
)
(user / (name + ".json")).write_text(
    json.dumps(
        {
            "name": name,
            "inherits": "Elegoo Centauri Carbon 0.4 nozzle",
            "from": "User",
            "version": "2.5.4.0",
            "print_host": "http://127.0.0.1:3030",
            "host_type": "elegoolink",
            "printer_settings_id": name,
        }
    )
)
for directory, dirs, files in os.walk("/config"):
    shutil.chown(directory, 1000, 1000)
    for file in files:
        shutil.chown(os.path.join(directory, file), 1000, 1000)
