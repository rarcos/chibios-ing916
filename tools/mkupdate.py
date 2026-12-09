#!/usr/bin/env python3
# Copyright (C) 2026 Ricardo Arcos
# SPDX-License-Identifier: Apache-2.0
"""Wrap an app image in the vendor update format (128-byte INGCHIPS header + app).

The header carries the chip ID and the HW/SW item strings the vendor bootloader
checks, so it is taken from an update file the keyboard already accepts (for the
GMK68 3057: the P75 port's P75_GMK68_3057_with_header.bin). Only the fields that
depend on the image are rewritten, the same ones gmk68_via/make_port.py writes:

  0x3E  payload CRC16-Modbus (big endian)
  0x44  number of 256-byte blocks (u16)
  0x6A  load address (u32), checked to be 0x02027000
  0x6E  payload size (u32)
  0x7E  header CRC16-Modbus (big endian)

usage: mkupdate.py TEMPLATE_UPDATE_FILE APP_BIN OUT
"""
import sys

APP_BASE = 0x02027000
APP_LIMIT = 0x02069000      # first settings sector of the P75 firmware


def crc16_modbus(d):
    c = 0xFFFF
    for x in d:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    tmpl_path, app_path, out_path = sys.argv[1:]
    hdr = bytearray(open(tmpl_path, 'rb').read()[:128])
    img = open(app_path, 'rb').read()

    if hdr[:8] != b'INGCHIPS' or len(hdr) != 128:
        sys.exit('%s: not an INGCHIPS update file' % tmpl_path)
    if crc16_modbus(hdr[:0x7E]) != int.from_bytes(hdr[0x7E:0x80], 'big'):
        sys.exit('%s: unknown header format (header CRC mismatch)' % tmpl_path)
    load = int.from_bytes(hdr[0x6A:0x6E], 'little')
    if load != APP_BASE:
        sys.exit('%s: load address 0x%08X, expected 0x%08X' % (tmpl_path, load, APP_BASE))
    if APP_BASE + len(img) > APP_LIMIT:
        sys.exit('%s: %d bytes, the app must end below 0x%08X' % (app_path, len(img), APP_LIMIT))

    hdr[0x3E:0x40] = crc16_modbus(img).to_bytes(2, 'big')
    hdr[0x44:0x46] = ((len(img) + 255) // 256).to_bytes(2, 'little')
    hdr[0x6E:0x72] = len(img).to_bytes(4, 'little')
    hdr[0x7E:0x80] = crc16_modbus(hdr[:0x7E]).to_bytes(2, 'big')

    with open(out_path, 'wb') as f:
        f.write(bytes(hdr) + img)
    print('%s: %d bytes at 0x%08X, payload CRC 0x%04X' % (out_path, len(img), APP_BASE, crc16_modbus(img)))


if __name__ == '__main__':
    main()
