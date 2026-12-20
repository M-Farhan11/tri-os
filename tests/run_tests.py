"""Boots the real TriOS image in headless QEMU and checks what it prints.

The kernel mirrors its screen to the serial port, which QEMU writes to a file.
Commands are typed as emulated key presses through QEMU's control socket (QMP),
so the keyboard driver is tested as well.
"""
import argparse
import json
import re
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
    " ": "spc", "\n": "ret", "\b": "backspace", "\t": "tab", "-": "minus", "=": "equal",
    ".": "dot", ",": "comma", "/": "slash", ";": "semicolon", "'": "apostrophe",
    "[": "bracket_left", "]": "bracket_right", "\\": "backslash",
}
SHIFTED = {
    "+": "equal", "*": "8", "_": "minus", "!": "1", "?": "slash", ":": "semicolon",
    "(": "9", ")": "0", "%": "5", "&": "7", "#": "3", "@": "2", '"': "apostrophe",
}


class VM:
    def __init__(self, qemu, image, disk_path=None, extra_args=None, gui=False):
        self.dir = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.log = os.path.join(self.dir.name, "serial.log")
        if disk_path is None:
            disk = os.path.join(self.dir.name, "disk.img")
            shutil.copyfile(image, disk)  # tests never touch the built image
        else:
            disk = disk_path
        with socket.socket() as probe:  # ask the OS for a free port
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        cmd = [
            qemu, "-display", "none", "-no-reboot", "-m", "64",
            "-drive", f"format=raw,file={disk}",
            "-serial", f"file:{self.log}",
            "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
        ]
        if not gui:
            cmd.extend(["-fw_cfg", "name=opt/trios,string=cli"])
        if extra_args:
            cmd.extend(extra_args)
        self.process = subprocess.Popen(cmd)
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

    def move_and_click(self, tx, ty):
        # Clamp PS/2 relative cursor to (0, 0) then step accurately to (tx, ty).
        for _ in range(13):
            self.qmp("input-send-event", events=[
                {"type": "rel", "data": {"axis": "x", "value": -100}},
                {"type": "rel", "data": {"axis": "y", "value": -100}},
            ])
            time.sleep(0.01)
        cx, cy = 0, 0
        while cx < tx or cy < ty:
            dx = min(80, tx - cx)
            dy = min(80, ty - cy)
            evs = []
            if dx: evs.append({"type": "rel", "data": {"axis": "x", "value": dx}})
            if dy: evs.append({"type": "rel", "data": {"axis": "y", "value": dy}})
            self.qmp("input-send-event", events=evs)
            cx += dx
            cy += dy
            time.sleep(0.01)
        time.sleep(0.02)
        self.qmp("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}])
        time.sleep(0.02)
        self.qmp("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": "left"}}])
        time.sleep(0.05)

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
    check(vm.wait_for(PROMPT), "TriOS stage 2", "32-bit kernel", "Boot OK", "MB usable", "Type 'help'")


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


def test_line_editing(vm):
    vm.ready()
    start = len(vm.output())
    vm.type("echo ac")
    vm.key("left")
    vm.type("b\n")
    check(vm.wait_for("\n" + PROMPT, start), "\nabc\n")

    start = len(vm.output())
    vm.type("echo abXc")
    vm.key("left")
    vm.key("backspace")
    vm.key("end")
    vm.type("\n")
    check(vm.wait_for("\n" + PROMPT, start), "\nabc\n")

    start = len(vm.output())
    vm.type("Xecho hi")
    vm.key("home")
    vm.key("delete")
    vm.key("end")
    vm.type("\n")
    check(vm.wait_for("\n" + PROMPT, start), "\nhi\n")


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
    out = vm.run("top")
    check(out, "cpu       CPU ", "% busy", "mem       RAM ", "tasks     ", "shell (")
    check(vm.run("sysinfo"), "time ", "uptime    Up 0 h", "disk      Disk ", "net       ", "security  Integrity")
    check(vm.run("win"), "windows: none")
    check(vm.run("alex open the calculator"), "inside a signed-in desktop session")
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
    check(vm.run("cpuid"), "Vendor:", "Features: fpu", "Brand:", "hypervisor:")
    check(vm.run("regs"), "cs=0008 ds=0010 ss=0010", "eip=001", "IF=1 DF=0")
    equal(vm.run("strlen hello world"), "11\n")
    check(vm.run("strlen"), "Usage: strlen <text>")
    out = vm.run("disasm asm_fill32")
    check(out, "57", "push edi", "mov edi, [esp+0x8]", "rep stosd", "pop edi", "ret")
    check(vm.run("disasm asm_rdtsc"), "0f31", "rdtsc")
    out = vm.run("disasm asm_sha256_compress 40")
    check(out, "bswap eax", "ror eax, 0x7", "shr edx, 0x3")
    check(vm.run("disasm 0x10"), "inside the kernel image")
    check(vm.run("disasm nothing"), "Unknown routine")
    out = vm.run("bench")
    check(out, "asm cycles", "memcpy 64 KB", "fill 64 KB", "blend 64 KB", "blend check      asm == C",
          "256 glyphs", "glyph check      asm == C", "strlen 4 KB")
    assert re.search(r"memcpy 64 KB\s+[1-9]\d*\s+[1-9]\d*\s+\d+\.\dx", out), out


