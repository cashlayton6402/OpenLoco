#!/usr/bin/env python3
"""Run the real simulator shell script with synthetic tools, never an Apple SDK."""

import json
import os
from pathlib import Path
import plistlib
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
BASH = os.environ.get("OPENLOCO_TEST_BASH", "bash")
MOCK = r'''
import json, os, pathlib, struct, sys, runpy, time
args = sys.argv[1:]
root = pathlib.Path(os.environ["OPENLOCO_MOCK_ROOT"])
mode = os.environ["OPENLOCO_MOCK_MODE"]
with (root / "calls.jsonl").open("a") as log:
    log.write(json.dumps(args) + "\n")
if args[0] == "xcodebuild" and "build-for-testing" in args:
    if mode == "runner-build-failure": sys.exit(22)
elif args[0] == "xcodebuild" and "test-without-building" in args:
    if mode == "launch-failure": sys.exit(23)
    data = root / "container/Library/Application Support/OpenLoco"
    data.mkdir(parents=True, exist_ok=True)
    fixtures = runpy.run_path(str(root / "layout-fixtures.py"))
    result = fixtures["baseline"](portrait=mode != "letterboxed-result")
    print("OpenLoco rotation ready: " + result["layoutSession"], flush=True)
    if mode in ("failed-result", "console-failure"):
        result.update(passed=False,stage="wait-for-cancel-dismissal",failureReason="transition-timeout")
    (data / "ios-smoke-progress.json").write_text(json.dumps(result))
    if mode != "missing-result":
        (data / "ios-smoke-result.json").write_text(json.dumps(result))
    else:
        time.sleep(30)  # Parent's synthetic clock reaches its deadline immediately.
        sys.exit(0)
    # Model the actual two-way app/UI-runner handshake, not a preprinted success.
    def wait_ack(step):
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            path = data / "ios-layout-ack.json"
            if path.is_file():
                ack = json.loads(path.read_text())
                if ack == dict(session=result["layoutSession"], step=step): return
            time.sleep(0.01)
        raise RuntimeError("Synthetic runner did not receive " + step)
    wait_ack("baseline-captured")
    assert (root / "baseline-captured").is_file(), "Host released baseline before capture"
    print("OpenLoco baseline accepted: " + result["layoutSession"], flush=True)
    wait_ack("setup")
    # A 250-second synthetic capture must not consume the next 240-second wait.
    elapsed = int((root / "baseline-captured").read_text())
    (root / "rotation-wait.json").write_text(json.dumps(dict(start=elapsed, deadline=elapsed+240)))
    for snapshot in fixtures["snapshots"](result):
        if mode == "rotation-denied" and snapshot["layoutStep"] == "landscape-left":
            snapshot.update(passed=False, failureReason="geometry-settle-timeout", interfaceOrientation=1)
        (data / ("ios-layout-" + snapshot["layoutStep"] + ".json")).write_text(json.dumps(snapshot))
    (data / "ios-layout-complete.json").write_text(json.dumps(dict(layoutVersion=2,passed=True,session=result["layoutSession"],stepsCompleted=6)))
    if mode == "runner-failure": sys.exit(65)
elif args[:2] == ["--sdk", "iphonesimulator"]:
    print("26.2")
elif args[:3] == ["simctl", "list", "runtimes"]:
    print(json.dumps({"runtimes":[{"isAvailable":True,"identifier":"com.apple.CoreSimulator.SimRuntime.iOS-26-2","version":"26.2","supportedArchitectures":["x86_64"]}]}))
elif args[:3] == ["simctl", "list", "devicetypes"]:
    print(json.dumps({"devicetypes":[{"productFamily":"iPad","identifier":"com.apple.CoreSimulator.SimDeviceType.iPad-Pro-11-inch-M4"}]}))
elif args[:2] == ["simctl", "create"]:
    print("synthetic-device-only")
elif args[:2] == ["simctl", "get_app_container"]:
    print((root / "container").as_posix())
elif args[:2] == ["simctl", "io"]:
    # PNG metadata fixture only, not a screenshot of a running application.
    if mode == "screenshot-failure":
        sys.exit(24)
    size = (1668,2420)
    if pathlib.Path(args[-1]).parent.name == "layout":
        size = (2420,1668) if pathlib.Path(args[-1]).stem in ("landscape-left", "landscape-right") else (1668,2420)
    pathlib.Path(args[-1]).write_bytes(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + struct.pack(">II",*size))
    if pathlib.Path(args[-1]).name == "setup-screen.png":
        (root / "baseline-captured").write_text("250" if mode == "slow-baseline" else "0")
elif args[:2] == ["simctl", "spawn"]:
    if mode == "console-failure":
        sys.exit(25)
    print("Synthetic simulator console")
elif len(args) > 1 and args[1] in ("terminate", "shutdown", "delete"):
    assert args[2] == "synthetic-device-only", "Attempt to clean up another device"
'''


