"""Compatibility import for the qrenderdoc-safe capture target store."""

import sys
from pathlib import Path

EXTENSION_ROOT = Path(__file__).resolve().parents[1] / "qrenderdoc-extension"
if str(EXTENSION_ROOT) not in sys.path:
    sys.path.insert(0, str(EXTENSION_ROOT))

from rmrenderer_rdc_debug.case_store import (
    CASE_ID_PATTERN,
    SCHEMA_VERSION,
    TYPE_CASTS,
    CaseStoreError,
    append_target,
    load_targets,
)

__all__ = [
    "CASE_ID_PATTERN",
    "SCHEMA_VERSION",
    "TYPE_CASTS",
    "CaseStoreError",
    "append_target",
    "load_targets",
]
