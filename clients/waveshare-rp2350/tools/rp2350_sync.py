#!/usr/bin/env python3
"""Small USB serial file sync helper for the RP2350 ePaper Hub firmware.
Requires: pip install pyserial
Usage:
  python rp2350_sync.py --port COM4 ls /photos
  python rp2350_sync.py --port COM4 cat /logs/env.csv
  python rp2350_sync.py --port COM4 put local.bin /photos/foo.epimg
  python rp2350_sync.py --port COM4 get /logs/env.csv local.csv
"""
import argparse, os, time
import serial

def read_line(ser, timeout=3.0):
    end = time.time() + timeout
    buf = bytearray()
    while time.time() < end:
        if ser.in_waiting:
            c = ser.read(1)
            # Device output is CRLF-translated. Ignore CR and return only on LF
            # so the LF after a header line is not left behind to corrupt the
            # raw payload that follows (e.g. FILE <size> in get).
            if c == b'\r':
                continue
            if c == b'\n':
                if buf:
                    return bytes(buf)
                continue
            buf += c
        else:
            time.sleep(0.002)
    raise TimeoutError('timed out waiting for device response: ' + repr(bytes(buf)))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', default='COM4')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('cmd', choices=['ls', 'cat', 'rm', 'mkdir', 'put', 'get'])
    ap.add_argument('args', nargs='+')
    ns = ap.parse_args()
    ser = serial.Serial(ns.port, ns.baud, timeout=0.2)
    time.sleep(0.3)
    try:
        ser.reset_input_buffer()
        if ns.cmd in ('ls', 'cat', 'rm', 'mkdir'):
            line = ns.cmd + (' ' + ' '.join(ns.args) if ns.args else '')
            ser.write((line + '\r\n').encode())
            time.sleep(0.3)
            data = ser.read(ser.in_waiting or 1)
            end = time.time() + 2
            while time.time() < end:
                if ser.in_waiting:
                    data += ser.read(ser.in_waiting)
                    end = time.time() + 0.2
                else:
                    time.sleep(0.02)
            print(data.decode('utf-8', 'replace'), end='')
        elif ns.cmd == 'put':
            local, remote = ns.args[0], ns.args[1]
            data = open(local, 'rb').read()
            ser.write(('recv ' + remote + ' ' + str(len(data)) + '\r\n').encode())
            line = read_line(ser, 5)
            print(line.decode('utf-8', 'replace'))
            if not line.startswith(b'READY'):
                return
            ser.write(data)
            # Allow time for the firmware to flush the last block to SD.
            print(read_line(ser, max(15, 5 + len(data) // 1000)).decode('utf-8', 'replace'))
        elif ns.cmd == 'get':
            remote, local = ns.args[0], ns.args[1]
            ser.write(('send ' + remote + '\r\n').encode())
            line = read_line(ser, 5)
            print(line.decode('utf-8', 'replace'))
            if not line.startswith(b'FILE'):
                return
            size = int(line.split()[1])
            data = bytearray()
            deadline = time.time() + 10.0
            while len(data) < size:
                chunk = ser.read(min(4096, size - len(data)))
                if chunk:
                    data += chunk
                    deadline = time.time() + 10.0
                elif time.time() > deadline:
                    raise TimeoutError('timed out receiving file: got %d/%d bytes' % (len(data), size))
            open(local, 'wb').write(data)
            print('saved', local, len(data), 'bytes')
    finally:
        ser.close()

if __name__ == '__main__':
    main()
