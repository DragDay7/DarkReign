"""Run the game in Windows Sandbox without controlling the host desktop."""

import argparse
from contextlib import contextmanager
import re
from datetime import datetime, timezone
import json
import shutil
import stat
from pathlib import Path
import subprocess
import tempfile
import time
import uuid
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
CURRENT = ROOT / "artifacts/sandbox/current"
EXCHANGE = CURRENT / "exchange"
CONFIG = CURRENT / "DarkReignRE.wsb"
LIFECYCLE = CURRENT / "lifecycle.json"
NATIVE_BIN = CURRENT / "native-bin"
NATIVE_MODE = "native"
RESEARCH_MODE = "research"


@contextmanager
def worker_lifecycle_claim():
    """Serialize worker restart and request publication without breaking stale claims."""
    path = EXCHANGE / "worker-lifecycle.claim"
    token = uuid.uuid4().hex
    with path.open("x", encoding="ascii") as claim:
        claim.write(token)
    try:
        yield
    finally:
        if path.read_text(encoding="ascii") != token:
            raise RuntimeError("Lifecycle claim changed; no automatic removal.")
        path.unlink()


def write_json(path, value):
    temporary = path.with_suffix(".tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def configuration(root, mode=RESEARCH_MODE):
    config = ET.Element("Configuration")
    for name, value in {
        "vGPU": "Disable", "Networking": "Disable", "AudioInput": "Disable",
        "VideoInput": "Disable", "PrinterRedirection": "Disable",
        "ClipboardRedirection": "Disable", "MemoryInMB": "4096",
    }.items():
        ET.SubElement(config, name).text = value
    mappings = ET.SubElement(config, "MappedFolders")
    game_mappings = (
        (root / "runtime/future-of-war", r"C:\DarkReignRE\Source\FutureOfWar", True),
        (root / "artifacts/sandbox/current/native-bin", r"C:\DarkReignRE\Source\Bin", True),
    ) if mode == NATIVE_MODE else (
        (root / "runtime/game", r"C:\DarkReignRE\Source\Game", True),
        (root / "artifacts/build/Release", r"C:\DarkReignRE\Source\Bin", True),
    )
    for source, destination, read_only in (
        *game_mappings,
        (root / "tools", r"C:\DarkReignRE\Source\Tools", True),
        (root / "artifacts/sandbox/current/exchange", r"C:\DarkReignRE\Exchange", False),
    ):
        mapping = ET.SubElement(mappings, "MappedFolder")
        ET.SubElement(mapping, "HostFolder").text = str(source.resolve())
        ET.SubElement(mapping, "SandboxFolder").text = destination
        ET.SubElement(mapping, "ReadOnly").text = str(read_only).lower()
    logon = ET.SubElement(config, "LogonCommand")
    ET.SubElement(logon, "Command").text = (
        r'powershell.exe -NoProfile -ExecutionPolicy Bypass -File '
        r'C:\DarkReignRE\Source\Tools\sandbox-guest.ps1'
    )
    ET.indent(config)
    return ET.tostring(config, encoding="unicode") + "\n"


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def worker_generation(session, worker):
    sid = session.get("session")
    if not isinstance(sid, str) or not re.fullmatch("[0-9a-f]{32}", sid) or worker.get("session") != sid:
        raise RuntimeError("Worker session identity invalid.")
    generation = session.get("generation")
    if (not isinstance(generation, str) or not re.fullmatch("[0-9a-f]{32}", generation)
            or worker.get("generation") != generation):
        raise RuntimeError("Worker generation mismatch; incomplete lifecycle transition.")
    return generation


def current_worker():
    session = read_json(EXCHANGE / "session.json")
    worker = read_json(EXCHANGE / "worker.json")
    if worker["session"] != session["session"]:
        raise RuntimeError("Worker belongs to an older Sandbox session.")
    worker_generation(session, worker)
    heartbeat = datetime.fromisoformat(worker["heartbeat"].replace("Z", "+00:00"))
    if (datetime.now(timezone.utc) - heartbeat).total_seconds() > 20:
        raise RuntimeError("Sandbox worker is stale or stopped; open the prepared Sandbox.")
    return worker


def wsb_command(arguments, timeout=20):
    executable = shutil.which("wsb.exe")
    if not executable:
        raise RuntimeError("The supported wsb.exe CLI is required; no legacy process-control fallback.")
    result = subprocess.run([executable, *arguments, "--raw"], cwd=ROOT,
                            capture_output=True, encoding="utf-8-sig", errors="replace", timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"wsb failed ({result.returncode}): {result.stdout} {result.stderr}")
    return json.loads(result.stdout) if result.stdout.strip() else {}


def sandbox_environments():
    result = wsb_command(["list"])
    environments = result.get("WindowsSandboxEnvironments")
    if not isinstance(environments, list):
        raise RuntimeError("Unrecognized wsb list response; no lifecycle action will be taken.")
    return environments


def prepare(mode=RESEARCH_MODE):
    if sandbox_environments():
        raise RuntimeError("A Sandbox environment exists; refusing to replace its session or files.")
    if mode == NATIVE_MODE:
        from project import NATIVE_EXE, plain_metadata, validate_native_stage

        validate_native_stage()
        native_binary = ROOT / "artifacts/build/Release" / NATIVE_EXE
        plain_metadata(native_binary, stat.S_ISREG)
    elif not (ROOT / "runtime/game/dark").is_dir() or not (ROOT / "artifacts/build/Release").is_dir():
        raise RuntimeError("Build Release and prepare the local game assets first.")
    try:
        worker = current_worker()
    except (OSError, ValueError, KeyError, RuntimeError):
        worker = None
    if worker and worker["state"] not in ("stopped", "failed") and mode != NATIVE_MODE:
        raise RuntimeError("An isolated worker is already active; shut it down before preparing again.")
    EXCHANGE.mkdir(parents=True, exist_ok=True)
    if mode == NATIVE_MODE:
        NATIVE_BIN.mkdir(exist_ok=True)
        plain_metadata(NATIVE_BIN, stat.S_ISDIR)
        if any(path.name != NATIVE_EXE for path in NATIVE_BIN.iterdir()):
            raise RuntimeError(f"Unexpected entry in native Sandbox binary mapping: {NATIVE_BIN}")
        target = NATIVE_BIN / NATIVE_EXE
        if target.exists() or target.is_symlink():
            plain_metadata(target, stat.S_ISREG)
        with tempfile.TemporaryDirectory(prefix="native-bin-", dir=CURRENT) as folder:
            temporary = Path(folder) / NATIVE_EXE
            shutil.copyfile(native_binary, temporary)
            temporary.replace(target)
    # Fixed current outputs only. Do not retain requests or captures from old sessions.
    for path in EXCHANGE.iterdir():
        if path.is_file():
            path.unlink()
    session_id = uuid.uuid4().hex
    write_json(EXCHANGE / "session.json", {"session": session_id, "generation": session_id, "mode": mode})
    CONFIG.write_text(configuration(ROOT, mode), encoding="utf-8")
    print(CONFIG)


def open_sandbox(mode=RESEARCH_MODE):
    if sandbox_environments():
        raise RuntimeError("A Sandbox environment already exists; no restart or termination will be attempted.")
    if mode == NATIVE_MODE or not CONFIG.is_file():
        prepare(mode)
    config = CONFIG.read_text(encoding="utf-8")
    if ET.fromstring(config).findtext("vGPU") != "Disable":
        raise RuntimeError("GPU sharing must be disabled; prepare the current configuration first.")
    session = read_json(EXCHANGE / "session.json")
    if session.get("mode", RESEARCH_MODE) != mode:
        raise RuntimeError(f"Sandbox is prepared for a different mode; run prepare --mode {mode}.")
    if mode == NATIVE_MODE and config != configuration(ROOT, mode):
        raise RuntimeError("The native Sandbox configuration does not match its dedicated mappings.")
    lifecycle = {"id": str(uuid.uuid4()), "session": session["session"], "mode": mode,
                 "state": "starting", "gpu_sharing": False}
    write_json(LIFECYCLE, lifecycle)
    try:
        lifecycle["start_result"] = wsb_command(
            ["start", "--id", lifecycle["id"], "--config", config], timeout=120)
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
        lifecycle.update(state="start_failed", error=str(error))
        write_json(LIFECYCLE, lifecycle)
        raise
    lifecycle["state"] = "started"
    write_json(LIFECYCLE, lifecycle)
    # The supported client establishes the guest's interactive session. No host
    # activation, synthetic host input, service control, or process-name killing.
    with (CURRENT / "connect.log").open("w", encoding="utf-8") as log:
        subprocess.Popen([shutil.which("wsb.exe"), "connect", "--id", lifecycle["id"], "--raw"],
                         cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
    print(f"Sandbox {lifecycle['id']} started with GPU sharing disabled. Use wait for guest readiness.")


def close_sandbox():
    lifecycle = read_json(LIFECYCLE)
    if lifecycle["session"] != read_json(EXCHANGE / "session.json")["session"]:
        raise RuntimeError("Lifecycle record does not match this project session; refusing to stop anything.")
    sandbox_id = str(uuid.UUID(lifecycle["id"]))
    wsb_command(["stop", "--id", sandbox_id], timeout=60)
    lifecycle["state"] = "closed"
    write_json(LIFECYCLE, lifecycle)
    print(f"Closed only project Sandbox {sandbox_id} through the supported API.")


def start_worker():
    with worker_lifecycle_claim():
        _start_worker()


def _start_worker():
    lifecycle = read_json(LIFECYCLE)
    if lifecycle["session"] != read_json(EXCHANGE / "session.json")["session"]:
        raise RuntimeError("Sandbox lifecycle/session mismatch.")
    # A missing or stale heartbeat is not evidence that a worker is dead.
    # Require its explicit terminal state before launching another one.
    worker = read_json(EXCHANGE / "worker.json")
    if worker["session"] != lifecycle["session"]:
        raise RuntimeError("Guest worker/session mismatch; no restart will be attempted.")
    if worker["state"] not in ("stopped", "failed"):
        raise RuntimeError("Guest worker is already active; no restart will be attempted.")
    session = read_json(EXCHANGE / "session.json")
    if worker.get("running") is not False:
        raise RuntimeError("A running worker cannot be restarted.")
    worker_generation(session, worker)
    if (EXCHANGE / "request.json").exists():
        raise RuntimeError("A request is in flight; no worker start.")
    session["generation"] = uuid.uuid4().hex
    write_json(EXCHANGE / "session.json", session)
    # Restart only the cooperative guest worker, never the VM or host services.
    (EXCHANGE / "worker.json").unlink(missing_ok=True)
    command = (r'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe -NoProfile -ExecutionPolicy Bypass '
               r'-File C:\DarkReignRE\Source\Tools\sandbox-guest.ps1 -Generation ' + session["generation"])
    # exec may remain attached to the long-lived guest worker. Its output is
    # captured without waiting on or terminating the CLI/VM process.
    with (CURRENT / "worker-start.log").open("w", encoding="utf-8") as log:
        subprocess.Popen([shutil.which("wsb.exe"), "exec", "--id", str(uuid.UUID(lifecycle["id"])),
                          "--run-as", "ExistingLogin", "--command", command, "--raw"],
                         cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
    print("Guest worker requested through the existing interactive Sandbox session.")


def send(command, timeout=30):
    if command.get("action") in ("click", "menu-action") and command.get("reviewed") is not True:
        raise RuntimeError("Mouse clicks require visual review (--reviewed); use Space, never a blind intro click.")
    with worker_lifecycle_claim():
        if command.get("action") == "launch" and read_json(EXCHANGE / "session.json").get("mode") == NATIVE_MODE:
            raise RuntimeError("Comparison launches are unavailable in the native Sandbox.")
        worker = current_worker()
        if worker["state"] != "ready":
            raise RuntimeError(f"Sandbox worker is {worker['state']}.")
        request = EXCHANGE / "request.json"
        if request.exists():
            raise RuntimeError("A request is pending; inspect its result before sending another.")
        command = dict(command, id=uuid.uuid4().hex, session=worker["session"], generation=worker.get("generation"))
        write_json(request, command)
    deadline = time.monotonic() + timeout
    result = EXCHANGE / "result.json"
    while time.monotonic() < deadline:
        try:
            value = read_json(result)
            if value["id"] == command["id"]:
                print(json.dumps(value, indent=2))
                if not value["ok"]:
                    raise RuntimeError(value["error"])
                return value
        except (FileNotFoundError, PermissionError, json.JSONDecodeError):
            pass
        time.sleep(0.2)
    raise TimeoutError("Guest command timed out; no host input fallback was attempted.")


def wait_ready(timeout):
    deadline = time.monotonic() + timeout
    last_error = "Guest has not reported readiness."
    while time.monotonic() < deadline:
        try:
            worker = current_worker()
        except (OSError, ValueError, KeyError, RuntimeError) as error:
            last_error = str(error)
        else:
            if worker["state"] == "ready":
                print(json.dumps(worker, indent=2))
                return
            if worker["state"] in ("failed", "stopped"):
                raise RuntimeError(f"Guest worker is {worker['state']}; inspect exchange logs.")
            last_error = f"Guest worker is {worker['state']}."
        time.sleep(1)
    raise TimeoutError(f"Sandbox startup timed out: {last_error}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    for name in ("prepare", "open"):
        command = commands.add_parser(name)
        command.add_argument("--mode", choices=(RESEARCH_MODE, NATIVE_MODE), default=RESEARCH_MODE)
    for name in ("close", "worker-start", "status", "inspect", "probe", "focus", "stop", "shutdown"):
        commands.add_parser(name)
    action = commands.add_parser("menu-action", help="Named mouse action after visually inspecting the guest; no Construction Kit target")
    action.add_argument("target", choices=("quit", "credits", "previous", "darker", "brighter"))
    action.add_argument("--reviewed", action="store_true", required=True, help="Confirm the current guest screen was visually reviewed")
    place = commands.add_parser("place")
    place.add_argument("--width", type=int, default=640)
    place.add_argument("--height", type=int, default=480)
    capture = commands.add_parser("capture")
    capture.add_argument("--desktop", action="store_true", help="Capture the guest desktop, never the host.")
    wait = commands.add_parser("wait")
    wait.add_argument("--timeout", type=int, choices=range(1, 181), default=120, metavar="1..180")
    launch = commands.add_parser("launch")
    launch.add_argument("--mode", choices=("baseline", "hybrid"), default="baseline")
    launch.add_argument("--re-hooks", action="store_true")
    launch.add_argument("--compatibility", choices=("none", "cnc-ddraw"), default="cnc-ddraw")
    launch.add_argument("--timeout", type=int, choices=range(1, 1201), default=300, metavar="1..1200")
    key = commands.add_parser("key", help="Guest-only keyboard input; Space may safely skip intro without visual approval")
    key.add_argument("key", choices=("escape", "enter", "space", "tab", "pause"))
    key.add_argument("--window-messages", action="store_true")
    for name in ("click", "move"):
        pointer = commands.add_parser(name)
        pointer.add_argument("x", type=int)
        pointer.add_argument("y", type=int)
        pointer.add_argument("--relative", action="store_true")
        pointer.add_argument("--window-messages", action="store_true")
        if name == "click":
            pointer.add_argument("--button", choices=("left","right"), default="left")
            pointer.add_argument("--reviewed", action="store_true", required=True, help="Confirm the current guest screen and intended target were visually reviewed")
    args = parser.parse_args()
    if args.action in ("click", "move") and args.relative and args.window_messages:
        parser.error("--relative and --window-messages are mutually exclusive")
    if args.action == "prepare":
        prepare(args.mode)
    elif args.action == "open":
        open_sandbox(args.mode)
    elif args.action == "close":
        close_sandbox()
    elif args.action == "worker-start":
        start_worker()
    elif args.action == "status":
        print(json.dumps(current_worker(), indent=2))
    elif args.action == "wait":
        wait_ready(args.timeout)
    else:
        if args.action == "launch" and args.re_hooks and args.mode != "hybrid":
            parser.error("--re-hooks requires a hybrid launch")
        send(vars(args))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, RuntimeError, TimeoutError, subprocess.TimeoutExpired) as error:
        raise SystemExit(str(error))
