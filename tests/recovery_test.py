"""Real TCP sessions with forced process death, independent of shutdown cleanup."""
from contextlib import contextmanager
from pathlib import Path
import socket
import sqlite3
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"bench"))
from loopback import REQUEST, receive, EMPTY

EXE = sys.argv.pop(1)


def command(path, workers=2, batch=2, every=2):
    return [EXE, "0", "2", "1", str(workers), str(batch), str(path), str(every)]


@contextmanager
def server(path, crash=False, **kwargs):
    with subprocess.Popen(command(path, **kwargs), stdout=subprocess.PIPE, text=True) as proc:
        try:
            port = int(proc.stdout.readline())
            with socket.create_connection(("127.0.0.1", port), timeout=10) as sock:
                yield sock
                if crash:
                    proc.kill()
            if proc.wait(timeout=15) and not crash:
                raise RuntimeError("server failed")
        finally:
            if proc.poll() is None:
                proc.kill()


def packet(action, symbol, order, price=0, size=0):
    return REQUEST.pack(1, action, symbol, 42, order, price, size)


def batch(sock, a, b):
    sock.sendall(a+b)
    return receive(sock), receive(sock)


class Recovery(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.db = Path(temp.name)/"book.sqlite"

    def rejected(self, **kwargs):
        result = subprocess.run(command(self.db, **kwargs), capture_output=True, timeout=8)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(result.stdout)

    def test_checkpoint_plus_tail(self):
        big = (1 << 64)-1
        with server(self.db, crash=True) as sock:
            batch(sock, packet(1, 0, big, 100, 4), packet(2, 1, big, -8, 2))
            batch(sock, packet(1, 0, 2, 100, 8), packet(1, 1, 5, -15, 7))
            trade, changed = batch(sock, packet(2, 0, 6, EMPTY, 3), packet(4, 1, 5, -12, 6))
            self.assertEqual(trade[5:8], (3, 0, 100))
            self.assertEqual(changed[-2:], (-12, -8))
            self.rejected()  # exclusive ownership
            sock.sendall(packet(3, 0, big))  # incomplete batch
        with sqlite3.connect(self.db) as db:
            self.assertEqual(db.execute("SELECT saved,tip FROM meta").fetchone(), (2, 3))
        db.close()
        self.rejected(batch=1)
        with server(self.db, workers=1) as sock:
            first, second = batch(sock, packet(1, 0, big, 1, 2), packet(2, 1, 8, EMPTY, 4))
            self.assertEqual(first[1], 1)  # duplicate ID still rests
            self.assertEqual(first[6], 1)  # FIFO + exactly one tail replay
            self.assertEqual(second[5:], (4, 0, -12, -12, -8))
            batch(sock, packet(3, 0, big), packet(3, 1, 5))
        with server(self.db) as sock:
            a, b = batch(sock, packet(2, 0, 7, EMPTY, 10), packet(3, 1, big))
            self.assertEqual(a[5], 8)
            self.assertEqual(b[-2:], (EMPTY, EMPTY))
        with sqlite3.connect(self.db) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM batches").fetchone()[0], 0)
            db.execute("UPDATE books SET crc=crc+1")
        db.close()
        self.rejected()

    def test_log_only_and_corruption(self):
        with server(self.db, crash=True, every=100) as sock:
            batch(sock, packet(1, 0, 1, 99, 4), packet(3, 1, 2))
        with server(self.db, crash=True, every=100) as sock:
            a, _ = batch(sock, packet(2, 0, 3, EMPTY, 6), packet(3, 1, 9))
            self.assertEqual(a[5], 4)
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE batches SET payload=zeroblob(length(payload)) WHERE ordinal=1")
        db.close()
        self.rejected()
        with sqlite3.connect(self.db) as db:
            db.execute("DELETE FROM batches WHERE ordinal=1")
        db.close()
        self.rejected()


if __name__ == "__main__":
    unittest.main()
