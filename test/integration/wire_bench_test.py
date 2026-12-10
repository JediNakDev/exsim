"""exsim_wire_bench against the real exchange and against a scripted one.

The scripted exchange answers the benchmark the way exsim_exchanged does, but
can break one rule. The benchmark must then fail rather than report numbers.
Each run gets its own folder (so its own wire_latency.conf) and its own process
group, which cleanup kills. No external Python dependencies.
"""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / os.environ.get("EXSIM_BUILD", "build/release")

# Runs as exsim_exchanged next to a symlink of the benchmark. Orders rest, and a
# buy fills the oldest resting sell, as they do in the benchmark's script. It
# writes exchange.pid at start and `marker` once the benchmark waits on it.
SCRIPTED_EXCHANGE = r'''
import os, re, signal, socket, struct, sys, time
fault = os.environ["WIRE_FAULT"]
folder = os.path.dirname(sys.argv[2])
feed_port = int(re.search(r"^port = (\d+)$", open(sys.argv[2]).read(), re.M).group(1))

def mark():
    open(os.path.join(folder, "marker"), "w").close()

signal.signal(signal.SIGTERM, lambda *_: os._exit(0))
open(os.path.join(folder, "exchange.pid"), "w").write(str(os.getpid()))
listener = socket.create_server(("127.0.0.1", 0))
session = b"SCRIPTED  "
print('{"orderEntryPort":%d,"session":"%s"}' % (listener.getsockname()[1], session.decode()), flush=True)
connection, _ = listener.accept()
feed = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sequence = 1

def read(size):
    data = b""
    while len(data) < size:
        part = connection.recv(size - len(data))
        if not part:
            # The benchmark is done; wait for its SIGTERM. Not signal.pause(): a signal that lands
            # just before pause() blocks leaves the handler pending and pause() waiting for good.
            time.sleep(0.01)
        data += part
    return data

def reply(kind, payload):
    connection.sendall(struct.pack("!H", len(payload) + 1) + kind + payload)

def publish(message):
    global sequence
    header = (b"OTHER     " if fault == "session" else session) + struct.pack("!QH", sequence, 1)
    extra = b"!" if fault == "trailing" else b""
    feed.sendto(header + struct.pack("!H", len(message)) + message + extra, ("127.0.0.1", feed_port))
    sequence += 1

read(49)
if fault == "hang":
    mark()  # the benchmark is waiting for its login reply
    while True:
        signal.pause()
reply(b"A", session + b"1".rjust(20))
reference, sells, crosses, last_cross_ack = 0, [], 0, b""
while True:
    order = read(52)[3:]
    reference += 1
    token, side, shares, price = order[1:15], order[15:16], order[16:20], order[28:32]
    if fault == "leading_zero":
        token = b"0" + token[:-1]  # "01" for token "1"
    ack = (b"A" + bytes(8) + token + side + shares + order[20:28] + price + order[32:40] + b"Y"
           + struct.pack("!Q", reference) + b"AN" + bytes(4) + b"NL ")
    if side == b"B" and sells:
        crosses += 1
        if fault == "duplicate_ack" and crosses % 2 == 0:
            ack = last_cross_ack  # repeats the previous buy's ack instead of this one's
        last_cross_ack = ack
        reply(b"S", ack)
        filled = 1 if fault == "partial_fill" else 100
        publish(b"E" + bytes(10) + struct.pack("!QIQ", sells.pop(0), filled, reference))
    else:
        reply(b"S", ack)
        if side == b"S":
            sells.append(reference)
        publish(b"A" + bytes(10) + struct.pack("!Q", reference) + side + shares + order[20:28] + price)
'''