def test_memory_commands(vm):
    vm.ready()
    before = vm.run("mem")
    check(before, "Heap at 0x001", "Physical:", "CR3=", "usable", "reserved")
    check(vm.run("pages"), "Paging active: CR3=0x")
    check(vm.run("pages 0x100000"), "0x00100000 -> phys 0x00100000 (mapped)")
    output = vm.run("memtest")
    check(output, "Memory test passed")
    assert "FAILED" not in output, output
    equal(vm.run("mem"), before)  # no leak


def test_paging_guard_page(vm):
    vm.ready()
    equal(vm.run("start counter"), "Started counter as task 1\n")
    check(vm.run("pages 0xe0003000"), "(mapped)")    # task 1 stack page
    check(vm.run("pages 0xe0002000"), "unmapped")    # task 1 guard page
    check(vm.run("hexdump 0xe0002000 4"), "not mapped")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    check(vm.run("pages 0xe0003000"), "unmapped")    # freed and unmapped on kill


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
    check(vm.run("write " + "n" * 48 + " x"), "1 to 47 characters")
    for i in range(1, 13):
        vm.run(f"append log line {i}")
    equal(vm.run("head log 2"), "line 1\nline 2\n")
    equal(vm.run("tail log 3"), "line 10\nline 11\nline 12\n")
    equal(vm.run("wc log"), "12 lines, 24 words, 87 bytes  log\n")
    check(vm.run("head log"), "line 10\n")
    check(vm.run("head log 0"), "Line count must be a positive number")
    check(vm.run("find LOG"), "/log\n")
    check(vm.run("find zzz"), "No paths contain")
    equal(vm.run("tail nothing"), "nothing: file not found\n")


def test_file_limit(vm):
    vm.ready()
    for i in range(63):  # welcome.txt already uses one of the 64 slots
        equal(vm.run(f"write f{i} x"), "")
    equal(vm.run("write extra x"), "extra: too many files (limit 64)\n")
    equal(vm.run("append f0 y"), "")  # existing files still work
    vm.run("rm f5")
    equal(vm.run("write extra x"), "")


def test_fs_v2_folders(vm):
    vm.ready()
    equal(vm.run("mkdir docs"), "")
    equal(vm.run("cd docs"), "")
    equal(vm.run("pwd"), "/docs\n")
    equal(vm.run("write guide.txt hello dirs"), "")
    check(vm.run("ls"), "guide.txt", "1 files")
    equal(vm.run("cd .."), "")
    equal(vm.run("pwd"), "/\n")
    equal(vm.run("rmdir docs"), "docs: directory not empty\n")
    equal(vm.run("rm docs/guide.txt"), "")
    equal(vm.run("rmdir docs"), "")


