"""Texture Viewer menu integration for capture-bound pixel targets."""

import qrenderdoc as qrd

from .capture_context import (
    CaptureBindingError,
    bind_picked_pixel,
    collect_picked_pixel,
)
from .capture_context import archive_current_capture as archive_capture
from .capture_store import CaptureStoreError, validate_case_directory
from .case_store import TYPE_CASTS


class RdcDebugExtension(qrd.CaptureViewer):
    def __init__(self, ctx, version):
        qrd.CaptureViewer.__init__(self)
        self.ctx = ctx
        self.version = version
        self.capture_filename = ""
        self.archived_capture = None
        self.active_case_directory = None
        self.ctx.AddCaptureViewer(self)
        self.ctx.Extensions().RegisterWindowMenu(
            qrd.WindowMenu.Tools,
            ["rmRenderer RDC Debug", "Set active case..."],
            self.set_active_case,
        )
        self.ctx.Extensions().RegisterWindowMenu(
            qrd.WindowMenu.Tools,
            ["rmRenderer RDC Debug", "Archive current capture"],
            self.archive_current_capture,
        )
        self.ctx.Extensions().RegisterPanelMenu(
            qrd.PanelMenu.TextureViewer,
            ["rmRenderer RDC Debug", "Bind picked pixel"],
            self.bind_picked_pixel,
        )

    def close(self):
        if self.ctx is not None:
            self.ctx.RemoveCaptureViewer(self)
            self.ctx = None

    def OnCaptureLoaded(self):
        self.capture_filename = str(self.ctx.GetCaptureFilename())
        self.archived_capture = None
        if self.active_case_directory is not None:
            self._archive_current_capture(show_success=False)

    def OnCaptureClosed(self):
        self.capture_filename = ""
        self.archived_capture = None

    def OnEventChanged(self, event_id):
        pass

    def OnSelectedEventChanged(self, event_id):
        pass

    def set_active_case(self, ctx, data):
        selected = self.ctx.Extensions().OpenDirectoryName(
            "Select an existing rmRenderer RDC case",
            str(self.active_case_directory or ""),
        )
        if not selected:
            return
        try:
            case = validate_case_directory(selected)
        except (CaptureStoreError, OSError) as error:
            self.ctx.Extensions().ErrorDialog(
                str(error),
                "rmRenderer RDC Debug",
            )
            return
        self.active_case_directory = case["caseDirectory"]
        self.ctx.Extensions().MessageDialog(
            "Active case: {}".format(case["caseId"]),
            "rmRenderer RDC Debug",
        )

    def _archive_current_capture(self, show_success):
        if self.active_case_directory is None:
            self.ctx.Extensions().ErrorDialog(
                "Select an active case before archiving a capture.",
                "rmRenderer RDC Debug",
            )
            return None
        try:
            result = archive_capture(
                self.ctx,
                self.active_case_directory,
            )
        except (CaptureBindingError, OSError, ValueError, KeyError) as error:
            self.ctx.Extensions().ErrorDialog(
                str(error),
                "rmRenderer RDC Debug",
            )
            return None

        record = result["record"]
        self.archived_capture = result["capture"]
        message = "Archived capture-{index:03d}: {path} ({metadata})".format(
            index=record["captureIndex"],
            path=record["path"],
            metadata=record["nativeMetadata"]["status"],
        )
        if show_success:
            self.ctx.Extensions().MessageDialog(message, "rmRenderer RDC Debug")
        elif result["created"]:
            print(f"rmRenderer RDC Debug: {message}")
        return result

    def archive_current_capture(self, ctx, data):
        self._archive_current_capture(show_success=True)

    def _prompt_target_details(self, snapshot):
        extension_manager = self.ctx.Extensions()
        helper = extension_manager.GetMiniQtHelper()
        result = {}

        window = helper.CreateToplevelWidget(
            "Bind rmRenderer debug pixel",
            lambda context, widget, text: None,
        )
        layout = helper.CreateVerticalContainer()
        helper.AddWidget(window, layout)

        summary = helper.CreateLabel()
        helper.SetWidgetText(
            summary,
            "EID {eventId} | {resourceName} ({resourceId}) | "
            "mip {mip}, slice {slice}, sample {sample} | ({x}, {y})".format(
                eventId=snapshot["eventId"],
                resourceName=snapshot["resourceName"],
                resourceId=snapshot["resourceId"],
                mip=snapshot["subresource"]["mip"],
                slice=snapshot["subresource"]["slice"],
                sample=snapshot["subresource"]["sample"],
                x=snapshot["pixel"]["x"],
                y=snapshot["pixel"]["y"],
            ),
        )
        helper.AddWidget(layout, summary)

        expectation_label = helper.CreateLabel()
        helper.SetWidgetText(expectation_label, "Expected result")
        helper.AddWidget(layout, expectation_label)
        expectation = helper.CreateTextBox(True, lambda context, widget, text: None)
        helper.AddWidget(layout, expectation)

        type_cast_label = helper.CreateLabel()
        helper.SetWidgetText(
            type_cast_label,
            "Component interpretation (RenderDoc 1.45 does not expose the active UI cast)",
        )
        helper.AddWidget(layout, type_cast_label)
        selected_type_cast = {"value": "Typeless"}

        def update_type_cast(context, widget, text):
            value = str(text).strip()
            if value:
                selected_type_cast["value"] = value

        type_cast = helper.CreateComboBox(False, update_type_cast)
        ordered_type_casts = [
            "Typeless",
            "Float",
            "UNorm",
            "SNorm",
            "UInt",
            "SInt",
            "UScaled",
            "SScaled",
            "Depth",
            "UNormSRGB",
        ]
        helper.SetComboOptions(type_cast, ordered_type_casts)
        helper.SelectComboOption(type_cast, "Typeless")
        helper.AddWidget(layout, type_cast)

        buttons = helper.CreateHorizontalContainer()
        helper.AddWidget(layout, buttons)

        def accept(context, widget, text):
            expected = str(helper.GetWidgetText(expectation)).strip()
            type_cast_value = selected_type_cast["value"]
            if not expected:
                extension_manager.ErrorDialog(
                    "Expected result must not be empty.",
                    "rmRenderer RDC Debug",
                )
                return
            if type_cast_value not in TYPE_CASTS:
                extension_manager.ErrorDialog(
                    f"Unsupported component interpretation: {type_cast_value}",
                    "rmRenderer RDC Debug",
                )
                return
            result["expectation"] = expected
            result["typeCast"] = type_cast_value
            helper.CloseCurrentDialog(True)

        cancel = helper.CreateButton(
            lambda context, widget, text: helper.CloseCurrentDialog(False)
        )
        helper.SetWidgetText(cancel, "Cancel")
        helper.AddWidget(buttons, cancel)
        confirm = helper.CreateButton(accept)
        helper.SetWidgetText(confirm, "Bind target")
        helper.AddWidget(buttons, confirm)

        if not helper.ShowWidgetAsDialog(window):
            return None
        return result

    def bind_picked_pixel(self, ctx, data):
        try:
            snapshot = collect_picked_pixel(self.ctx, self.archived_capture)
            details = self._prompt_target_details(snapshot)
            if details is None:
                return
            target = bind_picked_pixel(
                snapshot,
                details["expectation"],
                details["typeCast"],
            )
        except (CaptureBindingError, OSError, ValueError, KeyError) as error:
            self.ctx.Extensions().ErrorDialog(
                str(error),
                "rmRenderer RDC Debug",
            )
            return

        self.ctx.Extensions().MessageDialog(
            "Bound {targetId} to capture {capture} at EID {eid}.".format(
                targetId=target["targetId"],
                capture=target["capture"]["path"],
                eid=target["selection"]["eventId"],
            ),
            "rmRenderer RDC Debug",
        )
