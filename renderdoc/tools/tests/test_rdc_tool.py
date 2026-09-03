import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

TOOL_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOL_DIRECTORY))

import rdc_cli_backend
import rdc_tool
from case_store import CaseStoreError, append_target, load_targets


class RenderDocToolTests(unittest.TestCase):
    def test_normalise_actions_uses_structured_draw_identity_not_pass_label(self):
        common = {
            "eid": 10,
            "type": "DrawIndexed",
            "name": "vkCmdDrawIndexed()",
            "marker": "Forward.Opaque",
            "num_indices": 612,
            "num_instances": 1,
            "index_offset": 65631,
            "vertex_offset": 0,
            "base_vertex": 22564,
            "instance_offset": 0,
        }
        clear = rdc_cli_backend._normalise_actions(
            [{**common, "pass": "vkCmdBeginRendering(D=Clear)"}]
        )[0]
        load = rdc_cli_backend._normalise_actions(
            [{**common, "eid": 20, "pass": "vkCmdBeginRendering(D=Load)"}]
        )[0]

        self.assertEqual(clear["stableKey"], load["stableKey"])
        self.assertEqual(clear["draw"]["indexOffset"], 65631)
        self.assertEqual(clear["draw"]["baseVertex"], 22564)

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

    def test_capture_run_case_id_rejects_path_components(self):
        with self.assertRaises(rdc_tool.ToolError):
            rdc_tool._validate_case_id("../outside")

    def test_capture_run_builds_controller_arguments_and_manifest(self):
        with tempfile.TemporaryDirectory() as temporary:
            repository = Path(temporary)
            workspace = repository / "renderdoc"
            executable = repository / "build" / "rmRenderer.exe"
            executable.parent.mkdir(parents=True)
            executable.write_bytes(b"exe")
            workspace.mkdir()
            args = rdc_tool.build_parser().parse_args(
                [
                    "capture-run",
                    "--case",
                    "black-pixel-001",
                    "--max-captures",
                    "3",
                    "--captures-on-start",
                    "1",
                    "--",
                    str(executable),
                    "--scene",
                    "sponza",
                ]
            )
            launch_result = {"success": True, "ident": 17, "pid": 42}

            with (
                patch.object(rdc_tool, "REPOSITORY_ROOT", repository.resolve()),
                patch.object(rdc_tool, "WORKSPACE_ROOT", workspace.resolve()),
                patch.object(rdc_tool, "_git_state", return_value={"revision": "abc", "dirty": False}),
                patch.object(rdc_cli_backend, "discover_backend", return_value={
                    "found": True,
                    "rdcExecutable": "rdc",
                    "runtimeManifest": {},
                    "manifest": {},
                }),
                patch.object(
                    rdc_cli_backend,
                    "launch_capture_process",
                    return_value=launch_result,
                ) as launch,
            ):
                result = rdc_tool.command_capture_run(args)

            self.assertEqual(result, 0)
            launch_arguments = launch.call_args.args[2]
            self.assertIn("--rdc-debug-session", launch_arguments)
            self.assertIn("--scene", launch_arguments)
            self.assertEqual(launch.call_args.args[4], repository.resolve())
            self.assertEqual(
                launch.call_args.args[5],
                workspace.resolve() / "debug" / "black-pixel-001" / "logs",
            )
            manifest = json.loads(
                (workspace / "debug" / "black-pixel-001" / "session.json").read_text(
                    encoding="utf-8"
                )
            )
            self.assertEqual(manifest["status"], "launched")
            self.assertEqual(manifest["capturePolicy"]["maxCaptures"], 3)
            self.assertEqual(
                manifest["application"]["workingDirectory"],
                str(repository.resolve()),
            )
            self.assertNotIn("debugTarget", manifest)

    def test_capture_launcher_separates_json_from_application_logs(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            executable = root / "rmRenderer.exe"
            executable.write_bytes(b"exe")
            output_template = root / "case" / "captures" / "launcher"
            log_directory = root / "case" / "logs"
            installation = {
                "found": True,
                "rdcExecutable": "rdc",
                "runtimeDirectory": str(root / "runtime"),
                "dataDirectory": str(root / "data"),
            }
            observed = {}

            def fake_run(command, **kwargs):
                observed["command"] = command
                result_path = Path(
                    command[command.index("--result-json") + 1]
                )
                result_path.write_text(
                    '{"success": true, "ident": 17, "pid": 42}\n',
                    encoding="utf-8",
                )
                kwargs["stdout"].write("[info] application output\n")
                kwargs["stdout"].flush()
                return SimpleNamespace(returncode=0)

            with patch.object(rdc_cli_backend.subprocess, "run", fake_run):
                result = rdc_cli_backend.launch_capture_process(
                    installation,
                    executable,
                    [],
                    output_template,
                    root,
                    log_directory,
                )

            self.assertEqual(result["pid"], 42)
            self.assertIn("--workdir", observed["command"])
            self.assertIn("[info] application output", (log_directory / "launcher.stdout.log").read_text(encoding="utf-8"))

    def test_case_store_appends_capture_bound_targets(self):
        with tempfile.TemporaryDirectory() as temporary:
            case_directory = Path(temporary) / "black-pixel-001"
            captures = case_directory / "captures"
            captures.mkdir(parents=True)
            capture = captures / "capture-0.rdc"
            capture.write_bytes(b"rdc-capture")
            selection = {
                "eventId": 120,
                "resourceId": "43",
                "resourceName": "ForwardColor",
                "subresource": {"mip": 0, "slice": 0, "sample": 0},
                "pixel": {
                    "x": 550,
                    "y": 30,
                    "coordinateSpace": "renderdoc-texture-pixel",
                },
            }

            first = append_target(
                case_directory,
                case_id="black-pixel-001",
                capture=capture,
                capture_index=0,
                selection=selection,
                expectation="pixel should not be black",
                source="qrenderdoc",
                type_cast="UNorm",
            )
            second = append_target(
                case_directory,
                case_id="black-pixel-001",
                capture=capture,
                capture_index=0,
                selection=selection,
                expectation="neighbor should not be black",
                source="qrenderdoc",
            )

            targets = load_targets(case_directory, "black-pixel-001")
            self.assertEqual([item["targetId"] for item in targets], ["pixel-001", "pixel-002"])
            self.assertEqual(first["capture"]["path"], "captures/capture-0.rdc")
            self.assertEqual(len(first["capture"]["sha256"]), 64)
            self.assertEqual(first["displayInterpretation"]["typeCast"], "UNorm")
            self.assertEqual(second["displayInterpretation"]["typeCast"], "Typeless")

    def test_case_store_rejects_capture_outside_case(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            case_directory = root / "case-001"
            case_directory.mkdir()
            outside_capture = root / "outside.rdc"
            outside_capture.write_bytes(b"rdc")
            selection = {
                "eventId": 1,
                "resourceId": "42",
                "resourceName": "Color",
                "subresource": {"mip": 0, "slice": 0, "sample": 0},
                "pixel": {
                    "x": 0,
                    "y": 0,
                    "coordinateSpace": "renderdoc-texture-pixel",
                },
            }

            with self.assertRaises(CaseStoreError):
                append_target(
                    case_directory,
                    case_id="case-001",
                    capture=outside_capture,
                    capture_index=0,
                    selection=selection,
                    expectation="not black",
                    source="test",
                )

    def test_capture_schema_is_json(self):
        schema_path = TOOL_DIRECTORY / "capture-summary.schema.json"
        schema = json.loads(schema_path.read_text(encoding="utf-8"))
        self.assertEqual(schema["properties"]["schemaVersion"]["const"], 1)
        self.assertEqual(schema["properties"]["resources"]["required"], ["rows"])

        session_schema = json.loads(
            (TOOL_DIRECTORY / "capture-session.schema.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(session_schema["properties"]["schemaVersion"]["const"], 1)

        frame_schema = json.loads(
            (TOOL_DIRECTORY / "capture-frame.schema.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(frame_schema["properties"]["kind"]["const"], "rmrenderer-rdc-frame")

        target_schema = json.loads(
            (TOOL_DIRECTORY / "capture-target.schema.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(
            target_schema["properties"]["kind"]["const"],
            "rmrenderer-rdc-target-registry",
        )
        self.assertNotIn("debugTarget", session_schema["properties"])

        capture_registry_schema = json.loads(
            (TOOL_DIRECTORY / "capture-registry.schema.json").read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(
            capture_registry_schema["properties"]["kind"]["const"],
            "rmrenderer-rdc-capture-registry",
        )

    def test_build_script_does_not_shadow_renderdoc_directory_parameter(self):
        repository_root = TOOL_DIRECTORY.parents[1]
        script = (repository_root / "renderdoc" / "build-rdc-debug.ps1").read_text(
            encoding="utf-8"
        )

        self.assertIn("$rdcWorkspaceDirectory =", script)
        self.assertNotIn("\n$renderdocDirectory =", script)

    def test_controller_owns_the_only_manual_capture_key(self):
        repository_root = TOOL_DIRECTORY.parents[1]
        controller = (
            repository_root / "src" / "debug" / "rdc_debug_capture_controller.cpp"
        ).read_text(encoding="utf-8")
        app = (repository_root / "src" / "app.cpp").read_text(encoding="utf-8")

        disable_native_key = "api->SetCaptureKeys(nullptr, 0);"
        set_active_window = "api->SetActiveWindow(devicePointer, windowHandle);"
        self.assertIn(disable_native_key, controller)
        self.assertLess(
            controller.index(disable_native_key),
            controller.index(set_active_window),
        )
        self.assertIn("inputState.isKeyPressed(GLFW_KEY_F11)", app)
        self.assertIn("api->StartFrameCapture(nullptr, nullptr);", controller)
        self.assertIn("api->EndFrameCapture(nullptr, nullptr)", controller)
        self.assertIn("GetModuleFileNameW", controller)
        self.assertIn("state != State::Error", controller)


if __name__ == "__main__":
    unittest.main()