def test_file_utilities_and_disk(vm):
    vm.ready()
    check(vm.run("df"), "ATA disk:", "FS persistent=yes")
    equal(vm.run("touch empty.txt"), "")
    equal(vm.run("cat empty.txt"), "")
    equal(vm.run("write log.txt alpha line"), "")
    equal(vm.run("append log.txt beta match"), "")
    equal(vm.run("grep beta log.txt"), "beta match\n")
    equal(vm.run("cp log.txt copy.txt"), "")
    equal(vm.run("cat copy.txt"), "alpha line\nbeta match\n")
    equal(vm.run("mv copy.txt moved.txt"), "")
    equal(vm.run("cat copy.txt"), "copy.txt: file not found\n")
    equal(vm.run("cat moved.txt"), "alpha line\nbeta match\n")
    equal(vm.run("mv moved.txt log.txt"), "log.txt: destination file already exists\n")
    equal(vm.run("cp missing.txt out.txt"), "missing.txt: file not found\n")
    equal(vm.run("mv missing.txt out.txt"), "missing.txt: file not found\n")


def test_disk_persistence(qemu, image):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        disk = os.path.join(d, "persist.img")
        shutil.copyfile(image, disk)
        with VM(qemu, image, disk_path=disk) as vm1:
            vm1.ready()
            equal(vm1.run("write persist.txt survived reboot"), "")
            vm1.type("halt\n")
            vm1.wait_for_exit()
        with VM(qemu, image, disk_path=disk) as vm2:
            vm2.ready()
            equal(vm2.run("cat persist.txt"), "survived reboot\n")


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
    top = vm.run("top")  # a busy loop must show as CPU use, not idle time
    m = re.search(r"CPU (\d+)% busy.*busiest: counter (\d+)%", top)
    assert m and int(m.group(1)) >= 50 and int(m.group(2)) >= 50, top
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


def test_semaphores(vm):
    vm.ready()
    before = vm.run("mem")
    out = vm.run("semtest")
    check(out, "waiters block", "FIFO", "second waiter", "killed waiter", "value 2", "semtest: all passed")
    assert "FAIL" not in out, out
    assert "semwait" not in vm.run("ps")  # the helpers were cleaned up
    equal(vm.run("mem"), before)  # and their stacks freed


def test_producer_consumer_tasks(vm):
    vm.ready()
    before = vm.run("mem")
    check(vm.run("sem"), "demo not started", "start producer, start consumer")
    equal(vm.run("start producer"), "Started producer as task 1\n")
    time.sleep(2)  # 5 items at 5 per second: the buffer is full, so the producer waits for a free slot
    check(vm.run("ps"), "1  producer   blocked")
    out = vm.run("sem")
    check(out, "[1][2][3][4][5]   5/5 items", "empty      0      1\n", "full       5      -\n",
          "mutex      1      -\n", "Produced: 5   Consumed: 0", "Producer: task 1 (blocked)",
          "Consumer: not running")
    equal(vm.run("start consumer"), "Started consumer as task 2\n")
    time.sleep(1)
    check(vm.run("ps"), "1  producer", "2  consumer")
    consumed = lambda: int(re.search(r"Consumed: (\d+)", vm.run("sem")).group(1))
    first = consumed()
    time.sleep(1.5)  # the consumer takes an item every 500 ms
    assert consumed() > first, "the consumer must keep taking items"
    # Kill and restart both at different moments: whatever a task held is given back.
    for i in range(6):
        vm.run(f"kill {i % 2 + 1}")
        vm.run(f"start {'producer' if i % 2 == 0 else 'consumer'}")
        time.sleep(0.3)
    out = vm.run("sem")
    check(out, "Order errors: 0", "Producer: task 1", "Consumer: task 2")
    vm.run("kill 1")
    vm.run("kill 2")
    out = vm.run("sem")
    check(out, "mutex      1      -\n", "Producer: not running   Consumer: not running")
    # With no task inside, every slot is either free or holds an item.
    empty = int(re.search(r"empty +(\d+)", out).group(1))
    full = int(re.search(r"full +(\d+)", out).group(1))
    items = int(re.search(r"(\d)/5 items", out).group(1))
    equal((empty + full, full), (5, items))
    equal(vm.run("mem"), before)


