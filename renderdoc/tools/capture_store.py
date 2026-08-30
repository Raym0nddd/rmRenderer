"""Compatibility import for the qrenderdoc-safe capture registry store."""

import sys
from pathlib import Path

EXTENSION_ROOT = Path(__file__).resolve().parents[1] / "qrenderdoc-extension"
if str(EXTENSION_ROOT) not in sys.path:
    sys.path.insert(0, str(EXTENSION_ROOT))

from rmrenderer_rdc_debug.capture_store import (
    CaptureStoreError,
    find_native_frame,
    find_registered_capture,
    next_capture_index,
    register_capture,
    validate_case_directory,
)

__all__ = [
    "CaptureStoreError",
    "find_native_frame",
    "find_registered_capture",
    "next_capture_index",
    "register_capture",
    "validate_case_directory",
]
