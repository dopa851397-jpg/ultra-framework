"""Actual compiler dependency keys for the legacy SDK app CLI's object cache.

Uses the same host-toolchain primitives as UBuild, not filenames/version labels
as a substitute for consumed contents. SDK apps still link every invocation.
"""
from pathlib import Path
import os
import tempfile

from actions import BuildError, parse_depfile, signature


def fingerprint(session, prefix, source, sdk_manifest_hash):
    result = session.run(prefix + ["-M", "-MT", "ultra_sdk_object", str(source)])
    inputs = session.inputs(parse_depfile(result.stdout, session.root))
    roots = session.include_roots(prefix, "c++") + [str(source.parent)]
    inventory = {root: session.inventory(root) for root in roots}
    key = signature({"schema": "sdk-compile-2", "prefix": prefix, "inputs": inputs,
                     "sdk_manifest": sdk_manifest_hash, "include_names": inventory,
                     "env": session.env_key, "tool": session.tool_identity([prefix[0]])})
    return key, inputs, inventory


def compile_checked(session, prefix, source, output, inputs, inventory):
    with tempfile.TemporaryDirectory(prefix=".sdk-compile-", dir=output.parent) as directory:
        obj, dep = Path(directory)/"out.o", Path(directory)/"inputs.d"
        session.run(prefix + ["-MD", "-MF", str(dep), "-MT", "ultra_sdk_object", "-c", str(source), "-o", str(obj)])
        after = session.inputs(parse_depfile(dep.read_text(), session.root))
        if after != inputs or any(session.inventory(root, refresh=True) != value for root, value in inventory.items()):
            raise BuildError(f"inputs changed during SDK app compile: {source}; retry")
        os.replace(obj, output)
