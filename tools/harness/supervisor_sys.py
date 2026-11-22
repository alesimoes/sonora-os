"""What the supervisor touches outside the store: processes, the heavy lock
directory, the disk and the owner's desktop. One class, so the tests hand
the checks a fake with the same surface (tests/test_supervisor.py).

The lock directory is read directly (tools/build-slot.sh --list prints the
same files): a holder is slot-N/owner, a waiter is wait/<prio>-<ns>-<pid>,
both `key=value` per line as describe() in build-slot.sh writes them.
"""
import os
import shutil
import subprocess
import sys
import time

from . import docker_heal, launcher, lock_path, lock_probe, supervisor_dash

HOST_KIND = "win" if os.name == "nt" else "linux"


def lock_dir(env=None):
    """Where build-slot.sh keeps the lock on this host (its lock_dir())."""
    env = os.environ if env is None else env
    if env.get("SONORA_HEAVY_DIR"):
        return env["SONORA_HEAVY_DIR"]
    if os.name == "nt":
        base = env.get("LOCALAPPDATA") or os.path.join(
            env.get("USERPROFILE", ""), "AppData", "Local")
        return os.path.join(base, "sonora", "build-lock")
    return "/var/tmp/sonora-build-lock"


def _kv(path):
    out = {}
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                k, _, v = line.rstrip("\n").partition("=")
                if k:
                    out[k] = v
    except OSError:
        return None
    return out


def posix(path):
    """C:\\x, C:/x and /c/x compare equal; case-folded on Windows; a posix
    path is resolved through symlinks (lock_path.norm)."""
    return lock_path.norm(path)


def under(path, root):
    p, r = posix(path), posix(root)
    return bool(p) and (p == r or p.startswith(r + "/"))


def process_created(pid):
    """A live process's creation time (epoch seconds); None when there is
    no such process or it cannot be read (lock_probe.is_holder)."""
    try:
        if os.name == "nt":
            return _created_nt(int(pid))
        return _created_linux(int(pid))
    except (OSError, ValueError, IndexError):
        return None


def declare_k32(k32, wintypes, c_void_p):
    """HANDLE types on the calls that take or return one: ctypes defaults to
    a C int, which cuts a 64-bit handle."""
    handle = wintypes.HANDLE
    k32.OpenProcess.restype = handle
    k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    k32.GetExitCodeProcess.restype = wintypes.BOOL
    k32.GetExitCodeProcess.argtypes = [handle, c_void_p]
    k32.GetProcessTimes.restype = wintypes.BOOL
    k32.GetProcessTimes.argtypes = [handle] + [c_void_p] * 4
    k32.CloseHandle.restype = wintypes.BOOL
    k32.CloseHandle.argtypes = [handle]


def _created_nt(pid):
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.WinDLL("kernel32", use_last_error=True) \
        if hasattr(ctypes, "WinDLL") else ctypes.windll.kernel32
    declare_k32(k32, wintypes, ctypes.c_void_p)
    h = k32.OpenProcess(0x1000, False, pid)  # QUERY_LIMITED_INFORMATION
    if not h:
        return None
    try:
        code = wintypes.DWORD()
        if not k32.GetExitCodeProcess(h, ctypes.byref(code)) or code.value != 259:
            return None   # exited (STILL_ACTIVE is 259)
        t = [wintypes.FILETIME() for _ in range(4)]
        if not k32.GetProcessTimes(h, *[ctypes.byref(x) for x in t]):
            return None
        ft = (t[0].dwHighDateTime << 32) | t[0].dwLowDateTime
        return ft / 1e7 - 11644473600.0   # 100 ns since 1601 -> epoch
    finally:
        k32.CloseHandle(h)


def _created_linux(pid):
    with open(f"/proc/{pid}/stat") as f:
        # Field 22, counted after the ")" that ends the command name.
        ticks = int(f.read().rsplit(")", 1)[1].split()[19])
    with open("/proc/stat") as f:
        btime = next(int(l.split()[1]) for l in f if l.startswith("btime"))
    return btime + ticks / os.sysconf("SC_CLK_TCK")