def test_sched_fcfs_sjf(vm):
    vm.ready()
    out = vm.run("sched demo")
    fcfs, sjf = out.split("\nFCFS")[1], out.split("\nSJF")[1]
    check(out, "Process  Arrival  Burst  Priority", "P3       2        8      3")
    # FCFS runs in arrival order: P1 0-5, P2 5-8, P3 8-16, P4 16-22.
    check(fcfs, "| P1    | P2  | P3       | P4     |\n0       5     8          16       22\n",
          "Average waiting: 5.75   Average turnaround: 11.25")
    # SJF: at t=5 P2 (3) is shortest, at t=8 P4 (6) beats P3 (8).
    check(sjf, "| P1    | P2  | P4     | P3       |\n0       5     8        14         22\n",
          "Average waiting: 5.25   Average turnaround: 10.75")
    # Nothing has arrived at t=0 or t=5: the CPU idles.
    out = vm.run("sched 2:3:1 10:2:1")
    check(out, "| idle | P1  | idle  | P2 |\n0      2     5       10   12\n")
    # SJF tie on burst: P3 arrived before P2, so it goes first.
    check(vm.run("sched 0:4:1 2:2:1 1:2:1").split("\nSJF")[1], "| P1   | P3 | P2 |")
    # Long charts wrap to fit the 80-column screen.
    out = vm.run("sched " + " ".join(f"{i * 2}:99:1" for i in range(8)))
    assert max(len(line) for line in out.splitlines()) <= 80, out
    check(out, "| P8 ", "792")
    for bad in ("sched 1:2", "sched 0:0:1", "sched 0:5:10", "sched x:1:1", "sched " + " ".join(["0:1:1"] * 9)):
        check(vm.run(bad), "Usage: sched demo")


def sched_row(name, waiting, turnaround):
    """One line of the sched summary table."""
    return f"{name:<26} {waiting:<12} {turnaround}\n"


def test_sched_preemptive(vm):
    vm.ready()
    out = vm.run("sched demo")
    assert max(len(line) for line in out.splitlines()) <= 80, out
    srtf, prio = out.split("\nSRTF (")[1], out.split("\nPriority (preemptive, ")[1]
    # P2 (3 left) preempts P1 (4 left) at t=1; at t=8 P4 (6) beats P3 (8).
    check(srtf, "| P1 | P2  | P1   | P4     | P3       |\n0    1     4      8        14         22\n",
          "Average waiting: 5.00   Average turnaround: 10.50")
    # P2 (priority 1) preempts P1 (2) at t=1; at t=4 P1 beats P4 (both 2) by arriving first.
    check(prio, "| P1 | P2  | P1   | P4     | P3       |\n", "Average waiting: 5.00   Average turnaround: 10.50")
    summary = out.split("\nAlgorithm")[1]
    check(summary, sched_row("FCFS", "5.75", "11.25"), sched_row("SJF", "5.25", "10.75"),
          sched_row("SRTF", "5.00", "10.50"), sched_row("Round Robin (q=2)", "9.75", "15.25"),
          sched_row("Priority (non-preemptive)", "5.25", "10.75"), sched_row("Priority (preemptive)", "5.00", "10.50"),
          "Best average waiting time (5.00): SRTF, Priority (preemptive)\n")
    # Mid-burst preemption: P2 arrives at t=2 shorter and higher priority, P1 is cut 2 units into 8.
    out = vm.run("sched 0:8:3 2:2:1")
    for title in ("\nSRTF (", "\nPriority (preemptive, "):
        check(out.split(title)[1], "| P1 | P2 | P1     |\n0    2    4        10\n",
              "Average waiting: 1.00   Average turnaround: 6.00")
    check(out.split("\nSJF")[1], "| P1       | P2 |\n")  # the non-preemptive version waits
    # Shorter but lower priority: only SRTF preempts.
    out = vm.run("sched 0:8:1 2:2:3")
    check(out.split("\nSRTF (")[1], "| P1 | P2 | P1     |\n")
    check(out.split("\nPriority (preemptive, ")[1], "| P1       | P2 |\n")
    # An equal newcomer does not preempt: at t=1 both have 3 left and the same priority.
    out = vm.run("sched 0:4:1 1:3:1")
    for title in ("\nSRTF (", "\nPriority (preemptive, "):
        check(out.split(title)[1], "| P1   | P2  |\n0      4     7\n")


