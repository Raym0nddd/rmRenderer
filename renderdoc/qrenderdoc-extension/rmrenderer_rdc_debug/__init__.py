"""qrenderdoc entry points for the rmRenderer RDC Debug extension."""

_instance = None


def register(version, ctx):
    global _instance
    from .panel import RdcDebugExtension

    _instance = RdcDebugExtension(ctx, version)


def unregister():
    global _instance
    if _instance is not None:
        _instance.close()
        _instance = None
