#!/usr/bin/env python3
"""Write a tiny MaxMind DB (https://maxmind.github.io/MaxMind-DB/) for the tests.

usage: mkmmdb.py city|asn|flat FILE
"""
import ipaddress
import struct
import sys

UINT16, UINT32, UINT64 = 5, 6, 9


def control(kind, size):
    head, extended = (kind << 5, b"") if kind < 8 else (0, bytes([kind - 7]))
    if size < 29:
        return bytes([head | size]) + extended
    return bytes([head | 29]) + extended + bytes([size - 29])  # enough here: < 285


def encode(v):
    if isinstance(v, str):
        raw = v.encode()
        return control(2, len(raw)) + raw
    if isinstance(v, dict):
        return control(7, len(v)) + b"".join(encode(k) + encode(x) for k, x in v.items())
    if isinstance(v, list):
        return control(11, len(v)) + b"".join(map(encode, v))
    kind, number = v
    raw = number.to_bytes(8, "big").lstrip(b"\0")
    return control(kind, len(raw)) + raw


def database(name, records):
    nodes, data = [[None, None]], b""
    for network, record in records:
        net = ipaddress.ip_network(network)
        length = net.prefixlen + (96 if net.version == 4 else 0)  # IPv4 lives in ::/96
        node, value = 0, int(net.network_address)
        for i in range(length):
            bit = value >> (127 - i) & 1
            if i == length - 1:
                nodes[node][bit] = ("data", len(data))
            else:
                if nodes[node][bit] is None:
                    nodes.append([None, None])
                    nodes[node][bit] = len(nodes) - 1
                node = nodes[node][bit]
        data += encode(record)
    count = len(nodes)

    def pointer(r):
        if r is None:
            return count
        return count + 16 + r[1] if isinstance(r, tuple) else r

    tree = b"".join(struct.pack(">II", pointer(a), pointer(b)) for a, b in nodes)
    metadata = {
        "node_count": (UINT32, count), "record_size": (UINT16, 32), "ip_version": (UINT16, 6),
        "database_type": name, "languages": ["en"], "binary_format_major_version": (UINT16, 2),
        "binary_format_minor_version": (UINT16, 0), "build_epoch": (UINT64, 1700000000),
        "description": {"en": "geowho test"},
    }
    return tree + bytes(16) + data + b"\xab\xcd\xefMaxMind.com" + encode(metadata)


CONTENT = {
    "city": ("GeoLite2-City", [
        ("8.8.8.0/24", {"country": {"iso_code": "PT", "names": {"en": "Portugal"}},
                        "subdivisions": [{"names": {"en": "Lisbon"}}],
                        "city": {"names": {"en": "Oei\x1b[31mras"}}}),
        ("2001:4860::/32", {"country": {"iso_code": "ES"}}),
    ]),
    "asn": ("GeoLite2-ASN", [
        ("8.8.0.0/16", {"autonomous_system_number": (UINT32, 64500),
                        "autonomous_system_organization": "Local ISP"}),
    ]),
    "flat": ("ipinfo generic_lite", [
        ("8.8.8.0/24", {"country": "Portugal", "country_code": "PT", "asn": "AS64501",
                        "as_name": "Flat ISP"}),
    ]),
}

with open(sys.argv[2], "wb") as f:
    f.write(database(*CONTENT[sys.argv[1]]))
