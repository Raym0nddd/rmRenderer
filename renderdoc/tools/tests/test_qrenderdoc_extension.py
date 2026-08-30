import ast
import importlib
import json
import sys
import tempfile
import types
import unittest
from pathlib import Path

EXTENSION_ROOT = Path(__file__).resolve().parents[2] / "qrenderdoc-extension"
sys.path.insert(0, str(EXTENSION_ROOT))

import rmrenderer_rdc_debug
from rmrenderer_rdc_debug.capture_context import (
    CaptureBindingError,
    archive_current_capture,
    bind_picked_pixel,
    collect_picked_pixel,
    resolve_case_capture,
)
from rmrenderer_rdc_debug.capture_store import CaptureStoreError, register_capture


def _write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value), encoding="utf-8")


def _make_case(root):
    case_directory = root / "case-001"
    capture = case_directory / "captures" / "capture-0.rdc"
    capture.parent.mkdir(parents=True)
    capture.write_bytes(b"rdc")
    _write_json(
        case_directory / "session.json",
        {
            "schemaVersion": 1,
            "kind": "rmrenderer-rdc-session",
            "caseId": "case-001",
        },
    )
    _write_json(
        case_directory / "frames" / "capture-0.json",
        {
            "schemaVersion": 1,
            "kind": "rmrenderer-rdc-frame",
            "caseId": "case-001",
            "captureIndex": 0,
            "status": "captured",
            "capture": {"path": str(capture)},
        },
    )
    return case_directory, capture


def _make_empty_case(root):
    case_directory = root / "case-001"
    (case_directory / "captures").mkdir(parents=True)
    (case_directory / "frames").mkdir()
    _write_json(
        case_directory / "session.json",
        {
            "schemaVersion": 1,
            "kind": "rmrenderer-rdc-session",
            "caseId": "case-001",
        },
    )
    return case_directory