class RealSys:
    def __init__(self, lock=None, clock=time.time, notifier=None):
        self.lock = lock or lock_dir()
        self.clock = clock
        self._notify = notifier or desktop_notify

    # -- processes -----------------------------------------------------
    def pid_alive(self, pid, kind=None):
        """None when the pid belongs to another kind of host (a WSL pid seen
        from Windows) and cannot be probed."""
        if kind and kind != HOST_KIND:
            return None
        return launcher.pid_alive(pid)

    def kill(self, pid):
        launcher.kill_tree(pid)

    def container_running(self, name):
        """True/False; None when docker does not answer in time."""
        try:
            r = subprocess.run(["docker", "inspect", "-f", "{{.State.Running}}",
                                name], capture_output=True, text=True,
                               timeout=30, creationflags=getattr(
                                   subprocess, "CREATE_NO_WINDOW", 0))
        except (OSError, subprocess.TimeoutExpired):
            return None
        return r.returncode == 0 and r.stdout.strip() == "true"

    def container_kill(self, name):
        try:
            subprocess.run(["docker", "kill", name], capture_output=True,
                           timeout=60, creationflags=getattr(
                               subprocess, "CREATE_NO_WINDOW", 0))
        except (OSError, subprocess.TimeoutExpired):
            pass

    def entry_alive(self, entry):
        """A lock entry's liveness (lock_probe.entry_alive)."""
        return lock_probe.entry_alive(entry, HOST_KIND, launcher.pid_alive,
                                      self.container_running, process_created)

    def kill_entry(self, entry):
        return lock_probe.kill_entry(entry, HOST_KIND, launcher.kill_tree,
                                     self.container_kill, process_created)

    # -- the heavy lock --------------------------------------------------
    def lock_entries(self):
        """[{role: holds|waits, path, pid, kind, prio, start, cwd, cmd}]"""
        out = []
        try:
            names = sorted(os.listdir(self.lock))
        except OSError:
            return out
        for n in names:
            if not n.startswith("slot-"):
                continue
            d = os.path.join(self.lock, n)
            kv = _kv(os.path.join(d, "owner"))
            if kv is None:
                try:
                    age = self.clock() - os.stat(d).st_mtime
                except OSError:
                    continue
                kv = {"pid": "", "claiming": "1", "start": str(
                    int(self.clock() - age))}
            out.append(self._entry("holds", d, kv))
        wait = os.path.join(self.lock, "wait")
        try:
            tickets = sorted(os.listdir(wait))
        except OSError:
            tickets = []
        for t in tickets:
            p = os.path.join(wait, t)
            kv = _kv(p)
            if kv is not None:
                out.append(self._entry("waits", p, kv))
        return out

    @staticmethod
    def _entry(role, path, kv):
        def num(k):
            v = kv.get(k, "")
            return int(v) if v.isdigit() else None
        return {"role": role, "path": path, "pid": num("pid"),
                "kind": kv.get("kind", ""), "prio": num("prio"),
                "start": num("start"), "cwd": kv.get("cwd", ""),
                "cmd": kv.get("cmd", ""), "claiming": bool(kv.get("claiming")),
                "winpid": num("winpid"), "container": kv.get("container", "")}

    @classmethod
    def _still_same(cls, entry):
        """The entry on disk is still the one that was probed. The probe
        (docker inspect, a kill) can take long enough for the slot to pass
        to a new holder; deleting by path would remove that holder."""
        path = entry["path"]
        owner = path if entry["role"] == "waits" else os.path.join(path, "owner")
        kv = _kv(owner)
        if entry.get("claiming"):
            return kv is None
        if kv is None:
            return False
        now = cls._entry(entry["role"], path, kv)
        return all(now[k] == entry.get(k)
                   for k in ("pid", "start", "winpid", "container"))

    def lock_remove(self, entry):
        """A waiter's ticket is one file; a holder is its slot directory.
        Kept (False) when the entry changed owner since it was read."""
        if not self._still_same(entry):
            return False
        try:
            if entry["role"] == "waits":
                os.remove(entry["path"])
            else:
                shutil.rmtree(entry["path"], ignore_errors=True)
            return True
        except OSError:
            return False

    # -- disk ----------------------------------------------------------
    def disk_free_gb(self, path):
        try:
            return shutil.disk_usage(path).free / 1e9
        except OSError:
            return None

    # -- the owner -----------------------------------------------------
    def dash_up(self, port):
        return supervisor_dash.probe(port)

    def dash_start(self, port, repo_root):
        return supervisor_dash.start(repo_root, port)

    def docker_restart(self):
        return docker_heal.restart_docker_desktop()

    def notify(self, title, text):
        try:
            self._notify(title, text)
            return True
        except Exception:  # a lost toast must never stop a check
            return False


def desktop_notify(title, text, timeout=15):
    """Best effort, no third-party module: a Windows toast through
    PowerShell (msg.exe as the fallback), notify-send on Linux."""
    title, text = title[:80], text[:400]
    # A test run (or SONORA_NO_DESKTOP_NOTIFY=1) never raises a real toast:
    # a simulated low disk once sent the owner ~200 critical alerts.
    if "unittest" in sys.modules or os.environ.get("SONORA_NO_DESKTOP_NOTIFY"):
        return
    if sys.platform == "win32":
        ps = (
            "[Windows.UI.Notifications.ToastNotificationManager, "
            "Windows.UI.Notifications, ContentType = WindowsRuntime] > $null;"
            "$x=[Windows.UI.Notifications.ToastNotificationManager]::"
            "GetTemplateContent([Windows.UI.Notifications."
            "ToastTemplateType]::ToastText02);"
            "$t=$x.GetElementsByTagName('text');"
            "$t.Item(0).AppendChild($x.CreateTextNode($env:SONORA_N_TITLE))"
            ">$null;$t.Item(1).AppendChild($x.CreateTextNode("
            "$env:SONORA_N_TEXT))>$null;"
            "[Windows.UI.Notifications.ToastNotificationManager]::"
            "CreateToastNotifier('SonoraOS harness').Show("
            "[Windows.UI.Notifications.ToastNotification]::new($x))")
        env = dict(os.environ, SONORA_N_TITLE=title, SONORA_N_TEXT=text)
        # No console window flashes on the owner's screen for each toast.
        hidden = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        r = subprocess.run(["powershell", "-NoProfile", "-NonInteractive",
                            "-Command", ps], env=env, capture_output=True,
                           timeout=timeout, creationflags=hidden)
        if r.returncode != 0:
            subprocess.run(["msg.exe", "*", "/TIME:30",
                            f"{title}\n{text}"], capture_output=True,
                           timeout=timeout, creationflags=hidden)
        return
    subprocess.run(["notify-send", "-u", "critical", title, text],
                   capture_output=True, timeout=timeout)
