import json
import tempfile
import unittest
from pathlib import Path

import firmware


class Versions(unittest.TestCase):
    def test_interleaved_allocations(self):
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "versions.json"
            file.write_text("[]")
            for model in [firmware.X4, firmware.WAVE, firmware.WAVE, firmware.X4, firmware.RP]:
                firmware.reserve(model, file)
            rows = firmware.read(file)
            self.assertEqual([r["version"] for r in rows], ["v0.9.5", "v0.9.6", "v0.9.7", "v0.9.8", "v0.9.9"])
            self.assertEqual([r.get("release") for r in rows], [4, None, None, 5, None])
            file.with_suffix(".lock").touch()
            with self.assertRaises(SystemExit):
                firmware.reserve(firmware.WAVE, file)
            file.write_text(json.dumps(rows + rows))
            with self.assertRaises(ValueError):
                firmware.read(file)


if __name__ == "__main__":
    unittest.main()
