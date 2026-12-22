#!/usr/bin/env python3
"""Write a glibc x86-64 style utmp file."""
import socket, struct, sys
def rec(t, line, user, host, addr=b""):
    return struct.pack("<hxxi32s4s32s256shhiii16s20x", t, 1, line, b"", user, host,
                       0, 0, 0, 1700000000, 0, addr)
with open(sys.argv[1], "wb") as f:
    f.write(rec(2, b"~", b"reboot", b"6.1"))
    f.write(rec(7, b"pts/0", b"alice", b"8.8.8.8"))
    f.write(rec(7, b"pts/1", b"bob", b"192.168.1.5"))
    f.write(rec(7, b"tty1", b"root", b""))
    f.write(rec(7, b"pts/2", b"carol", b"dns.example", socket.inet_aton("8.8.4.4")))
    f.write(rec(7, b"pts/3", b"dave", b"8.8.8.8 via mosh [42]"))
    f.write(rec(8, b"pts/4", b"dead", b"1.1.1.1"))
