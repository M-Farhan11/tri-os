"""Boots the real TriOS image in headless QEMU and checks what it prints.

The kernel mirrors its screen to the serial port, which QEMU writes to a file.
Commands are typed as emulated key presses through QEMU's control socket (QMP),
so the keyboard driver is tested as well.
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

TIMEOUT = 20

# Characters whose QEMU key name differs from the character itself.
KEYS = {
    " ": "spc", "\n": "ret", "\b": "backspace", "-": "minus", "=": "equal",
    ".": "dot", ",": "comma", "/": "slash", ";": "semicolon", "'": "apostrophe",
    "[": "bracket_left", "]": "bracket_right", "\\": "backslash",
}
SHIFTED = {
    "+": "equal", "*": "8", "_": "minus", "!": "1", "?": "slash", ":": "semicolon",
    "(": "9", ")": "0", "%": "5", "&": "7", "#": "3", "@": "2", '"': "apostrophe",
}


class VM:
    def __init__(self, qemu, image):
        self.dir = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.log = os.path.join(self.dir.name, "serial.log")
        disk = os.path.join(self.dir.name, "disk.img")
        shutil.copyfile(image, disk)  # tests never touch the built image
        with socket.socket() as probe:  # ask the OS for a free port
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        self.process = subprocess.Popen([
            qemu, "-display", "none", "-no-reboot", "-m", "64",
            "-drive", f"format=raw,file={disk}",
            "-serial", f"file:{self.log}",
            "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
        ])
        deadline = time.time() + TIMEOUT
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), 1)
                break
            except OSError:
                if time.time() > deadline or self.process.poll() is not None:
                    self.close()
                    raise RuntimeError("QEMU did not start")
                time.sleep(0.1)
        self.sock.settimeout(TIMEOUT)
        self.reader = self.sock.makefile("r")
        self.reader.readline()  # greeting
        self.qmp("qmp_capabilities")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def qmp(self, command, **arguments):
        message = {"execute": command, "arguments": arguments}
        self.sock.sendall((json.dumps(message) + "\n").encode())
        while True:
            reply = json.loads(self.reader.readline())
            if "error" in reply:
                raise RuntimeError(reply["error"])
            if "return" in reply:
                return reply["return"]

    def output(self):
        try:
            with open(self.log, "rb") as f:
                return f.read().decode("latin-1").replace("\r", "")
        except FileNotFoundError:
            return ""

    def wait_for(self, text, start=0):
        deadline = time.time() + TIMEOUT
        while time.time() < deadline:
            output = self.output()[start:]
            if text in output:
                return output
            time.sleep(0.02)
        raise AssertionError(f"timed out waiting for {text!r}; got:\n{self.output()[start:]}")

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        self.dir.cleanup()


def check(output, *expected):
    for text in expected:
        assert text in output, f"expected {text!r} in:\n{output}"


# --- Tests: every function named test_* runs in its own fresh VM -------------

def test_boot(vm):
    check(vm.wait_for("reported by the BIOS"), "TriOS stage 2", "TriOS kernel", "Boot OK")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--image", default="build/trios.img")
    parser.add_argument("-k", default="", help="only run tests containing this text")
    args = parser.parse_args()

    tests = [(n, f) for n, f in globals().items() if n.startswith("test_") and args.k in n]
    failed = 0
    for name, function in tests:
        try:
            with VM(args.qemu, args.image) as vm:
                function(vm)
            print(f"PASS {name}", flush=True)
        except Exception as error:
            failed += 1
            print(f"FAIL {name}: {error}", flush=True)
    print(f"{len(tests) - failed}/{len(tests)} passed")
    return 1 if failed or not tests else 0


if __name__ == "__main__":
    sys.exit(main())
