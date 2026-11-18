"""Builds and starts the headless `claude -p` processes (ADR-0047 section 1).

The model flag lives in model_args() and nowhere else. Since 2026-11-06 the
model follows the task's tier (tiers.py): haiku, sonnet, opus or fable, and
anything else is refused (ModelError) whether it comes from a caller, an
agent file, settings or the environment. A caller that names no model gets
sonnet; the escalation engineer is always fable (MODEL_OF_AGENT).
"""
import json
import os
import re
import secrets
import signal
import subprocess
import sys
import threading

from . import claude_bin, proctree
from .agent_perms import writable_rules
from .tiers import ALLOWED_MODELS, DEFAULT_MODEL
from .wt_holder import BranchHeld, holder_of

MODEL = DEFAULT_MODEL
# agent -> model, whatever the task's tier says.
MODEL_OF_AGENT = {"principal-engineer": "fable"}
FORBIDDEN_ENV = ("CLAUDE_MODEL", "ANTHROPIC_MODEL")
DEFAULT_TOOLS = ("Bash", "Read", "Edit", "Write", "MultiEdit", "Grep", "Glob",
                 "mcp__harness__whoami", "mcp__harness__send",
                 "mcp__harness__recv", "mcp__harness__claim",
                 "mcp__harness__release")
TOOLS_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


class ModelError(Exception):
    pass


class Pinned(str):
    """A model a task pins on purpose; it wins over MODEL_OF_AGENT (the stall
    resolver pins opus for the principal, 2026-11-08). A plain tier model
    still loses to the agent's fixed one."""


def model_for(agent, model=None):
    """A pinned model, else the agent's fixed model, else the requested tier
    model, else sonnet."""
    if isinstance(model, Pinned):
        if model not in ALLOWED_MODELS:
            raise ModelError(f"model {model!r} is not one of "
                             f"{', '.join(ALLOWED_MODELS)}")
        return str(model)
    if agent in MODEL_OF_AGENT:
        return MODEL_OF_AGENT[agent]
    if model is None:
        return MODEL
    if model not in ALLOWED_MODELS:
        raise ModelError(f"model {model!r} is not one of "
                         f"{', '.join(ALLOWED_MODELS)}")
    return model


def model_args(agent=None, model=None):
    return ["--model", model_for(agent, model)]


def check_models(root, env=None):
    """Refuse to start when the environment, settings or an agent file names
    a model outside the tiers. A file without a `model:` line inherits the
    --model flag."""
    env = os.environ if env is None else env
    for k in FORBIDDEN_ENV:
        if env.get(k) and not _model_ok(env[k]):
            raise ModelError(f"{k}={env[k]} but only "
                             f"{'/'.join(ALLOWED_MODELS)} are allowed")
    _check_settings_model(os.path.join(root, ".claude", "settings.json"))
    _check_settings_model(os.path.join(root, ".claude", "settings.local.json"))
    agents = os.path.join(root, ".claude", "agents")
    if not os.path.isdir(agents):
        return
    for fn in sorted(os.listdir(agents)):
        if not fn.endswith(".md"):
            continue
        with open(os.path.join(agents, fn), encoding="utf-8") as f:
            head = f.read(2000)
        m = re.match(r"---\r?\n(.*?)\r?\n---", head, re.S)
        allowed = ALLOWED_MODELS
        for line in (m.group(1).splitlines() if m else ()):
            if line.startswith("model:") and \
                    line.split(":", 1)[1].strip().strip("'\"") not in allowed:
                raise ModelError(f"{fn} says {line.strip()}; "
                                 f"only {'/'.join(allowed)} is allowed")


def _model_ok(value):
    """A tier model, or a full id of one ("claude-opus-4" counts as opus)."""
    v = str(value).strip().lower()
    return v in ALLOWED_MODELS or any(
        re.search(rf"(?:^|[-_/]){m}(?:$|[-_.\d])", v)
        for m in ALLOWED_MODELS)