def test_sched_rr_priority(vm):
    vm.ready()
    out = vm.run("sched demo")
    rr, prio, summary = out.split("\nRound Robin")[1], out.split("\nPriority")[1], out.split("\nAlgorithm")[1]
    # q=2, newcomers join the queue before the preempted process.
    check(rr, " (q=2)\n| P1 | P2 | P3 | P1 | P4 | P2 | P3 | P1 | P4 | P3 | P4 | P3 |\n"
              "0    2    4    6    8    10   11   13   14   16   18   20   22\n",
          "Average waiting: 9.75   Average turnaround: 15.25")
    # At t=5 P2 (priority 1) wins, at t=8 P4 (2) beats P3 (3).
    check(prio, "| P1    | P2  | P4     | P3       |\n", "Average waiting: 5.25   Average turnaround: 10.75")
    check(summary, sched_row("FCFS", "5.75", "11.25"), sched_row("SJF", "5.25", "10.75"),
          sched_row("Round Robin (q=2)", "9.75", "15.25"), sched_row("Priority (non-preemptive)", "5.25", "10.75"))
    out = vm.run("sched q=3 demo")
    check(out.split("\nRound Robin")[1], " (q=3)\n| P1  | P2  | P3  | P4  | P1 | P3  | P4  | P3 |\n",
          "Average waiting: 8.50   Average turnaround: 14.00")
    check(out, sched_row("Round Robin (q=3)", "8.50", "14.00"))
    # A process that runs again straight away is one cell, not three.
    check(vm.run("sched 0:5:1").split("\nRound Robin")[1], "| P1    |\n0       5\n")
    for bad in ("demo q=0", "demo q=21", "demo q=x", "demo q=", "demo q=2 q=3", "q=2", "demo 0:1:1"):
        check(vm.run("sched " + bad), "Usage: sched demo [q=N]")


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


def test_ring3_syscalls(vm):
    vm.ready()
    before = vm.run("mem")
    start = len(vm.output())
    vm.run("start userdemo")
    check(vm.wait_for("user ring3 pid=1", start), "user ring3 pid=1")
    check(vm.run("ps"), "1  userdemo   finished")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    equal(vm.run("mem"), before)


def test_ring3_fault_isolation(vm):
    vm.ready()
    before = vm.run("mem")
    start = len(vm.output())
    vm.run("start userfault")
    check(vm.wait_for("(terminated)", start), "[user task 1] Page fault", "cr2=00100000")
    equal(vm.run("echo kernel survived"), "kernel survived\n")
    check(vm.run("ps"), "1  userfault  finished")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    equal(vm.run("mem"), before)


def test_dmesg_and_tab_completion(vm):
    vm.ready()
    check(vm.run("dmesg"), "arch:", "mm:", "fs:", "task:")
    start = len(vm.output())
    vm.type("upt\t\n")  # completes to "uptime "
    check(vm.wait_for("\n" + PROMPT, start), "Up 00:00:")


def test_elf32_exec(vm):
    vm.ready()
    check(vm.run("exec welcome.txt"), "not a valid i386 ELF32 executable")
    equal(vm.run("mkelf hello.elf"), "")
    before = vm.run("mem")
    start = len(vm.output())
    vm.run("exec hello.elf")
    check(vm.wait_for("ELF32 OK", start), "ELF32 OK")
    check(vm.run("ps"), "1  hello.elf  finished")
    equal(vm.run("kill 1"), "Task 1 stopped\n")
    equal(vm.run("mem"), before)


