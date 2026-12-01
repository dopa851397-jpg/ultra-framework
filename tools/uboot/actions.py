"""Content-checked local compile/link actions for UBuild.

This is a host-toolchain incremental executor, NOT a hermetic sandbox or daemon.
Inputs include compiler depfiles (system headers too), include-search directory
entries (new shadowing/optional headers), command, selected toolchain environment
and tool identities. Files changed during an action cause a failure, not a stamp.
"""
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import time

SCHEMA = 1
TOOL_ENV = ("PATH", "CC", "CXX", "AR", "CPATH", "C_INCLUDE_PATH",
            "CPLUS_INCLUDE_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX",
            "LIBRARY_PATH", "LD_LIBRARY_PATH", "SOURCE_DATE_EPOCH")


class BuildError(RuntimeError):
    pass


def digest_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def signature(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def load_record(path):
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
        return data if isinstance(data, dict) and data.get("schema") == SCHEMA else {}
    except (OSError, ValueError):
        return {}


def atomic_json(path, data):
    path = Path(path)
    fd, tmp = tempfile.mkstemp(prefix=".record-", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(data, f, sort_keys=True, indent=2)
            f.write("\n")
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


@contextmanager
def output_lock(out_dir):
    """Serialize writers to one output tree; unrelated output trees can build concurrently."""
    import fcntl  # Current UBuild host is POSIX; no Windows support claim.
    Path(out_dir).mkdir(parents=True, exist_ok=True)
    with open(Path(out_dir) / ".uboot.lock", "a") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(f, fcntl.LOCK_UN)


def parse_depfile(text, cwd):
    """Read the single -MT target rule emitted by GCC -M/-MD (not a shell lexer).

    Make escapes spaces/#/backslashes with a backslash and dollars as $$.
    We intentionally do not request -MP, hence no secondary phony rules.
    """
    text = text.replace("\\\r\n", "").replace("\\\n", "")
    escaped = False
    colon = None
    for i, c in enumerate(text):
        if c == ":" and not escaped:
            colon = i
            break
        if c == "\\" and not escaped:
            escaped = True
        else:
            escaped = False
    if colon is None:
        raise BuildError("invalid compiler dependency file (missing target)")
    words, word = [], []
    rest = text[colon + 1:]
    i = 0
    while i < len(rest):
        c = rest[i]
        if c == "\\" and i + 1 < len(rest):
            i += 1
            word.append(rest[i])
        elif c == "$" and i + 1 < len(rest) and rest[i + 1] == "$":
            word.append("$")
            i += 1
        elif c.isspace():
            if word:
                words.append("".join(word))
                word = []
        else:
            word.append(c)
        i += 1
    if word:
        words.append("".join(word))
    if not words:
        raise BuildError("compiler reported no inputs")
    return sorted(set(os.path.abspath(os.path.join(cwd, p)) for p in words))


def object_path(source, module_dir, mod_out):
    relative = os.path.relpath(source, module_dir)
    ident = hashlib.sha256(relative.encode()).hexdigest()[:20]
    return str(Path(mod_out) / (Path(source).name + "." + ident + ".o"))


class BuildSession:
    def __init__(self, root, out_dir, log, verbose=False):
        self.root = os.path.abspath(root)
        self.out_dir = os.path.abspath(out_dir)
        self.log = log
        self.verbose = verbose
        self.env = dict(os.environ, LC_ALL="C", TZ="UTC")
        # Only a digest is persisted; environment values are not written to reports.
        self.env_key = signature({k: self.env.get(k) for k in TOOL_ENV})
        self.tools = {}
        self.include_sets = {}
        self.inventories = {}
        self.hashes = {}
        self.modules = []

    def sha(self, path):
        st = os.stat(path)
        key = (str(path), st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns)
        if key not in self.hashes:
            self.hashes[key] = digest_file(path)
        return self.hashes[key]

    def run(self, cmd, *, input_text=None, check=True):
        if self.verbose:
            self.log("    " + " ".join(shlex.quote(str(c)) for c in cmd))
        try:
            r = subprocess.run(cmd, input=input_text, cwd=self.root, env=self.env,
                               capture_output=True, text=True, timeout=600)
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise BuildError(f"cannot execute {cmd[0]}: {exc}") from exc
        if check and r.returncode:
            raise BuildError(f"command failed ({r.returncode}): {shlex.join(cmd)}\n{r.stderr[-20000:]}")
        return r

    def tool_identity(self, command):
        key = tuple(command)
        if key not in self.tools:
            path = shutil.which(command[0], path=self.env.get("PATH"))
            if not path:
                raise BuildError(f"tool not found: {command[0]}")
            info = {"command": command, "path": os.path.realpath(path), "sha256": self.sha(path),
                    "version": self.run(command + ["--version"]).stdout}
            # GCC driver alone does not cover cc1/cc1plus/as/ld upgrades.
            if "gcc" in info["version"].lower() or "g++" in info["version"].lower():
                subtools = {}
                for name in ("cc1", "cc1plus", "as", "ld"):
                    q = self.run(command + ["-print-prog-name=" + name], check=False)
                    candidate = q.stdout.strip()
                    p = candidate if os.path.isfile(candidate) else shutil.which(candidate)
                    if p:
                        subtools[name] = {"path": os.path.realpath(p), "sha256": self.sha(p)}
                info["subtools"] = subtools
                info["target"] = self.run(command + ["-dumpmachine"], check=False).stdout.strip()
            self.tools[key] = signature(info)
        return self.tools[key]

    def include_roots(self, prefix, language):
        key = (tuple(prefix), language)
        if key not in self.include_sets:
            r = self.run(prefix + ["-E", "-x", language, "-", "-v"], input_text="")
            roots, active = [], False
            for line in r.stderr.splitlines():
                s = line.strip()
                if s in ('#include "..." search starts here:', '#include <...> search starts here:'):
                    active = True
                elif s == "End of search list.":
                    active = False
                elif active:
                    roots.append(os.path.abspath(s[:-22] if s.endswith(" (framework directory)") else s))
            # GCC omits nonexistent include dirs in -v; include them explicitly so
            # creating one later invalidates the action as well.
            flags = list(prefix)
            for i, f in enumerate(flags):
                if f in ("-I", "-iquote", "-isystem", "-idirafter") and i + 1 < len(flags):
                    roots.append(os.path.abspath(os.path.join(self.root, flags[i + 1])))
                elif f.startswith("-I") and len(f) > 2:
                    roots.append(os.path.abspath(os.path.join(self.root, f[2:])))
            self.include_sets[key] = sorted(set(roots))
        return self.include_sets[key]

    def inventory(self, root, refresh=False):
        """Hash names/symlink targets, not unused header contents. Detect header shadowing."""
        root = os.path.abspath(root)
        if root in self.inventories and not refresh:
            return self.inventories[root]
        entries = []
        seen = set()
        if not os.path.isdir(root):
            entries.append(["missing", root])
        for directory, dirs, files in os.walk(root, followlinks=True):
            real = os.path.realpath(directory)
            if real in seen or real == self.out_dir or real.startswith(self.out_dir + os.sep):
                dirs[:] = []
                continue
            seen.add(real)
            dirs[:] = sorted(d for d in dirs if d not in (".git", "__pycache__", ".cache"))
            for name in sorted(dirs + files):
                path = os.path.join(directory, name)
                if os.path.abspath(path) == self.out_dir:
                    continue
                entries.append([os.path.relpath(path, root), os.readlink(path) if os.path.islink(path) else ""])
        value = signature(entries)
        if not refresh:
            self.inventories[root] = value
        return value

    def inputs(self, paths):
        try:
            return {p: self.sha(p) for p in sorted(set(paths))}
        except OSError as exc:
            raise BuildError(f"missing/unreadable action input: {exc}") from exc

    def reusable(self, record, key, output):
        if not record or record.get("key") != key or not os.path.isfile(output):
            return False
        try:
            return (record.get("output_sha256") == self.sha(output)
                    and bool(record.get("inputs"))
                    and all(self.sha(p) == sha for p, sha in record["inputs"].items()))
        except (OSError, TypeError, AttributeError):
            return False

    def compile(self, plan):
        prefix, source, obj, key, inventories = plan
        meta = obj + ".action.json"
        old = load_record(meta)
        if self.reusable(old, key, obj):
            return obj, "reused"
        # A changed TU gets a real preprocessor dependency scan before compiling.
        # Compare inputs before/after so mid-action edits cannot be published as fresh.
        with tempfile.TemporaryDirectory(prefix=".compile-", dir=os.path.dirname(obj)) as td:
            dep = str(Path(td) / "input.d")
            temp_obj = str(Path(td) / "output.o")
            self.run(prefix + ["-M", "-MF", dep, "-MT", "ultra_object", source])
            before = self.inputs(parse_depfile(Path(dep).read_text(), self.root))
            self.run(prefix + ["-MD", "-MF", dep, "-MT", "ultra_object", "-c", source, "-o", temp_obj])
            after = self.inputs(parse_depfile(Path(dep).read_text(), self.root))
            if before != after:
                raise BuildError(f"inputs changed during compile: {source}; retry with stable inputs")
            # Output dirs are excluded; root inventory is checked once more at
            # module publication, not per TU (important for ICU's 457 sources).
            output_sha = self.sha(temp_obj)
            os.replace(temp_obj, obj)
            atomic_json(meta, {"schema": SCHEMA, "key": key, "inputs": after,
                               "output_sha256": output_sha, "source": source,
                               "command": prefix + ["-c", source, "-o", obj]})
        return obj, "compiled"

    def library_search_key(self, tool, flags):
        roots = []
        for line in self.run(tool + ["-print-search-dirs"], check=False).stdout.splitlines():
            if line.startswith("libraries: ="):
                roots.extend(line.split("=", 1)[1].split(os.pathsep))
        for i, flag in enumerate(flags):
            if flag == "-L" and i + 1 < len(flags):
                roots.append(flags[i + 1])
            elif flag.startswith("-L"):
                roots.append(flag[2:])
        entries = {}
        for directory in sorted(set(roots)):
            directory = os.path.abspath(os.path.join(self.root, directory))
            try:
                entries[directory] = sorted((p.name, os.readlink(p) if p.is_symlink() else "")
                    for p in Path(directory).iterdir() if ".so" in p.name or p.suffix == ".a")
            except OSError:
                entries[directory] = None
        return signature(entries)

    def link(self, command, output, paths, objects, search_key=None):
        self.last_link_command_s = 0.0
        inputs = self.inputs(paths)
        key = signature({"schema": SCHEMA, "command": command, "library_search": search_key,
                         "tool": self.tool_identity([command[0]]), "env": self.env_key})
        meta = str(Path(output).parent / ".build.json")
        old = load_record(meta)
        # Old trace supplies the actual startup objects, linker scripts and -l
        # resolutions, including libraries selected through -L (not guessed names).
        if all(old.get("inputs", {}).get(p) == sha for p, sha in inputs.items()) and self.reusable(old, key, output):
            return False
        with tempfile.TemporaryDirectory(prefix=".link-", dir=Path(output).parent) as td:
            temp = str(Path(td) / Path(output).name)
            actual = [temp if x == output else x for x in command]
            if search_key is not None:
                actual.append("-Wl,--trace")
            link_start = time.monotonic()
            result = self.run(actual)
            self.last_link_command_s = round(time.monotonic() - link_start, 6)
            if self.inputs(paths) != inputs:
                raise BuildError(f"inputs changed during link: {output}; retry")
            if search_key is not None:
                traced = []
                for line in (result.stdout + "\n" + result.stderr).splitlines():
                    candidate = os.path.abspath(os.path.join(self.root, line.strip()))
                    if os.path.isfile(candidate) and candidate != temp:
                        traced.append(candidate)
                if not traced:
                    raise BuildError("linker did not report its inputs (--trace required by this host backend)")
                inputs.update(self.inputs(traced))
            sha = self.sha(temp)
            os.replace(temp, output)
            atomic_json(meta, {"schema": SCHEMA, "key": key, "inputs": inputs,
                               "output_sha256": sha, "objects": objects, "command": command})
        return True

    def build_module(self, m, modules, config, jobs, renderer, expand, std_flag, artifact_path):
        start = time.monotonic()
        mod_out = str(Path(self.out_dir) / m.name)
        Path(mod_out).mkdir(parents=True, exist_ok=True)
        sources = m.resolve_sources(renderer)
        if not sources:
            raise BuildError(f"module {m.name}: no source files")
        inc = ["-I" + expand(d, self.root, renderer, m.dir) for d in m.include_dirs]
        defs = ["-D" + d for d in m.defines]
        opt = ["-O2", "-fvisibility=hidden"] if config == "release" else ["-O0", "-g"]
        plans = []
        all_inventories = {}
        for src in sources:
            is_c = src.endswith(".c")
            tool = shlex.split(self.env.get("CC" if is_c else "CXX", "gcc" if is_c else "g++"))
            if not tool:
                raise BuildError("empty compiler command")
            std = ("c11" if m.std.startswith("c++") else m.std) if is_c else m.std
            flags = [std_flag(std, tool[0]), "-Wall", "-Wextra"]
            prefix = tool + flags + (m.cflags if is_c else []) + m.cxxflags + opt + defs + inc
            roots = self.include_roots(prefix, "c" if is_c else "c++") + [os.path.dirname(src)]
            inventories = {p: self.inventory(p) for p in roots}
            all_inventories.update(inventories)
            obj = object_path(src, m.dir, mod_out)
            key = signature({"schema": SCHEMA, "prefix": prefix, "source": src,
                             "tool": self.tool_identity(tool), "env": self.env_key,
                             "cwd": self.root, "include_names": inventories})
            plans.append((prefix, src, obj, key, inventories))
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            results = list(pool.map(self.compile, plans))
        for path, expected in all_inventories.items():
            if self.inventory(path, refresh=True) != expected:
                raise BuildError(f"include search tree changed during build: {path}; retry")
        objects = [p for p, _state in results]
        compiled = sum(state == "compiled" for _, state in results)
        artifact = artifact_path(m, mod_out)
        closure, seen = [], set()
        def add(name):
            for d in modules[name].deps:
                if d not in seen:
                    seen.add(d)
                    add(d)
                    closure.append(d)
        add(m.name)
        dep_libs = [artifact_path(modules[d], os.path.join(self.out_dir, d)) for d in reversed(closure)]
        if m.kind in ("executable", "test"):
            tool = shlex.split(self.env.get("CXX", "g++"))
            link_names = list(dict.fromkeys(m.link + [l for d in reversed(closure) for l in modules[d].link]))
            command = tool + objects + dep_libs + m.ldflags + ["-l" + l for l in link_names] + ["-o", artifact]
            extra_inputs = [x for x in m.ldflags if os.path.isfile(x)]
            linked = self.link(command, artifact, objects + dep_libs + extra_inputs, objects,
                               self.library_search_key(tool, m.ldflags))
        else:
            tool = shlex.split(self.env.get("AR", "ar"))
            # Always create a fresh deterministic archive. ar r on an old archive
            # would retain members belonging to deleted sources.
            linked = self.link(tool + ["rcsD", artifact] + objects, artifact, objects, objects)
        duration = round(time.monotonic() - start, 6)
        self.modules.append({"name": m.name, "compiled": compiled, "reused": len(objects) - compiled,
                             "linked": linked, "link_command_s": self.last_link_command_s,
                             "duration_s": duration, "artifact": artifact,
                             "sha256": self.sha(artifact)})
        self.log(f"{m.name}: " + ("up to date" if not compiled and not linked else "built")
                 + f" (compiled={compiled} reused={len(objects)-compiled} linked={int(linked)}) in {duration:.3f}s")
        return artifact, True
