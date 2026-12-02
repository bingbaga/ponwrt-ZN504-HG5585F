#!/usr/bin/env python3
"""Send finite lab UDP fixtures through the actual routed/NAT path."""
import argparse
import socket
import struct
import time

def checksum(data):
    if len(data) % 2:
        data += b'\0'
    total = sum(struct.unpack('!%dH' % (len(data) // 2), data))
    while total >> 16:
        total = (total & 0xffff) + (total >> 16)
    return (~total) & 0xffff

def fixture(vni, sport, sequence):
    body = b'ponwrt-decap-' + struct.pack('!II', vni, sequence)
    udp = struct.pack('!HHHH', sport, 41002, len(body) + 8, 0) + body
    ip = struct.pack('!BBHHHBBH4s4s', 0x45, 0, 20 + len(udp), 237, 0, 64,
                     17, 0, socket.inet_aton('198.18.237.2'),
                     socket.inet_aton('198.18.237.1'))
    ip = ip[:10] + struct.pack('!H', checksum(ip)) + ip[12:]
    eth = bytes.fromhex('0200000000010200000000020800')
    return b'\x08\0\0\0' + vni.to_bytes(3, 'big') + b'\0' + eth + ip + udp

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--count', type=int, default=20)
    parser.add_argument('--interval', type=float, default=0.1)
    parser.add_argument('--delay', type=float, default=0)
    parser.add_argument('--vni', type=int, default=237)
    parser.add_argument('--inner-sport', type=int, default=41001)
    args = parser.parse_args()
    if not 1 <= args.count <= 200 or not 0.02 <= args.interval <= 1:
        parser.error('count1..200, interval0.02..1 required')
    if not 0 <= args.vni <= 0xffffff or not 1 <= args.inner_sport <= 65535:
        parser.error('invalid VNI or inner source port')
    time.sleep(args.delay)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(('192.168.8.20', 55237))
        for i in range(args.count):
            sock.sendto(fixture(args.vni, args.inner_sport, i),
                        ('192.168.199.100', 4789))
            time.sleep(args.interval)
    print(f'sent {args.count} packets vni={args.vni} sport={args.inner_sport}')

if __name__ == '__main__':
    main()
