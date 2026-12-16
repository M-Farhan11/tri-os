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
PROMPT = "trios> "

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

    def key(self, name, shift=False):
        events = [(name, True), (name, False)]
        if shift:
            events = [("shift", True), *events, ("shift", False)]
        self.qmp("input-send-event", events=[
            {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": code}}}
            for code, down in events])
        time.sleep(0.02)  # the emulated keyboard only queues 16 bytes

    def type(self, text):
        for c in text:
            if c in SHIFTED:
                self.key(SHIFTED[c], shift=True)
            elif c.isupper():
                self.key(c.lower(), shift=True)
            else:
                self.key(KEYS.get(c, c))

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

    def ready(self):
        self.wait_for(PROMPT)

    def run(self, line):
        """Types a command and returns what it printed."""
        start = len(self.output())
        self.type(line + "\n")
        output = self.wait_for("\n" + PROMPT, start)
        return output.split("\n", 1)[1].rsplit(PROMPT, 1)[0]

    def wait_for_exit(self):
        self.process.wait(TIMEOUT)

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        self.dir.cleanup()


def check(output, *expected):
    for text in expected:
        assert text in output, f"expected {text!r} in:\n{output}"


def equal(actual, expected):
    assert actual == expected, f"expected {expected!r}, got {actual!r}"


# --- Tests: every function named test_* runs in its own fresh VM -------------

def test_boot(vm):
    check(vm.wait_for(PROMPT), "TriOS stage 2", "32-bit kernel", "Boot OK", "Type 'help'")


def test_boot_logo(vm):
    output = vm.wait_for(PROMPT)
    check(output, "| || '__| | | |", "[#####---------------]  25%  Memory map read",
          "[##########----------]  50%  A20 line enabled", "[##################--]  90%  Kernel loaded",
          "[####################] 100%  Entering 32-bit mode")


def test_keyboard(vm):
    vm.ready()
    equal(vm.run("echo Hello, World! 1+2*(3-4)=x_"), "Hello, World! 1+2*(3-4)=x_\n")
    equal(vm.run("echo  two  spaces"), "two  spaces\n")
    equal(vm.run("echo abX\bc"), "abc\n")


def test_exception_shows_panic(vm):
    vm.ready()
    vm.qmp("inject-nmi")
    check(vm.wait_for("System halted."), "KERNEL PANIC: Non-maskable interrupt", "vector=2", "eip=0010")


def test_system_commands(vm):
    vm.ready()
    check(vm.run("help"), "System", "echo", "crash")
    check(vm.run("help echo"), "Print text", "Usage: echo <text>")
    check(vm.run("about"), "Assembly")
    check(vm.run("uptime"), "Up 00:00:")
    equal(vm.run("clear"), "")
    equal(vm.run("color yellow blue"), "")
    check(vm.run("color nope"), "Unknown color")
    check(vm.run("color red red"), "must differ")
    check(vm.run("nonsense"), "Unknown command: nonsense")
    equal(vm.run(""), "")


def test_history(vm):
    vm.ready()
    vm.run("echo first")
    vm.run("echo second")
    check(vm.run("history"), "1  echo first", "2  echo second", "3  history")
    start = len(vm.output())
    for key in ("up", "up", "up", "down", "ret"):  # history, second, first, second
        vm.key(key)
    check(vm.wait_for("\n" + PROMPT, start), "\nsecond\n")


def test_long_line_is_limited(vm):
    vm.ready()
    equal(vm.run("echo " + "a" * 200), "a" * 122 + "\n")


def test_crash(vm):
    vm.ready()
    vm.type("crash\n")
    check(vm.wait_for("System halted."), "KERNEL PANIC: Divide error", "vector=0", "ecx=00000000")


def test_reboot(vm):
    vm.ready()
    vm.type("reboot\n")
    vm.wait_for_exit()  # QEMU runs with -no-reboot, so a reset ends it


def test_halt(vm):
    vm.ready()
    vm.type("halt\n")
    vm.wait_for_exit()


def test_calc(vm):
    vm.ready()
    for expression, expected in {
        "2 + 3": "5 (0x00000005)", "2 - 3": "-1 (0xffffffff)", "-6 * 7": "-42 (0xffffffd6)",
        "-7 / 2": "-3 (0xfffffffd) remainder -1", "17 % 5": "2 (0x00000002)",
        "0x10 + 1": "17 (0x00000011)", "5 / 0": "Error: division by zero",
        "2147483647 + 1": "Error: the result does not fit in 32 bits",
        "-2147483648 / -1": "Error: the result does not fit in 32 bits",
        "65536 * 65536": "Error: the result does not fit in 32 bits",
        "4294967296 + 1": "Not a 32-bit number. Use decimal or 0x hexadecimal.",
        "12a + 1": "Not a 32-bit number. Use decimal or 0x hexadecimal.",
        "1 ? 1": "Unknown operator: ?",
    }.items():
        equal(vm.run("calc " + expression), expected + "\n")
    check(vm.run("calc 1"), "Usage: calc <a> <+ - * / %> <b>")


def test_asm_commands(vm):
    vm.ready()
    check(vm.run("cpuid"), "Vendor:", "Features: fpu")
    check(vm.run("regs"), "cs=0008 ds=0010 ss=0010", "eip=0010", "IF=1 DF=0")
    equal(vm.run("strlen hello world"), "11\n")
    check(vm.run("strlen"), "Usage: strlen <text>")


def test_memory_commands(vm):
    vm.ready()
    before = vm.run("mem")
    check(before, "Heap at 0x001", "usable", "reserved")
    output = vm.run("memtest")
    check(output, "Memory test passed")
    assert "FAILED" not in output, output
    equal(vm.run("mem"), before)  # no leak


def test_hexdump(vm):
    vm.ready()
    boot_sector = vm.run("hexdump 0x7c00 16")
    check(boot_sector, "00007c00  ea 05 7c 00 00")  # JMP 0000:7C05
    check(vm.run("hexdump 0x7dfe 2"), "55 aa")
    equal(len(vm.run("hexdump 0x7c00 256").splitlines()), 16)
    check(vm.run("hexdump 0x7c00 257"), "must be 1 to 256")
    check(vm.run("hexdump 0xffffffff 2"), "past the end")
    check(vm.run("hexdump xyz"), "Not a number")


def test_files(vm):
    vm.ready()
    check(vm.run("ls"), "welcome.txt", "1 files")
    check(vm.run("cat welcome.txt"), "Welcome to TriOS!")
    before = vm.run("mem")
    equal(vm.run("write notes hello  world"), "")
    equal(vm.run("append notes second line"), "")
    equal(vm.run("cat notes"), "hello  world\nsecond line\n")
    check(vm.run("ls"), "    25  notes", "2 files")
    equal(vm.run("write notes replaced"), "")
    equal(vm.run("cat notes"), "replaced\n")
    equal(vm.run("rm notes"), "")
    equal(vm.run("mem"), before)  # deleting gives all memory back
    equal(vm.run("cat notes"), "notes: file not found\n")
    equal(vm.run("rm notes"), "notes: file not found\n")
    check(vm.run("write onlyname"), "Usage: write <file> <text>")
    check(vm.run("write " + "n" * 24 + " x"), "1 to 23 characters")


def test_file_limit(vm):
    vm.ready()
    for i in range(31):  # welcome.txt already uses one of the 32 slots
        equal(vm.run(f"write f{i} x"), "")
    equal(vm.run("write extra x"), "extra: too many files (limit 32)\n")
    equal(vm.run("append f0 y"), "")  # existing files still work
    vm.run("rm f5")
    equal(vm.run("write extra x"), "")


def ticks_used(vm, name):
    """The TICKS column of `ps` for the first task with this name."""
    for line in vm.run("ps").splitlines():
        if line.split()[1] == name:
            return int(line.split()[3])
    raise AssertionError(f"no task {name!r}")


def test_preemption(vm):
    vm.ready()
    before = vm.run("mem")
    check(vm.run("ps"), "0  shell", "running")
    equal(vm.run("start counter"), "Started counter as task 1\n")
    first = ticks_used(vm, "counter")  # this program never gives up the CPU itself
    time.sleep(0.5)
    equal(vm.run("echo still here"), "still here\n")
    assert ticks_used(vm, "counter") > first, "the counter got no CPU time"
    check(vm.run("memtest"), "Memory test passed")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    assert "counter" not in vm.run("ps")
    equal(vm.run("mem"), before)  # the stack was freed


def test_sleeping_task(vm):
    vm.ready()
    vm.run("start clock")
    time.sleep(1)
    check(vm.run("ps"), "1  clock      sleeping")
    assert ticks_used(vm, "clock") < 10, "a sleeping task must not use the CPU"
    # Character cells at the top right of the screen: white on blue digits.
    check(vm.run("hexdump 0xb808e 16"), "30 1f 30 1f 3a 1f 30 1f 30 1f 3a 1f 30 1f")


def test_task_finishes(vm):
    vm.ready()
    before = vm.run("mem")
    start = len(vm.output())
    vm.run("start countdown")
    check(vm.wait_for("countdown: finished", start), "countdown: 3", "countdown: 2", "countdown: 1")
    check(vm.run("ps"), "1  countdown  finished")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    equal(vm.run("mem"), before)


def test_task_errors(vm):
    vm.ready()
    equal(vm.run("kill 0"), "The shell cannot be stopped\n")
    for task in ("1", "8", "-1", "99999"):
        equal(vm.run("kill " + task), f"No task with id {task}\n")
    check(vm.run("kill abc"), "Not a task id")
    check(vm.run("kill"), "Usage: kill <id>")
    check(vm.run("start nope"), "Unknown program: nope")


def test_many_tasks(vm):
    vm.ready()
    before = vm.run("mem")
    for i in range(1, 8):
        equal(vm.run("start counter"), f"Started counter as task {i}\n")
    check(vm.run("start clock"), "too many tasks")
    equal(vm.run("echo ok"), "ok\n")  # seven busy tasks and the shell still answers
    equal(vm.run("kill 4"), "Task 4 stopped\n")
    equal(vm.run("start clock"), "Started clock as task 4\n")
    for i in range(1, 8):
        vm.run(f"kill {i}")
    equal(vm.run("mem"), before)
    vm.type("crash\n")
    check(vm.wait_for("System halted."), "Divide error")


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
