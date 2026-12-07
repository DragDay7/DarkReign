from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET
from contextlib import nullcontext

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import sandbox
import project


class SandboxTests(unittest.TestCase):
    def test_blind_mouse_clicks_refuse_before_contacting_guest(self):
        with mock.patch.object(sandbox, 'current_worker') as worker, mock.patch.object(sandbox, 'write_json') as write:
            for action in ('click', 'menu-action'):
                with self.subTest(action=action), self.assertRaisesRegex(RuntimeError, 'Mouse clicks require visual review'):
                    sandbox.send({'action': action, 'x': 0, 'y': 0, 'relative': True})
            worker.assert_not_called()
            write.assert_not_called()

    def test_space_movement_and_reviewed_actions_need_no_receipts_or_references(self):
        for arguments in (['key', 'space'], ['move', '-4096', '-4096', '--relative'],
                          ['click', '560', '710', '--relative', '--reviewed'], ['menu-action', 'quit', '--reviewed'],
                          ['click','0','0','--relative','--button','right','--reviewed']):
            with self.subTest(arguments=arguments), mock.patch.object(sys, 'argv', ['sandbox.py', *arguments]), \
                 mock.patch.object(sandbox, 'send') as send:
                sandbox.main()
                send.assert_called_once()
                self.assertNotIn('observation', send.call_args.args[0])

    def test_cli_refuses_unreviewed_mouse_and_has_no_construction_kit_target(self):
        for arguments in (['click', '0', '0', '--relative'], ['menu-action', 'quit'],
                          ['menu-action', 'construction-kit', '--reviewed']):
            with self.subTest(arguments=arguments), mock.patch.object(sys, 'argv', ['sandbox.py', *arguments]), \
                 mock.patch('sys.stderr'), mock.patch.object(sandbox, 'send') as send:
                with self.assertRaises(SystemExit):
                    sandbox.main()
                send.assert_not_called()

    def test_focus_never_primes_space_or_mouse_and_capture_is_read_only(self):
        source = (sandbox.ROOT / 'tools/desktop.ps1').read_text()
        focus = source[source.index("if ($Action -in @('Focus',"):source.index("    if ($Action -eq 'Key') {")]
        self.assertIn('SetForegroundWindow', focus)
        self.assertIn('$foregroundWindow -ne $window', focus)
        self.assertIn('$foregroundOwner -ne $ProcessId', focus)
        self.assertIn('keybd_event(0x12, 0x38, 0', focus)
        self.assertIn('keybd_event(0x12, 0x38, 2', focus)
        self.assertNotIn('keybd_event([byte]$KeyCode', focus)
        self.assertNotIn('mouse_event', focus)
        self.assertNotIn('AttachThreadInput', source)
        key = source[source.index("    if ($Action -eq 'Key') {"):source.index("    if ($Action -eq 'MenuAction') {")]
        self.assertIn('keybd_event', key)
        self.assertNotIn('mouse_event', key)
        capture = source[source.index("if ($Action -eq 'Capture')"):]
        self.assertNotIn('keybd_event', capture)
        self.assertNotIn('mouse_event', capture)
        self.assertNotIn('SetForegroundWindow', capture)

    def test_launch_confirms_guest_focus_before_reporting_success(self):
        source = (sandbox.ROOT / 'tools/sandbox-guest.ps1').read_text()
        launch = source[source.index("                'launch' {"):source.index("                'focus' {")]
        self.assertIn("Invoke-Desktop -DesktopArguments @('-Action', 'Focus')", launch)
        self.assertNotIn("'-Action', 'Key'", launch)
        self.assertNotIn("'-Action', 'Click'", launch)

    def test_cli_re_hooks_requires_hybrid(self):
        for mode in ("baseline", "hybrid"):
            with self.subTest(mode=mode), mock.patch.object(
                sys, "argv", ["sandbox.py", "launch", "--mode", mode, "--re-hooks"]
            ), mock.patch("sys.stderr"), mock.patch.object(sandbox, "send") as send:
                if mode == "baseline":
                    with self.assertRaises(SystemExit):
                        sandbox.main()
                    send.assert_not_called()
                else:
                    sandbox.main()
                    self.assertIs(send.call_args.args[0]["re_hooks"], True)

    def test_project_cli_rejects_retired_launch_modes(self):
        for args in (["--mode", "baseline"], ["--mode", "hybrid"], ["--re-hooks"]):
            with self.subTest(args=args), mock.patch.object(
                sys, "argv", ["project.py", "run", *args]
            ), mock.patch("sys.stderr"), mock.patch.object(project, "launch_native") as launch:
                with self.assertRaises(SystemExit):
                    project.main()
                launch.assert_not_called()

    def test_only_exchange_is_writable_and_no_host_devices_are_shared(self):
        config = ET.fromstring(sandbox.configuration(sandbox.ROOT))
        self.assertEqual(config.findtext("vGPU"), "Disable")
        for setting in ("Networking", "ClipboardRedirection", "AudioInput",
                        "VideoInput", "PrinterRedirection"):
            self.assertEqual(config.findtext(setting), "Disable")
        writable = [folder for folder in config.findall("MappedFolders/MappedFolder")
                    if folder.findtext("ReadOnly") == "false"]
        self.assertEqual(len(writable), 1)
        self.assertEqual(writable[0].findtext("SandboxFolder"), r"C:\DarkReignRE\Exchange")
        self.assertIn("sandbox-guest.ps1", config.findtext("LogonCommand/Command"))

    def test_json_exchange_roundtrip(self):
        with tempfile.TemporaryDirectory(dir=sandbox.ROOT / "artifacts") as folder:
            path = Path(folder) / "request.json"
            sandbox.write_json(path, {"action": "capture", "id": "test"})
            self.assertEqual(sandbox.read_json(path), {"action": "capture", "id": "test"})
            self.assertFalse(path.with_suffix(".tmp").exists())

    def test_stale_worker_cannot_receive_input(self):
        with mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "1"*32, "generation": "1"*32},
            {"session": "1"*32, "generation": "1"*32, "heartbeat": "2020-01-01T00:00:00Z", "state": "ready"},
        ]):
            with self.assertRaisesRegex(RuntimeError, "stale"):
                sandbox.current_worker()

    def test_previous_session_cannot_receive_input(self):
        with mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "current"}, {"session": "previous"},
        ]):
            with self.assertRaisesRegex(RuntimeError, "older"):
                sandbox.current_worker()

    def test_exiting_worker_cannot_satisfy_new_worker_readiness(self):
        with mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "1"*32, "generation": "2"*32},
            {"session": "1"*32, "generation": "1"*32, "state": "stopped"},
        ]):
            with self.assertRaisesRegex(RuntimeError, "generation"):
                sandbox.current_worker()

    def test_existing_sandbox_is_never_restarted_or_terminated_on_open(self):
        with mock.patch.object(sandbox.Path, "is_file", return_value=True), \
             mock.patch.object(sandbox, "sandbox_environments", return_value=[{"Id": "existing"}]), \
             mock.patch.object(sandbox, "wsb_command") as command, \
             mock.patch.object(sandbox.subprocess, "Popen") as process:
            with self.assertRaisesRegex(RuntimeError, "no restart or termination"):
                sandbox.open_sandbox()
            command.assert_not_called()
            process.assert_not_called()

    def test_close_refuses_mismatched_project_session(self):
        with mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "old", "id": "12345678-1234-1234-1234-1234567890ab"},
            {"session": "current"},
        ]), mock.patch.object(sandbox, "wsb_command") as command:
            with self.assertRaisesRegex(RuntimeError, "refusing to stop"):
                sandbox.close_sandbox()
            command.assert_not_called()

    def test_active_guest_worker_is_not_restarted(self):
        with mock.patch.object(sandbox,'worker_lifecycle_claim',return_value=nullcontext({})), mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "current", "id": "12345678-1234-1234-1234-1234567890ab"},
            {"session": "current"},
            {"session": "current", "state": "ready", "heartbeat": "2020-01-01T00:00:00Z"},
        ]), \
             mock.patch.object(sandbox.subprocess, "Popen") as process:
            with self.assertRaisesRegex(RuntimeError, "already active"):
                sandbox.start_worker()
            process.assert_not_called()

    def test_missing_worker_is_not_treated_as_permission_to_restart(self):
        with mock.patch.object(sandbox,'worker_lifecycle_claim',return_value=nullcontext({})), mock.patch.object(sandbox, "read_json", side_effect=[
            {"session": "current", "id": "12345678-1234-1234-1234-1234567890ab"},
            {"session": "current"}, FileNotFoundError("worker.json"),
        ]), mock.patch.object(sandbox.subprocess, "Popen") as process:
            with self.assertRaises(FileNotFoundError):
                sandbox.start_worker()
            process.assert_not_called()


class GenerationTests(unittest.TestCase):
    def test_worker_requires_explicit_matching_generation(self):
        session_id = "1" * 32
        generation = "2" * 32
        worker = {"session": session_id, "generation": generation}
        self.assertEqual(sandbox.worker_generation(worker, worker), generation)
        with self.assertRaisesRegex(RuntimeError, "generation"):
            sandbox.worker_generation({"session": session_id}, worker)


if __name__ == "__main__":
    unittest.main()
