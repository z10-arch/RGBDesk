#!/usr/bin/env python3
"""Exercise a dedicated test desktop. This reserves its only viewer slot."""
import argparse
import pathlib
import socket
import struct
import time

HEADER = struct.Struct("<6I")
INPUT = struct.Struct("<iii32s")


def connect(host, port, key):
    client = socket.create_connection((host, port), timeout=8)
    client.settimeout(10)
    client.sendall(key)
    return client


def packet(stream):
    raw = stream.read(HEADER.size)
    if len(raw) != HEADER.size:
        raise EOFError("server disconnected")
    kind, size, x, y, width, height = HEADER.unpack(raw)
    if not 0 < size <= 10_000_000:
        raise ValueError(f"invalid payload length {size}")
    data = stream.read(size)
    if len(data) != size:
        raise EOFError("truncated packet")
    return kind, x, y, width, height, data


def receive_frame(stream, width, height):
    acknowledged = False
    covered = 0
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        kind, x, y, w, h, data = packet(stream)
        if kind == 4 and (w, h) == (width, height):
            acknowledged = True
            covered = 0
        elif acknowledged and kind in (2, 10):
            assert x + w <= width and y + h <= height
            if kind == 10:
                assert len(data) % 5 == 0
                assert sum(int.from_bytes(data[i:i+2], "little")
                           for i in range(0, len(data), 5)) == w*h
            covered += w*h
        elif kind == 5 and acknowledged and covered >= width*height:
            print(f"Complete lossless frame {width}x{height} ({covered} pixels)")
            return
    raise TimeoutError(f"No complete lossless frame for {width}x{height}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", required=True)
    parser.add_argument("--port", type=int, default=7452)
    parser.add_argument("--key-file", type=pathlib.Path, default=pathlib.Path(".key"))
    parser.add_argument("--width", type=int, default=1920)
    parser.add_argument("--height", type=int, default=992)
    parser.add_argument("--resize", action="store_true")
    args = parser.parse_args()
    key = args.key_file.read_bytes().strip()
    assert len(key) == 32
    wrong = b"x" * 32
    with connect(args.host, args.port, wrong) as client:
        assert not client.recv(1), "invalid key accepted"
    with connect(args.host, args.port, key) as client:
        client.sendall(INPUT.pack(7, args.width, args.height, b"96,frames,avc,rle,modes"))
        with client.makefile("rb") as stream:
            receive_frame(stream, args.width, args.height)
            if args.resize:
                client.sendall(INPUT.pack(14, 1600, 900, b""))
                receive_frame(stream, 1600, 900)
                client.sendall(INPUT.pack(14, args.width, args.height, b""))
                receive_frame(stream, args.width, args.height)
            client.sendall(INPUT.pack(11, 3, 0, b""))
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                kind, x, y, w, h, _ = packet(stream)
                if kind == 11 and x == y == 3:
                    assert w == 30 and h <= 5000
                    print(f"Efficient profile confirmed ({w} FPS, {h} kbps)")
                    return
            raise TimeoutError("No profile acknowledgment")


if __name__ == "__main__":
    main()
