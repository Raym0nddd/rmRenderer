import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

TOOL_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOL_DIRECTORY))

import rdc_cli_backend
import rdc_tool


class RenderDocToolTests(unittest.TestCase):
    def test_rdc_cli_is_the_only_backend(self):
        args = rdc_tool.build_parser().parse_args(["doctor"])
        self.assertFalse(hasattr(args, "backend"))

    def test_rdc_cli_backend_discovery_requires_matching_manifest(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            runtime = root / "runtime"
            runtime.mkdir()
            (runtime / "renderdoc.pyd").write_bytes(b"")
            (runtime / "renderdoc.dll").write_bytes(b"")
            executable = root / ("rdc.exe" if sys.platform == "win32" else "rdc")
            executable.write_bytes(b"")
            manifest = {
                "renderdocVersion": "v1.45",
                "renderdocCommit": rdc_cli_backend.RDOC_COMMIT,
                "pythonVersion": f"{sys.version_info.major}.{sys.version_info.minor}",
                "architectureBits": 64 if sys.maxsize > 2**32 else 32,
            }
            (runtime / "renderdoc-runtime.json").write_text(
                json.dumps(manifest), encoding="utf-8"
            )

            result = rdc_cli_backend.discover_backend(
                str(executable), str(runtime), str(root / "data")
            )

            self.assertTrue(result["found"])
            self.assertTrue(result["manifestMatches"])

    def test_workspace_path_accepts_internal_file(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            workspace = root / "renderdoc"
            workspace.mkdir()
            capture = workspace / "capture.rdc"
            capture.write_bytes(b"rdc")

            with patch.object(rdc_tool, "WORKSPACE_ROOT", workspace.resolve()):
                result = rdc_tool._resolve_workspace_path(
                    str(capture), label="capture", must_be_file=True
                )

            self.assertEqual(result, capture.resolve())

    def test_workspace_path_rejects_escape(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            workspace = root / "renderdoc"
            workspace.mkdir()
            outside = root / "outside.rdc"
            outside.write_bytes(b"rdc")

            with (
                patch.object(rdc_tool, "WORKSPACE_ROOT", workspace.resolve()),
                self.assertRaises(rdc_tool.ToolError),
            ):
                rdc_tool._resolve_workspace_path(
                    str(outside), label="capture", must_be_file=True
                )

    def test_compare_matches_stable_keys_not_event_ids(self):
        baseline = {
            "schemaVersion": 1,
            "capture": {"path": "baseline.rdc"},
            "actions": [
                {
                    "eventId": 10,
                    "name": "GBuffer",
                    "stableKey": "same",
                    "flags": "Drawcall",
                },
                {
                    "eventId": 20,
                    "name": "BaselineOnly",
                    "stableKey": "baseline",
                    "flags": "Dispatch",
                },
            ],
        }
        candidate = {
            "schemaVersion": 1,
            "capture": {"path": "candidate.rdc"},
            "actions": [
                {
                    "eventId": 110,
                    "name": "GBuffer",
                    "stableKey": "same",
                    "flags": "Drawcall",
                },
                {
                    "eventId": 120,
                    "name": "CandidateOnly",
                    "stableKey": "candidate",
                    "flags": "Dispatch",
                },
            ],
        }

        result = rdc_tool.compare_reports(baseline, candidate)

        self.assertEqual(result["counts"]["matchedActions"], 1)
        self.assertEqual(result["baselineOnly"][0]["eventId"], 20)
        self.assertEqual(result["candidateOnly"][0]["eventId"], 120)

    def test_capture_schema_is_json(self):
        schema_path = TOOL_DIRECTORY / "capture-summary.schema.json"
        schema = json.loads(schema_path.read_text(encoding="utf-8"))
        self.assertEqual(schema["properties"]["schemaVersion"]["const"], 1)
        self.assertEqual(schema["properties"]["resources"]["required"], ["rows"])


if __name__ == "__main__":
    unittest.main()