def _check_settings_model(path):
    try:
        with open(path, encoding="utf-8") as f:
            cfg = json.load(f)
    except (OSError, ValueError):
        return
    if not isinstance(cfg, dict):
        return
    found = [("model", cfg.get("model"))]
    senv = cfg.get("env")
    for k in FORBIDDEN_ENV:
        found.append((f"env.{k}", senv.get(k) if isinstance(senv, dict)
                      else None))
    for k, v in found:
        if v and not _model_ok(v):
            raise ModelError(f"{os.path.basename(path)} sets {k}={v} but "
                             f"only {'/'.join(ALLOWED_MODELS)} are allowed")


def agent_definition(root, agent, model=None):
    """The --agents entry for `agent`, from the daemon's own checkout. The
    task worktree may predate the file (a PR branch cut earlier), and then
    `--agent` alone dies with "not found". None when the daemon has no file.
    The model is forced to model_for(agent, model), whatever the file says."""
    if not re.fullmatch(r"[A-Za-z0-9_.-]+", agent or ""):
        return None
    try:
        with open(os.path.join(root, ".claude", "agents", agent + ".md"),
                  encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return None
    m = re.match(r"---\r?\n(.*?)\r?\n---[ \t]*\r?\n?(.*)\Z", text, re.S)
    if not m:
        return None
    fields = {}
    key = None
    for line in m.group(1).splitlines():
        km = re.match(r"([A-Za-z][\w-]*):\s*(.*)$", line)
        if km and not line[:1].isspace():
            key = km.group(1)
            fields[key] = km.group(2).strip()
        elif key and line.strip():
            fields[key] += " " + line.strip()
    d = {"description": fields.get("description", "").strip("'\""),
         "prompt": m.group(2).strip(),
         "model": model_for(agent, model)}
    if fields.get("tools"):
        d["tools"] = [t.strip() for t in fields["tools"].split(",")
                      if t.strip()]
    if fields.get("maxTurns", "").isdigit():
        d["maxTurns"] = int(fields["maxTurns"])
    return {agent: d}


def build_command(claude, agent, prompt, mcp_path, settings_path,
                  max_turns=80, permission_mode="acceptEdits",
                  tools=DEFAULT_TOOLS, agents_root=None, model=None):
    argv = list(claude) if isinstance(claude, (list, tuple)) else [claude]
    argv += ["-p"] + model_args(agent, model)
    defs = agent_definition(agents_root, agent, model) if agents_root else None
    if defs:
        argv += ["--agents", json.dumps(defs)]
    argv += ["--agent", agent,
             "--mcp-config", str(mcp_path), "--strict-mcp-config",
             "--settings", str(settings_path),
             "--allowedTools", ",".join(list(tools) + writable_rules()),
             "--permission-mode", permission_mode,
             "--max-turns", str(max_turns),
             "--output-format", "stream-json", "--verbose",
             prompt]
    return argv


def claude_argv(fake_claude=None, which=None):
    if fake_claude:
        return [sys.executable, "-S", str(fake_claude)]  # -S: fast start
    return [which or claude_bin.resolve()]


def hook_settings(harness_py):
    def cmd(*a):
        return " ".join([f'"{sys.executable}"', f'"{harness_py}"', *a])
    # `inbox --hook` answers with additionalContext, the only hook output
    # that reaches the model after a tool call. `recv --hook` acked the
    # messages and printed plain text the agent never saw (fixed 2026-11-14).
    recv = {"type": "command", "command": cmd("inbox", "--brief", "--hook")}
    return {"permissions": {"allow": writable_rules()}, "hooks": {
        "PostToolUse": [{"matcher": "*", "hooks": [recv]}],
        "UserPromptSubmit": [{"hooks": [recv]}],
        "PreToolUse": [
            {"matcher": "Edit|Write|MultiEdit", "hooks": [
                {"type": "command", "command": cmd("check", "--hook")}]},
            # the same entry point refuses git moves in the daemon's checkout
            {"matcher": "Bash", "hooks": [
                {"type": "command", "command": cmd("check", "--hook")}]}]}}


SECRET_KEYS = ("SONORA_HARNESS_TOKEN", "SONORA_TOKEN")


def public_env(env):
    """The part of the launch env that may be written to disk. The token
    reaches the MCP server through the env Claude Code inherits from the
    spawned process (ADR-0047 'Auth and exposure')."""
    return {k: v for k, v in env.items() if k not in SECRET_KEYS}


def mcp_config(env):
    env = public_env(env)
    return {"mcpServers": {"harness": {
        "command": sys.executable,
        "args": [os.path.join(TOOLS_DIR, "harness_mcp.py")],
        "env": env}}}


def run_env(name, task_id, feature, harness_dir, port, token, result_path):
    return {"SONORA_AGENT_NAME": name, "SONORA_HARNESS": str(harness_dir),
            "SONORA_HARNESS_PORT": str(port), "SONORA_HARNESS_TOKEN": token,
            "SONORA_TASK": task_id, "SONORA_FEATURE": feature or "",
            "SONORA_BROKER": f"127.0.0.1:{port}",
            "SONORA_TOKEN": token, "SONORA_RESULT_PATH": str(result_path)}


def new_token():
    return secrets.token_hex(32)


def write_run_files(run_dir, env):
    os.makedirs(run_dir, exist_ok=True)
    mcp = os.path.join(run_dir, "mcp.json")
    settings = os.path.join(run_dir, "settings.json")
    with open(mcp, "w", encoding="utf-8") as f:
        json.dump(mcp_config(env), f, indent=1)
    with open(settings, "w", encoding="utf-8") as f:
        json.dump(hook_settings(os.path.join(TOOLS_DIR, "harness.py")), f,
                  indent=1)
    return mcp, settings


def build_prompt(task, run_id, name, kind, result_path, extra=""):
    lines = [
        f"You are {name} ({kind}) in the SonoraOS harness.",
        f"task: {task['id']}  backlog: {task.get('backlog_id') or '-'}  "
        f"feature: {task.get('feature_id') or '-'}",
        f"branch: {task['branch']}  worktree: {task.get('worktree') or '-'}",
        f"reserved numbers: adr={task.get('adr_no')} "
        f"protocol={task.get('protocol_no')}",
        f"run: {run_id}",
        f"When finished write result.json to: {result_path}",
        "Schema: role, task, status (done|fail|blocked), summary, commit, "
        "branch, findings, followups, unverified, and needs_owner (with "
        "status blocked, only when the owner alone can unblock it: a "
        "decision with no recommended default, or the host), and "
        "open_parts (a closure with no code: each part of the progress "
        "item it leaves open; cite the item id in summary).",
    ]
    if task.get("brief"):
        lines += ["", task["brief"]]
    if task.get("attempts"):
        lines += ["", "This is a relaunch: continue from `git log` and "
                  "`git diff origin/main...HEAD`; do not start over."]
    if task.get("note"):
        lines += ["", "note: " + task["note"]]
    if extra:
        lines += ["", extra]
    return "\n".join(lines)


class GitWorktrees:
    """One worktree per task under .claude/worktrees/<task>."""

    def __init__(self, root, base="origin/main"):
        self.root, self.base = root, base

    def path(self, task_id):
        return os.path.join(self.root, ".claude", "worktrees",
                            re.sub(r"[^\w.-]", "_", task_id))

    def _exists(self, ref):
        return subprocess.run(
            ["git", "-C", self.root, "rev-parse", "--verify", "-q", ref],
            capture_output=True).returncode == 0

    def ensure(self, task_id, branch, base=None):
        """`base` is where a new branch starts (a contract's sub-branch for a
        dependant); a base that does not exist yet falls back to main."""
        wt = self.path(task_id)
        if os.path.isdir(wt):
            return wt
        os.makedirs(os.path.dirname(wt), exist_ok=True)
        start = base if base and self._exists(base) else self.base
        cmd = ["git", "-C", self.root, "worktree", "add"]
        cmd += [wt, branch] if self._exists(branch) \
            else ["-b", branch, wt, start]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            held = holder_of(r.stderr)
            if held:    # a stale checkout of the branch (wt_holder.py)
                raise BranchHeld(held[0], held[1], r.stderr.strip())
            raise RuntimeError("git worktree add: " + r.stderr.strip())
        return wt

    def ensure_pr(self, key, branch, start=None):
        """Worktree for an adopted PR, at the PR's head on origin, every time
        a fixer starts (the last fixer's commits were pushed by the daemon).
        The local branch is train/<branch>: the PR's own name may be checked
        out in another worktree, which git refuses twice. `start` is where a
        branch not yet on origin begins (a bundle starts from main)."""
        wt = self.path(key)
        local = f"train/{branch}"

        def git(*a, cwd=None):
            r = subprocess.run(["git", "-C", cwd or self.root, *a],
                               capture_output=True, text=True)
            if r.returncode:
                raise RuntimeError(f"git {a[0]}: " + r.stderr.strip())

        ref = f"origin/{branch}"
        try:
            git("fetch", "-q", "origin",
                f"+refs/heads/{branch}:refs/remotes/origin/{branch}")
        except RuntimeError:
            if not start:
                raise
            git("fetch", "-q", "origin")
            ref = start
        if not os.path.isdir(wt):
            os.makedirs(os.path.dirname(wt), exist_ok=True)
            git("worktree", "add", "-B", local, wt, ref)
        else:
            # Leftovers of a fixer that died before committing are dropped:
            # what counts is on origin.
            git("reset", "-q", "--hard", cwd=wt)
            git("checkout", "-q", "-B", local, ref, cwd=wt)
            git("clean", "-qfd", cwd=wt)
        return wt

    def remove(self, task_id):
        subprocess.run(["git", "-C", self.root, "worktree", "remove",
                        "--force", self.path(task_id)], capture_output=True)


def git_head(worktree):
    r = subprocess.run(["git", "-C", worktree, "rev-parse", "HEAD"],
                       capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def spawn(argv, env, cwd, stream_path):
    full = dict(os.environ)
    full.update(env)
    for k in FORBIDDEN_ENV:
        full.pop(k, None)
    secrets_ = [full[k] for k in SECRET_KEYS if full.get(k)]
    kw = {}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    else:
        kw["start_new_session"] = True
    proc = subprocess.Popen(argv, cwd=cwd, env=full, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT,
                            stdin=subprocess.DEVNULL, **kw)
    open(stream_path, "ab").close()
    proc.pump = threading.Thread(target=_pump, daemon=True,
                                 args=(proc.stdout, stream_path, secrets_))
    proc.pump.start()
    return proc


def redact(data, secrets_):
    for sec in secrets_:
        data = data.replace(sec.encode(), b"***")
    return data


def _pump(src, path, secrets_):
    """Copy the child's output to the stream log with secrets replaced."""
    with src, open(path, "ab") as out:
        for line in iter(src.readline, b""):
            out.write(redact(line, secrets_))
            out.flush()


def kill_tree(pid):
    # pid 1 is init and our own group is the daemon: a test run with a fake
    # pid=1 made the supervisor killpg the CI runner (2026-11-08, #515).
    # A pid that is one of our own threads is refused too (#946).
    if proctree.protected(pid):
        return
    if os.name == "nt":
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(pid)],
                       capture_output=True)
        return
    try:
        pg = os.getpgid(pid)
        if pg <= 1 or pg == os.getpgrp():
            os.kill(pid, signal.SIGKILL)   # never our own group or init's
        else:
            os.killpg(pg, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass


def pid_alive(pid):
    if not pid:
        return False
    if os.name == "nt":
        import ctypes
        k32 = ctypes.windll.kernel32
        h = k32.OpenProcess(0x1000, False, int(pid))  # QUERY_LIMITED_INFO
        if not h:
            return False
        code = ctypes.c_ulong()
        ok = k32.GetExitCodeProcess(h, ctypes.byref(code))
        k32.CloseHandle(h)
        return bool(ok) and code.value == 259  # STILL_ACTIVE
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True