def test_network_stack(qemu, image):
    with VM(qemu, image, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
        vm.ready()
        check(vm.run("net"), "NIC e1000", "link=up", "dhcp=ok", "IP=10.0.2.15", "GW=10.0.2.2")
        check(vm.run("ping 10.0.2.2"), "Reply from 10.0.2.2:")


def test_security_primitives(vm):
    vm.ready()
    check(vm.run("sectest"), "sectest PASS: sha256 auth lock acl")


def test_v3_security_and_diagnostics(vm):
    vm.ready()
    # Measured boot: the image was stamped by tools/manifest.py, so everything must match.
    check(vm.run("integrity"), "found (LBA 1000)", "Bootloader sectors: match",
          "Kernel code at boot: match", "unchanged since boot")
    # File integrity: baseline, tamper, detect.
    check(vm.run("fim"), "No baseline yet")
    check(vm.run("fim baseline"), "Baseline recorded")
    check(vm.run("fim"), "0 modified, 0 created, 0 deleted")
    equal(vm.run("write system/evil.cfg backdoor"), "")
    check(vm.run("fim"), "1 created", "CREATED", "evil.cfg")
    check(vm.run("cat system/audit.log"), "FIM_VIOLATION")
    # Firewall: an inbound ICMP deny rule drops the echo reply, and the hit is counted.
    check(vm.run("fw"), "Firewall ON")
    check(vm.run("fw add deny in icmp"), "Rule added")
    check(vm.run("fw"), "0  deny  in  icmp")
    check(vm.run("fw bogus"), "Usage: fw")
    check(vm.run("fw del 0"), "Rule removed")
    # Diagnostics report and priority scheduling come from live kernel counters.
    check(vm.run("diag"), "TriOS System Diagnostics Report", "Uptime:")
    equal(vm.run("start counter"), "Started counter as task 1\n")
    check(vm.run("nice 1 3"), "Task 1 priority 3")
    check(vm.run("nice 1 9"), "outside 1..4")
    check(vm.run("ps"), "PRI")
    equal(vm.run("kill 1"), "Task 1 stopped\n")


def test_firewall_blocks_ping(qemu, image):
    with VM(qemu, image, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
        vm.ready()
        check(vm.run("ping 10.0.2.2"), "Reply from 10.0.2.2:")
        check(vm.run("fw add deny out icmp"), "Rule added")
        check(vm.run("ping 10.0.2.2"), "Request timed out")
        check(vm.run("fw events"), "BLOCK out icmp 10.0.2.2")
        assert "hits 0" not in vm.run("fw"), "the deny rule recorded no hits"


def test_desktop_gui_boot_and_login(qemu, image):
    with VM(qemu, image, gui=True, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
        vm.wait_for("desktop: fb ready")
        ppm_path = os.path.join(vm.dir.name, "desktop.ppm")
        vm.qmp("screendump", filename=ppm_path)
        with open(ppm_path, "rb") as f:
            hdr = f.read(64)
        assert b"1024 768" in hdr, f"Expected 1024x768 framebuffer, got {hdr!r}"
        # Sign in as default admin (user already preselected on login card)
        vm.type("trios\n")
        vm.wait_for("desktop: login ok")
        vm.qmp("screendump", filename=ppm_path)
        assert os.path.getsize(ppm_path) > 1024 * 768 * 3, "Desktop framebuffer dump too small"


def test_desktop_apps_and_recovery_security(qemu, image):
    with VM(qemu, image, gui=True, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
        vm.wait_for("desktop: fb ready")
        # 1. Pre-login Recovery opens in read-only mode (Drop to CLI must be denied)
        vm.move_and_click(396, 528)
        vm.wait_for("desktop: recovery mode")
        vm.move_and_click(548, 302)  # Drop to CLI button
        time.sleep(0.25)
        assert "\ntrios> " not in vm.output(), "Unauthenticated Recovery allowed Drop to CLI!"
        vm.move_and_click(752, 208)  # Back to Login

        # 2. Sign in as admin -> Capture Screenshot -> Image Viewer opens automatically
        vm.type("trios\n")
        vm.wait_for("desktop: login ok")
        vm.move_and_click(902, 744)  # Tray Screenshot icon
        vm.wait_for("desktop: screenshot ok")

        # 3. Start menu -> Lock Screen -> Unlock
        vm.move_and_click(258, 744)  # Centered Start button
        time.sleep(0.1)
        vm.move_and_click(573, 687)  # Start Menu -> Lock
        vm.wait_for("desktop: locked")
        vm.type("trios\n")
        vm.wait_for("desktop: unlock ok")


class FakeAlexBridge:
    """Stands in for tools/alex_bridge.py: serves queued plans on /next and records /ack calls."""

    def __init__(self, port=8765):
        import http.server
        import threading
        import urllib.parse
        self.plans, self.acks = [], []
        self.ctx = ""
        self.alerts = []
        self.prompts = []
        bridge = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                url = urllib.parse.urlparse(self.path)
                q = {k: v[0] for k, v in urllib.parse.parse_qs(url.query).items()}
                body = "STATE=idle\nKEYS=none\nNONE\n"
                if url.path == "/prompt":
                    bridge.prompts.append(q.get("text", ""))
                if url.path == "/next":
                    bridge.ctx = q.get("ctx", bridge.ctx)
                    if ";alert=" in bridge.ctx:
                        bridge.alerts.append(bridge.ctx.split(";alert=", 1)[1])
                if url.path == "/next" and bridge.plans:
                    body = bridge.plans.pop(0)
                elif url.path == "/ack":
                    bridge.acks.append(q)
                data = body.encode()
                self.send_response(200)
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(data)

            def log_message(self, *_):
                pass

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def wait_ack(self, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            if self.acks:
                return self.acks.pop(0)
            time.sleep(0.1)
        raise AssertionError("TriOS never acknowledged the Alex plan")

    def close(self):
        self.server.shutdown()
        self.server.server_close()


def ppm_pixels(path):
    """(width, rgb bytes) of a binary PPM written by QMP screendump."""
    with open(path, "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)  # "P6", "W H", "255", pixels
    return int(parts[1].split()[0]), parts[3]


def pixel(screen, x, y):
    width, rgb = screen
    i = (y * width + x) * 3
    return tuple(rgb[i:i + 3])


# Task Manager is the first window after login: x=140, y=32, so its client area starts at (141, 61)
# and is 598x360. The Sync tab content starts 32 px lower (TM_TOP); its buttons sit 32 px above the bottom.
TM_X, TM_Y, TM_CH = 141, 61, 360
TM_SYNC_TAB = (TM_X + 108 + 46, TM_Y + 6 + 12)
TM_START = [(TM_X + 10 + 60, TM_Y + TM_CH - 20), (TM_X + 138 + 60, TM_Y + TM_CH - 20)]
TM_STOP = [(TM_X + 266 + 56, TM_Y + TM_CH - 20), (TM_X + 386 + 56, TM_Y + TM_CH - 20)]


def tm_slot(i):
    """A point inside buffer slot i, clear of the item number."""
    return TM_X + 12 + i * 76 + 6, TM_Y + 32 + 28 + 6


def test_desktop_taskmgr_sync_tab(qemu, image):
    bridge = FakeAlexBridge()
    try:
        with VM(qemu, image, gui=True, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
            vm.wait_for("desktop: fb ready")
            vm.type("trios\n")
            vm.wait_for("desktop: login ok")
            ppm = os.path.join(vm.dir.name, "tm.ppm")

            def screen():
                time.sleep(1.2)  # the desktop redraws at least once a second
                vm.qmp("screendump", filename=ppm)
                return ppm_pixels(ppm)

            def tasks():
                bridge.plans.append(f"ID={len(bridge.acks) + 100}\nACT=query:tasks\nSAY=x\n")
                return bridge.wait_ack().get("res", "")

            # Alex opens Task Manager on a named tab; the Sync tab is then picked with a real click.
            bridge.plans.append("ID=1\nACT=app_tab:taskmgr,processes\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "Processes", ack
            vm.move_and_click(*TM_SYNC_TAB)
            before = screen()
            surface = pixel(before, TM_X + 4, tm_slot(0)[1])
            assert pixel(before, *tm_slot(0)) == surface, "an empty slot is only outlined"

            vm.move_and_click(*TM_START[0])
            time.sleep(2)  # 5 items at 5 per second: the buffer is full
            check(tasks(), "producer (Blocked")
            full = screen()
            accent = pixel(full, TM_X + 12, TM_Y + TM_CH - 28)  # inside Start Producer (primary), left of its text
            assert accent != surface, (accent, surface)
            for i in range(5):
                assert pixel(full, *tm_slot(i)) == accent, f"slot {i} should be filled"

            vm.move_and_click(*TM_START[1])
            time.sleep(1.5)
            check(tasks(), "producer (", "consumer (")
            # Stop runs task_kill, so both tasks leave and the on_kill cleanup gives back what they held.
            vm.move_and_click(*TM_STOP[0])
            vm.move_and_click(*TM_STOP[1])
            time.sleep(0.5)
            out = tasks()
            assert "producer" not in out and "consumer" not in out, out
            # Alex can switch tabs too.
            bridge.plans.append("ID=2\nACT=app_tab:taskmgr,sync\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "Sync", ack
    finally:
        bridge.close()


def test_alex_assistant_executes_and_respects_lock(qemu, image):
    bridge = FakeAlexBridge()
    try:
        with VM(qemu, image, gui=True, extra_args=["-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]) as vm:
            vm.wait_for("desktop: fb ready")
            vm.type("trios\n")
            vm.wait_for("desktop: login ok")
            # Real Calculator path: open the app, press C 2 + 2 =, report the display.
            bridge.plans.append("ID=1\nPROVIDER=local\nACT=open_app:calc\nACT=calc_seq:C12*3+4=\n"
                                "SAY={user}, the answer is {result}.\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "40", ack
            # Window service: close the Calculator, then a second close reports it is not open.
            bridge.plans.append("ID=4\nACT=window:close,calc\nSAY=Closed.\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "calc", ack
            bridge.plans.append("ID=5\nACT=window:close,calc\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "0" and "not open" in ack.get("res", ""), ack
            # Tab navigation: Settings opens on its Network tab; an unknown tab is refused.
            bridge.plans.append("ID=6\nACT=app_tab:settings,network\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "Network", ack
            bridge.plans.append("ID=7\nACT=app_tab:settings,warpdrive\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "0", ack
            # Live queries answer from kernel state.
            bridge.plans.append("ID=8\nACT=query:tasks\nSAY={result}\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and "tasks:" in ack.get("res", "") and "shell" in ack["res"], ack
            bridge.plans.append("ID=9\nACT=query:windows\nSAY={result}\n")
            ack = bridge.wait_ack()
            assert "settings*" in ack.get("res", ""), ack
            # A reminder firing shows a toast through the notify action.
            bridge.plans.append("ID=10\nACT=notify:check the oven\nSAY=Reminder\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "shown", ack
            # Screen context arrives with every poll: Settings is in front on its Network tab.
            time.sleep(1)
            assert "focus=settings/Network" in bridge.ctx and "wins=" in bridge.ctx, bridge.ctx
            # Dictation lands in the Text Editor only.
            bridge.plans.append("ID=11\nACT=type_text:Hello from Alex\nSAY=ok\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "15", ack
            bridge.plans.append("ID=12\nACT=copy_from:editor\nSAY=ok\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "1" and ack.get("res") == "copied", ack
            # Terminal "alex <request>" reaches the bridge as a typed prompt.
            vm.qmp("send-key", keys=[{"type": "qcode", "data": "ctrl"}, {"type": "qcode", "data": "alt"},
                                     {"type": "qcode", "data": "t"}])
            time.sleep(1)
            vm.type("alex what time is it\n")
            deadline = time.time() + 5
            while not bridge.prompts and time.time() < deadline:
                time.sleep(0.2)
            assert bridge.prompts == ["what time is it"], bridge.prompts
            # Disallowed op is refused, not executed.
            bridge.plans.append("ID=2\nACT=format_disk:all\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "0", ack
            # Locked session: Alex must refuse every action.
            vm.move_and_click(258, 744)  # Centered Start
            time.sleep(0.1)
            vm.move_and_click(573, 687)  # Start Menu -> Lock
            vm.wait_for("desktop: locked")
            bridge.plans.append("ID=3\nACT=open_app:terminal\nSAY=x\n")
            ack = bridge.wait_ack()
            assert ack.get("ok") == "0" and ack.get("res") == "locked", ack
            # A wrong unlock password is reported to the bridge once, as a security alert.
            vm.type("wrongpass\n")
            deadline = time.time() + 6
            while not bridge.alerts and time.time() < deadline:
                time.sleep(0.2)
            assert bridge.alerts and bridge.alerts[0].startswith("login:1"), bridge.alerts
            time.sleep(1.5)
            assert len(bridge.alerts) == 1, bridge.alerts  # not repeated on later polls
    finally:
        bridge.close()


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
            if name in ("test_disk_persistence", "test_network_stack", "test_firewall_blocks_ping",
                        "test_desktop_gui_boot_and_login", "test_desktop_apps_and_recovery_security",
                        "test_alex_assistant_executes_and_respects_lock", "test_desktop_taskmgr_sync_tab"):
                function(args.qemu, args.image)
            else:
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
