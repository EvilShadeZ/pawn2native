#!/usr/bin/env python3
"""Tiny fake MySQL server on 127.0.0.1 for compare-server.sh. Accepts any login, stores nothing.
Usage: fake_mysql.py port [bind address] [--empty]
QUERY_LOG=file records every query. SELECT returns two fixed rows (none with --empty), BAD returns an error, everything else returns OK."""
import os
import socketserver
import struct
import sys


EMPTY = "--empty" in sys.argv
LOG = open(os.environ["QUERY_LOG"], "w") if "QUERY_LOG" in os.environ else None
ARGS = [a for a in sys.argv[1:] if a != "--empty"]


class H(socketserver.BaseRequestHandler):
    def send(self, seq, body):
        self.request.sendall(struct.pack("<I", len(body))[:3] + bytes([seq]) + body)

    def recv(self):
        h = self.read(4)
        return self.read(int.from_bytes(h[:3], "little"))

    def read(self, n):
        b = b""
        while len(b) < n:
            c = self.request.recv(n - len(b))
            if not c:
                raise ConnectionError
            b += c
        return b

    def handle(self):
        s = lambda t: bytes([len(t)]) + t
        ok, eof = b"\0\0\0\2\0\0\0", b"\xfe\0\0\2\0"
        try:
            # protocol 41, secure connection, plugin auth, connect with db
            self.send(0, b"\x0a5.7.0-fake\0" + struct.pack("<I", 1) + b"12345678\0" + struct.pack("<H", 0xA20D)
                      + b"\x21\2\0" + struct.pack("<H", 0x0008) + b"\x15" + b"\0" * 10 + b"123456789012\0"
                      + b"mysql_native_password\0")
            self.recv()
            self.send(2, ok)
            while True:
                q = self.recv()
                if q[0] == 1:
                    return
                sql = q[1:].strip().upper()
                if LOG and q[0] == 3:
                    print(q[1:].decode("latin-1").replace("\n", " "), file=LOG, flush=True)
                if q[0] == 3 and sql.startswith(b"SELECT"):
                    self.send(1, b"\2")
                    for i, (n, t) in enumerate(((b"id", 3), (b"name", 253))):
                        self.send(2 + i, s(b"def") + s(b"") + s(b"t") + s(b"t") + s(n) + s(n) + b"\x0c"
                                  + struct.pack("<HIBHB", 33, 255, t, 0, 0) + b"\0\0")
                    self.send(4, eof)
                    rows = [] if EMPTY else [s(b"41") + s(b"alice"), s(b"42") + s(b"bob")]
                    for i, r in enumerate(rows + [eof]):
                        self.send(5 + i, r)
                elif q[0] == 3 and sql.startswith(b"BAD"):
                    self.send(1, b"\xff" + struct.pack("<H", 1064) + b"#42000fake syntax error")
                else:
                    self.send(1, ok)
        except ConnectionError:
            pass


socketserver.ThreadingTCPServer.allow_reuse_address = True
socketserver.ThreadingTCPServer.daemon_threads = True
socketserver.ThreadingTCPServer((ARGS[1] if len(ARGS) > 1 else "127.0.0.1", int(ARGS[0])), H).serve_forever()