class QRenderDocExtensionTests(unittest.TestCase):
    def test_extension_sources_parse_as_python_36(self):
        package = EXTENSION_ROOT / "rmrenderer_rdc_debug"
        for source in package.glob("*.py"):
            ast.parse(
                source.read_text(encoding="utf-8"),
                filename=str(source),
                feature_version=(3, 6),
            )

    def test_resolve_case_capture_uses_matching_frame_manifest(self):
        with tempfile.TemporaryDirectory() as temporary:
            case_directory, capture = _make_case(Path(temporary))

            result = resolve_case_capture(capture)

            self.assertEqual(result["caseDirectory"], case_directory)
            self.assertEqual(result["caseId"], "case-001")
            self.assertEqual(result["captureIndex"], 0)

    def test_resolve_case_capture_does_not_guess_capture_index(self):
        with tempfile.TemporaryDirectory() as temporary:
            _, capture = _make_case(Path(temporary))
            (capture.parent.parent / "frames" / "capture-0.json").unlink()

            with self.assertRaisesRegex(CaptureBindingError, "will not guess"):
                resolve_case_capture(capture)

    def test_bind_picked_pixel_writes_capture_bound_target(self):
        with tempfile.TemporaryDirectory() as temporary:
            case_directory, capture = _make_case(Path(temporary))
            snapshot = {
                "capture": capture,
                "eventId": 120,
                "resourceId": 43,
                "resourceName": "HDR Color",
                "subresource": {"mip": 1, "slice": 2, "sample": 0},
                "pixel": {
                    "x": 100,
                    "y": 200,
                    "coordinateSpace": "renderdoc-texture-pixel",
                },
            }

            target = bind_picked_pixel(snapshot, "surface should be lit", "Float")

            self.assertEqual(target["targetId"], "pixel-001")
            self.assertEqual(target["capture"]["captureIndex"], 0)
            self.assertEqual(target["selection"]["resourceId"], "43")
            self.assertEqual(target["selection"]["subresource"]["mip"], 1)
            registry = json.loads(
                (case_directory / "targets.json").read_text(encoding="utf-8")
            )
            self.assertEqual(registry["targets"][0], target)

    def test_register_capture_records_native_metadata_match(self):
        with tempfile.TemporaryDirectory() as temporary:
            case_directory, capture = _make_case(Path(temporary))

            result = register_capture(
                case_directory,
                capture,
                source="qrenderdoc-ui",
                loaded_event_id=120,
                temporary_source=False,
            )

            self.assertTrue(result["created"])
            self.assertEqual(result["record"]["captureIndex"], 0)
            self.assertEqual(result["record"]["nativeMetadata"]["status"], "matched")
            self.assertEqual(
                result["record"]["nativeMetadata"]["framePath"],
                "frames/capture-0.json",
            )

    def test_register_capture_rejects_ambiguous_native_manifests(self):
        with tempfile.TemporaryDirectory() as temporary:
            case_directory, capture = _make_case(Path(temporary))
            frame = json.loads(
                (case_directory / "frames" / "capture-0.json").read_text(
                    encoding="utf-8"
                )
            )
            _write_json(case_directory / "frames" / "capture-duplicate.json", frame)

            with self.assertRaisesRegex(
                CaptureStoreError, "multiple native frame manifests"
            ):
                register_capture(
                    case_directory,
                    capture,
                    source="qrenderdoc-ui",
                    loaded_event_id=120,
                    temporary_source=False,
                )

    def test_archive_temporary_capture_registers_unmatched_bundle(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            case_directory = _make_empty_case(root)
            temporary_capture = root / "renderdoc-temp.rdc"
            temporary_capture.write_bytes(b"temporary-rdc")

            class Context:
                def IsCaptureLoaded(self):
                    return True

                def IsCaptureLocal(self):
                    return True

                def IsCaptureTemporary(self):
                    return True

                def GetCaptureFilename(self):
                    return str(temporary_capture)

                def SaveCaptureTo(self, destination):
                    Path(destination).write_bytes(temporary_capture.read_bytes())
                    return True

                def CurEvent(self):
                    return 77

            result = archive_current_capture(Context(), case_directory)

            record = result["record"]
            self.assertEqual(record["captureIndex"], 0)
            self.assertEqual(record["path"], "captures/capture-000.rdc")
            self.assertTrue(record["temporarySource"])
            self.assertEqual(record["nativeMetadata"]["status"], "unmatched")
            self.assertEqual(record["exports"]["status"], "pending")
            self.assertTrue(result["capture"].is_file())

            snapshot = {
                "capture": result["capture"],
                "eventId": 77,
                "resourceId": 43,
                "resourceName": "HDR Color",
                "subresource": {"mip": 0, "slice": 0, "sample": 0},
                "pixel": {
                    "x": 1,
                    "y": 2,
                    "coordinateSpace": "renderdoc-texture-pixel",
                },
            }
            target = bind_picked_pixel(snapshot, "should be lit", "Typeless")
            self.assertEqual(target["capture"]["captureIndex"], 0)

    def test_collect_picked_pixel_reads_public_texture_viewer_state(self):
        class Resource:
            def __int__(self):
                return 43

        class Subresource:
            mip = 2
            slice = 3
            sample = 1

        class Viewer:
            def GetCurrentResource(self):
                return Resource()

            def GetPickedLocation(self):
                return (550, 30)

            def GetSelectedSubresource(self):
                return Subresource()

        class Context:
            def IsCaptureLoaded(self):
                return True

            def IsCaptureLocal(self):
                return True

            def IsCaptureTemporary(self):
                return False

            def GetCaptureFilename(self):
                return "capture.rdc"

            def GetTextureViewer(self):
                return Viewer()

            def CurEvent(self):
                return 120

            def GetResourceName(self, resource):
                return "HDR Color"

        snapshot = collect_picked_pixel(Context())

        self.assertEqual(snapshot["eventId"], 120)
        self.assertEqual(snapshot["resourceId"], 43)
        self.assertEqual(snapshot["subresource"], {"mip": 2, "slice": 3, "sample": 1})
        self.assertEqual(snapshot["pixel"]["x"], 550)
        self.assertEqual(snapshot["pixel"]["y"], 30)

    def test_collect_picked_pixel_uses_archived_path_for_temporary_capture(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            temporary_capture = root / "renderdoc-temp.rdc"
            archived_capture = root / "case-001" / "captures" / "capture-000.rdc"
            archived_capture.parent.mkdir(parents=True)
            temporary_capture.write_bytes(b"temporary")
            archived_capture.write_bytes(b"archived")

            class Resource:
                def __int__(self):
                    return 43

            class Subresource:
                mip = 0
                slice = 0
                sample = 0

            class Viewer:
                def GetCurrentResource(self):
                    return Resource()

                def GetPickedLocation(self):
                    return (1, 2)

                def GetSelectedSubresource(self):
                    return Subresource()

            class Context:
                def IsCaptureLoaded(self):
                    return True

                def IsCaptureLocal(self):
                    return True

                def IsCaptureTemporary(self):
                    return True

                def GetCaptureFilename(self):
                    return str(temporary_capture)

                def GetTextureViewer(self):
                    return Viewer()

                def CurEvent(self):
                    return 77

                def GetResourceName(self, resource):
                    return "HDR Color"

            snapshot = collect_picked_pixel(Context(), archived_capture)

            self.assertEqual(snapshot["capture"], archived_capture)

    def test_register_adds_texture_viewer_menu_and_capture_viewer(self):
        fake_qrenderdoc = types.ModuleType("qrenderdoc")

        class CaptureViewer:
            pass

        class PanelMenu:
            TextureViewer = 4

        class WindowMenu:
            Tools = 3

        fake_qrenderdoc.CaptureViewer = CaptureViewer
        fake_qrenderdoc.PanelMenu = PanelMenu
        fake_qrenderdoc.WindowMenu = WindowMenu
        previous = sys.modules.get("qrenderdoc")
        sys.modules["qrenderdoc"] = fake_qrenderdoc
        sys.modules.pop("rmrenderer_rdc_debug.panel", None)

        class ExtensionManager:
            def __init__(self):
                self.panel_registration = None
                self.window_registrations = []
                self.helper = MiniQtHelper()

            def RegisterPanelMenu(self, panel, path, callback):
                self.panel_registration = (panel, path, callback)

            def RegisterWindowMenu(self, menu, path, callback):
                self.window_registrations.append((menu, path, callback))

            def GetMiniQtHelper(self):
                return self.helper

        class Widget:
            def __init__(self, kind, callback=None):
                self.kind = kind
                self.callback = callback
                self.text = ""

        class MiniQtHelper:
            def __init__(self):
                self.buttons = []
                self.combo = None
                self.expectation = None
                self.selected_option = None
                self.dialog_result = False

            def CreateToplevelWidget(self, title, closed):
                return Widget("window")

            def CreateVerticalContainer(self):
                return Widget("vertical")

            def CreateHorizontalContainer(self):
                return Widget("horizontal")

            def CreateLabel(self):
                return Widget("label")

            def CreateTextBox(self, single_line, changed):
                self.expectation = Widget("textbox", changed)
                return self.expectation

            def CreateComboBox(self, editable, changed):
                self.combo = Widget("combo", changed)
                return self.combo

            def CreateButton(self, pressed):
                button = Widget("button", pressed)
                self.buttons.append(button)
                return button

            def AddWidget(self, parent, child):
                pass

            def SetWidgetText(self, widget, text):
                widget.text = text

            def GetWidgetText(self, widget):
                if widget.kind == "combo":
                    return ""
                return widget.text

            def SetComboOptions(self, combo, options):
                pass

            def SelectComboOption(self, combo, option):
                pass

            def CloseCurrentDialog(self, success):
                self.dialog_result = success

            def ShowWidgetAsDialog(self, window):
                self.expectation.text = "pixel should be lit"
                if self.selected_option is not None:
                    self.combo.callback(None, self.combo, self.selected_option)
                self.buttons[-1].callback(None, self.buttons[-1], "")
                return self.dialog_result

        class Context:
            def __init__(self, capture):
                self.manager = ExtensionManager()
                self.added = []
                self.removed = []
                self.capture = capture

            def Extensions(self):
                return self.manager

            def AddCaptureViewer(self, viewer):
                self.added.append(viewer)

            def RemoveCaptureViewer(self, viewer):
                self.removed.append(viewer)

            def IsCaptureLoaded(self):
                return True

            def IsCaptureLocal(self):
                return True

            def IsCaptureTemporary(self):
                return True

            def GetCaptureFilename(self):
                return str(self.capture)

            def SaveCaptureTo(self, destination):
                Path(destination).write_bytes(self.capture.read_bytes())
                return True

            def CurEvent(self):
                return 77

        try:
            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                case_directory = _make_empty_case(root)
                temporary_capture = root / "renderdoc-temp.rdc"
                temporary_capture.write_bytes(b"temporary-rdc")
                context = Context(temporary_capture)
                rmrenderer_rdc_debug.register("1.0", context)
                self.assertEqual(len(context.added), 1)
                self.assertEqual(
                    context.manager.panel_registration[0], PanelMenu.TextureViewer
                )
                self.assertEqual(
                    context.manager.panel_registration[1],
                    ["rmRenderer RDC Debug", "Bind picked pixel"],
                )
                self.assertEqual(len(context.manager.window_registrations), 2)
                self.assertEqual(
                    context.manager.window_registrations[0][1],
                    ["rmRenderer RDC Debug", "Set active case..."],
                )

                extension = rmrenderer_rdc_debug._instance
                extension.active_case_directory = case_directory
                extension.OnCaptureLoaded()
                registry = json.loads(
                    (case_directory / "captures.json").read_text(encoding="utf-8")
                )
                self.assertEqual(registry["captures"][0]["loadedEventId"], 77)
                self.assertEqual(
                    extension.archived_capture,
                    case_directory / "captures" / "capture-000.rdc",
                )

                snapshot = {
                    "eventId": 77,
                    "resourceId": 43,
                    "resourceName": "Swapchain.Image[2]",
                    "subresource": {"mip": 0, "slice": 0, "sample": 0},
                    "pixel": {"x": 299, "y": 314},
                }
                details = extension._prompt_target_details(snapshot)
                self.assertEqual(details["typeCast"], "Typeless")

                context.manager.helper.selected_option = "UNormSRGB"
                details = extension._prompt_target_details(snapshot)
                self.assertEqual(details["typeCast"], "UNormSRGB")

                rmrenderer_rdc_debug.unregister()
                self.assertEqual(context.removed, context.added)
        finally:
            if previous is None:
                sys.modules.pop("qrenderdoc", None)
            else:
                sys.modules["qrenderdoc"] = previous
            importlib.invalidate_caches()


if __name__ == "__main__":
    unittest.main()