class SimulatorScriptTests(unittest.TestCase):
    def run_script(self, mode):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        project = root / "project"
        scripts = project / "scripts"
        scripts.mkdir(parents=True)
        for name in ("smoke-ios-simulator.sh", "ios-build-common.sh", "verify-ios-evidence.py", "check-ios-layout.py"):
            shutil.copyfile(ROOT / "scripts" / name, scripts / name)
        shutil.copyfile(ROOT / "scripts/tests/ios-layout-fixtures.py", root / "layout-fixtures.py")
        shutil.copytree(ROOT / "scripts/tests/ios-rotation", scripts / "tests/ios-rotation")
        build = project / "build/ios-simulator-intel/evidence"
        build.mkdir(parents=True)
        app = root / "OpenLoco.app"
        app.mkdir()
        (app / "Info.plist").write_bytes(plistlib.dumps({"CFBundleIdentifier": "io.openloco.ios.development"}))
        (build / "app-path.txt").write_text(app.as_posix())
        (build / "setup-screen.png").write_bytes(b"stale screenshot")
        (build / "ios-smoke-result.json").write_text('{"passed":true}')
        tools = root / "tools"
        tools.mkdir()
        python = shlex.quote(Path(sys.executable).as_posix())
        (tools / "mock.py").write_text(MOCK)
        if os.name == "nt":
            (tools / "xcrun.cmd").write_text(f'@echo off\n"{sys.executable}" "{tools / "mock.py"}" %*\n')
        wrappers = {
            "python3": f'#!/usr/bin/env bash\nexec {python} "$@"\n',
            "uname": '#!/usr/bin/env bash\ncase "$1" in -s) echo Darwin;; -m) echo x86_64;; *) exit 2;; esac\n',
            "xcrun": f'#!/usr/bin/env bash\nexec {python} {shlex.quote((tools / "mock.py").as_posix())} "$@"\n',
            "xcodebuild": f'#!/usr/bin/env bash\nexec {python} {shlex.quote((tools / "mock.py").as_posix())} xcodebuild "$@"\n',
        }
        for name, text in wrappers.items():
            path = tools / name
            path.write_text(text, newline="\n")
            path.chmod(0o755)
        env = os.environ.copy()
        env.update(OPENLOCO_MOCK_ROOT=str(root), OPENLOCO_MOCK_MODE=mode,
                   PATH=str(tools) + os.pathsep + env["PATH"])
        # Advance the parent shell's elapsed clock instead of waiting 300 real
        # seconds for the missing-result scenario. All calls are synthetic.
        command = 'export PATH="$(cd "$1" && pwd):$PATH"; sleep() { command sleep 0.5; SECONDS=$((SECONDS + 300)); }; export -f sleep; source "$0"'
        run = subprocess.run([BASH, "-c", command, (scripts / "smoke-ios-simulator.sh").as_posix(), tools.as_posix()],
                             env=env, capture_output=True, text=True, timeout=60)
        if mode == "runner-build-failure":
            return run, build
        self.assertTrue((build / "simulator-environment.txt").is_file(), run.stdout + run.stderr)
        self.assertTrue((build / "simulator-phases.txt").is_file())
        calls = [json.loads(line) for line in (root / "calls.jsonl").read_text().splitlines()]
        cleanup = [call for call in calls if len(call) > 1 and call[1] in ("terminate", "shutdown", "delete")]
        self.assertEqual([call[1] for call in cleanup], ["terminate", "shutdown", "delete"])
        screen = next(i for i, call in enumerate(calls) if call[:2] == ["simctl", "io"])
        terminate = next(i for i, call in enumerate(calls) if call[:2] == ["simctl", "terminate"])
        self.assertLess(screen, terminate)
        self.assertFalse(any(call[:2] == ["simctl", "launch"] for call in calls), "Only XCUITest may launch the app")
        for call in (call for call in calls if call[0] == "xcodebuild"):
            self.assertIn("CODE_SIGNING_ALLOWED=NO", call)
            self.assertIn("CODE_SIGNING_REQUIRED=NO", call)
            self.assertIn("CODE_SIGN_IDENTITY=", call)
            self.assertIn("iphonesimulator", call)
            self.assertNotIn("-allowProvisioningUpdates", call)
        return run, build

    def test_success(self):
        run, evidence = self.run_script("success")
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertTrue(json.loads((evidence / "ios-smoke-result.json").read_text())["passed"])
        self.assertTrue((evidence / "ios-smoke-progress.json").is_file())
        self.assertNotEqual((evidence / "setup-screen.png").read_bytes(), b"stale screenshot")
        self.assertTrue(json.loads((evidence / "layout/summary.json").read_text())["passed"])
        self.assertEqual((evidence / "ui-rotation-exit-code.txt").read_text().strip(), "0")

    def test_slow_baseline_does_not_consume_rotation_wait(self):
        run, evidence = self.run_script("slow-baseline")
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        root = evidence.parents[3]
        timing = json.loads((root / "rotation-wait.json").read_text())
        self.assertEqual(timing, dict(start=250, deadline=490))
        self.assertTrue(json.loads((evidence / "layout/summary.json").read_text())["passed"])

    def test_runner_failure_cannot_be_hidden_by_native_success(self):
        run, evidence = self.run_script("runner-failure")
        self.assertEqual(run.returncode, 65, run.stdout + run.stderr)
        self.assertTrue(json.loads((evidence / "layout/summary.json").read_text())["passed"])
        self.assertEqual((evidence / "ui-rotation-exit-code.txt").read_text().strip(), "65")

    def test_rejected_rotation_stops_before_resize(self):
        run, evidence = self.run_script("rotation-denied")
        self.assertNotEqual(run.returncode, 0)
        summary = json.loads((evidence / "layout/summary.json").read_text())
        self.assertFalse(summary["passed"])
        self.assertEqual(summary["steps"], [])
        self.assertTrue((evidence / "layout/landscape-left.png").is_file())
        self.assertFalse((evidence / "layout/resize-wide.png").exists())

    def test_runner_build_failure_prevents_simulator_creation(self):
        run, evidence = self.run_script("runner-build-failure")
        self.assertEqual(run.returncode, 22, run.stdout + run.stderr)
        self.assertFalse((evidence / "simulator-environment.txt").exists())

    def test_failed_result_retains_reason(self):
        run, evidence = self.run_script("failed-result")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("wait-for-cancel-dismissal", (evidence / "screen-validation.txt").read_text())
        self.assertFalse(json.loads((evidence / "ios-smoke-result.json").read_text())["passed"])

    def test_portrait_success(self):
        run, evidence = self.run_script("portrait-success")
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        self.assertIn('"orientation": "portrait"', (evidence / "screen-validation.txt").read_text())

    def test_old_letterboxing_is_still_rejected(self):
        run, evidence = self.run_script("letterboxed-result")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Screenshot and drawable sizes differ", (evidence / "screen-validation.txt").read_text())

    def test_launch_failure_preserves_exit_code(self):
        run, evidence = self.run_script("launch-failure")
        self.assertEqual(run.returncode, 23, run.stdout + run.stderr)
        self.assertFalse((evidence / "ios-smoke-result.json").exists())
        self.assertTrue((evidence / "simulator-console.txt").is_file())

    def test_screenshot_failure_preserves_exit_code(self):
        run, evidence = self.run_script("screenshot-failure")
        self.assertEqual(run.returncode, 24, run.stdout + run.stderr)
        self.assertTrue((evidence / "ios-smoke-result.json").is_file())

    def test_diagnostic_failure_cannot_mask_test_failure(self):
        run, _ = self.run_script("console-failure")
        self.assertNotEqual(run.returncode, 0)

    def test_missing_result_retains_progress(self):
        run, evidence = self.run_script("missing-result")
        self.assertEqual(run.returncode, 1, run.stdout + run.stderr)
        self.assertFalse((evidence / "ios-smoke-result.json").exists())
        self.assertTrue((evidence / "ios-smoke-progress.json").is_file())
        self.assertIn("300 seconds", run.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