def kill_group(bench):
    """Kills what the benchmark left running. Only while it is unreaped: until then
    its pid, which is the group id, cannot be reused by another process."""
    if bench.returncode is None:
        try:
            os.killpg(bench.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass  # nothing in the group is alive (macOS reports EPERM for a group of zombies)
    bench.communicate(timeout=30)


def wait_for(condition, what):
    deadline = time.monotonic() + 10
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError(f"no {what} within 10 s")
        time.sleep(0.01)


def gone(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return True
    return False


class WireBenchTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="exsim-wire-")
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)

    def start(self, fault, *args):
        """The benchmark in a new folder, next to the real exchange (fault None)
        or the scripted one, in a new process group. Returns it and the folder."""
        folder = Path(tempfile.mkdtemp(dir=self.directory))
        (folder / "exsim_wire_bench").symlink_to((BUILD / "exsim_wire_bench").resolve())
        exchange = folder / "exsim_exchanged"
        if fault is None:
            exchange.symlink_to((BUILD / "exsim_exchanged").resolve())
        else:
            exchange.write_text(f"#!{sys.executable}\n{SCRIPTED_EXCHANGE}")
            exchange.chmod(0o755)
        # MallocNanoZone=0: an ASan build on macOS warns that it abandoned the nano zone before main, on
        # stderr when that is a terminal, else through a log socket that takes the lowest free descriptor.
        bench = subprocess.Popen([str(folder / "exsim_wire_bench"), *args],
                                 env={**os.environ, "WIRE_FAULT": fault or "", "MallocNanoZone": "0"},
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 text=True, start_new_session=True, cwd=folder)
        self.addCleanup(kill_group, bench)
        return bench, folder

    def finish(self, bench):
        try:
            _, errors = bench.communicate(timeout=30)
        except subprocess.TimeoutExpired:
            self.fail("the benchmark or a process it started is still running")
        return bench.returncode, errors

    def test_reports_every_pass_against_the_real_exchange(self):
        bench, folder = self.start(None, "--orders=100", "--window=8")
        report, errors = bench.communicate(timeout=120)
        self.assertEqual(bench.returncode, 0, errors)
        # The benchmark is a symlink in its own folder: the report names the exchange it started there.
        self.assertEqual(report.splitlines()[-2:],
                         [f"Exchange: {folder / 'exsim_exchanged'}", f"Results: {folder / 'wire_results.csv'}"])
        rows =[line.split(",") for line in (folder / "wire_results.csv").read_text().splitlines()[1:]]
        self.assertEqual([row[0] for row in rows],
                         [f"{workload}_{metric}_w{window}" for window in (1, 8)
                          for workload in ("rest", "cross") for metric in ("ack", "feed")])
        self.assertTrue(all(row[1] == "100" for row in rows))

    def test_scripted_exchange_without_a_fault_passes(self):
        bench, _ = self.start("none", "--orders=2", "--window=2")
        self.assertEqual(self.finish(bench), (0, ""))

    def test_fails_on_a_wrong_reply(self):
        for fault, message in [("duplicate_ack", "Order Accepted out of order"),
                               ("leading_zero", "Order Accepted out of order"),
                               ("partial_fill", "not a full fill"),
                               ("session", "another MoldUDP64 session"),
                               ("trailing", "after the last MoldUDP64 message")]:
            with self.subTest(fault):
                bench, _ = self.start(fault, "--orders=2", "--window=2")
                code, errors = self.finish(bench)
                self.assertEqual(code, 1)
                self.assertIn(message, errors)

    def test_a_signal_stops_the_exchange_too(self):
        for number in (signal.SIGINT, signal.SIGTERM):
            with self.subTest(signal.Signals(number).name):
                bench, folder = self.start("hang", "--orders=2", "--window=2")
                wait_for(lambda: (folder / "marker").exists(), "marker from the scripted exchange")
                exchange = int((folder / "exchange.pid").read_text())
                os.kill(bench.pid, number)
                self.assertEqual(self.finish(bench), (-number, ""))  # ended by the same signal, with no message
                wait_for(lambda: gone(exchange), "exit of the exchange")


if __name__ == "__main__":
    unittest.main(verbosity=2)
