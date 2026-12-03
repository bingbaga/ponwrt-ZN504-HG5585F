#!/usr/bin/env python3
"""Finite physical-ingress copies of the kernel's fixed reinjection fixtures."""
import argparse
import socket
import struct
import time


def fixture(mac, variant):
    off = 18 if variant else 14
    frame = bytearray(64)
    frame[:6] = bytes.fromhex(mac.replace(':', ''))
    frame[6:12] = bytes.fromhex('0272696e6a01')
    if variant:
        frame[12:18] = struct.pack('!HHH', 0x8100, 225 + variant, 0x0800)
    else:
        frame[12:14] = b'\x08\x00'
    ip = bytearray(64 - off)
    ip[0] = 0x45
    ip[2:4] = struct.pack('!H', len(ip))
    ip[6:10] = b'\x40\x00\x40\x11'
    ip[12:20] = socket.inet_aton('198.18.238.2') + socket.inet_aton('198.18.238.1')
    ip[20:28] = struct.pack('!HHHH', 41011, 41012, len(ip) - 20, 0)
    ip[28:36] = b'PONRINJ' + bytes([variant])
    total = sum(struct.unpack('!10H', ip[:20]))
    while total >> 16:
        total = (total & 65535) + (total >> 16)
    ip[10:12] = struct.pack('!H', (~total) & 65535)
    frame[off:] = ip
    # Payload-only provenance marker; every hardware matching header stays equal.
    frame[-1] = 0x50
    return bytes(frame)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--interface', required=True, choices=['eth0'])
    parser.add_argument('--dst-mac', required=True)
    parser.add_argument('--delay', type=float, default=15)
    args = parser.parse_args()
    if not 0 <= args.delay <= 60:
        parser.error('delay must be between 0 and 60 seconds')
    frames = [fixture(args.dst_mac, i) for i in range(3)]
    with socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(3)) as sock:
        sock.bind((args.interface, 0))
        time.sleep(args.delay)
        for variant, frame in enumerate(frames):
            for _ in range(2):
                sock.send(frame)
                time.sleep(.05)
            print(f'physical fixture {variant}: 2 frames', flush=True)


if __name__ == '__main__':
    main()
