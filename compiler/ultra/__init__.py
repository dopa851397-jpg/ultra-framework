"""Public compiler pipeline for the explicitly scoped native-static profile."""
import hashlib
import json

from .frontend import parse_document
from .model import Diagnostic, PROFILE, Source
from .optimizer import fold
from .scene import lower_scene
from .semantics import analyze


def canonical_json(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=False, indent=2) + "\n"


def compile_source(text, name="<input>", width=640, height=360):
    source = Source(text, name)
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
    document = parse_document(source)
    semantic = analyze(document, source, digest)
    optimized = fold(semantic)
    scene = lower_scene(optimized, width, height)
    return {"semantic": semantic, "optimized": optimized, "scene": scene}


__all__ = ["compile_source", "canonical_json", "Diagnostic", "PROFILE"]
