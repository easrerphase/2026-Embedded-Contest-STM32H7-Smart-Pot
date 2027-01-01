"""Receive framed OV2640 JPEG images over USB CDC.

Typical usage:
    py .\receive_jpeg.py COM10
    py .\receive_jpeg.py COM10 --show
"""

from __future__ import annotations

import argparse
import io
import os
import struct
import sys
import time
from typing import Optional, Tuple

try:
    import serial
except ImportError as exc:
    print("pyserial is required: py -m pip install pyserial", file=sys.stderr)
    raise SystemExit(1) from exc


FRAME_MAGIC_JPEG = b"JPEG"
FRAME_HEADER_SIZE = 16
MAX_FRAME_BYTES = 1024 * 1024
DEBUG_PREFIXES = (
    b"head=",
    b"href=",
    b"href ",
    b"jpeg ",
    b"ov2640 ",
    b"cap0",
    b"connected",
    b"capture ",
    b"dcmi ",
    b"raw ",
    b"sccb ",
    b"sync ",
    b"usb ",
    b"ov ",
)


def rotate_jpeg_payload(frame: bytes, rotate: int) -> bytes:
    """Rotate a JPEG after decoding, then re-encode it as JPEG."""
    rotate = rotate % 360
    if rotate == 0:
        return frame

    try:
        from PIL import Image
    except ImportError as exc:
        raise RuntimeError("Pillow is required for --rotate: py -m pip install pillow") from exc

    with Image.open(io.BytesIO(frame)) as img:
        if rotate == 90:
            img = img.transpose(Image.Transpose.ROTATE_90)
        elif rotate == 180:
            img = img.transpose(Image.Transpose.ROTATE_180)
        elif rotate == 270:
            img = img.transpose(Image.Transpose.ROTATE_270)
        else:
            raise ValueError("--rotate must be one of: 0, 90, 180, 270")

        out = io.BytesIO()
        img.save(out, format="JPEG", quality=92, optimize=True)
        return out.getvalue()


def is_probably_debug_line(line: bytes) -> bool:
    stripped = line.strip()
    if not stripped:
        return False

    if all(32 <= b <= 126 or b in (9, 10, 13) for b in line):
        return any(stripped.startswith(prefix) for prefix in DEBUG_PREFIXES)

    return False


def drain_debug_prefix(buf: bytearray) -> bytearray:
    while True:
        header_at = buf.find(FRAME_MAGIC_JPEG)
        scan_end = header_at if header_at >= 0 else len(buf)
        newline_at = buf.find(b"\n", 0, scan_end)
        if newline_at < 0:
            break

        line = bytes(buf[: newline_at + 1])
        if not is_probably_debug_line(line):
            break

        del buf[: newline_at + 1]
        text = line.decode("ascii", errors="replace").strip()
        print(f"\nMCU: {text}")

    if buf.find(FRAME_MAGIC_JPEG) < 0 and len(buf) > 128:
        preview = bytes(buf[:32])
        hex_preview = " ".join(f"{b:02X}" for b in preview)
        print(f"\nDrop raw bytes before JPEG header: buffered={len(buf)} first32={hex_preview}")
        del buf[:-64]

    return buf


def parse_jpeg_frame(
    buf: bytearray, last_reported_seq: Optional[int]
) -> Tuple[Optional[tuple], bytearray, Optional[int]]:
    start = buf.find(FRAME_MAGIC_JPEG)
    if start < 0:
        return None, buf, last_reported_seq

    if len(buf) < start + FRAME_HEADER_SIZE:
        return None, buf[start:], last_reported_seq

    magic, width, height, payload_len, seq, _reserved = struct.unpack_from("<4sHHIHH", buf, start)
    if magic != FRAME_MAGIC_JPEG or payload_len == 0 or payload_len > MAX_FRAME_BYTES:
        return None, buf[start + 1 :], last_reported_seq

    if last_reported_seq != seq:
        print(f"\nFound header: seq={seq} {width}x{height} payload={payload_len} format=jpeg")
        last_reported_seq = seq

    total_len = FRAME_HEADER_SIZE + payload_len
    if len(buf) < start + total_len:
        next_start = buf.find(FRAME_MAGIC_JPEG, start + FRAME_HEADER_SIZE)
        if next_start >= 0:
            print(f"\nDrop incomplete frame: seq={seq} buffered={len(buf)} next_header_at={next_start}")
            return None, buf[next_start:], last_reported_seq
        return None, buf[start:], last_reported_seq

    payload = bytes(buf[start + FRAME_HEADER_SIZE : start + total_len])
    del buf[: start + total_len]

    if len(payload) < 4 or payload[0] != 0xFF or payload[1] != 0xD8 or payload[-2] != 0xFF or payload[-1] != 0xD9:
        print(f"\nDrop invalid jpeg payload: seq={seq} len={len(payload)}")
        return None, buf, last_reported_seq

    return (payload, width, height, seq), buf, last_reported_seq


def main() -> None:
    ap = argparse.ArgumentParser(description="Receive OV2640 framed JPEG images over USB CDC")
    ap.add_argument("port", help="serial port, e.g. COM10")
    ap.add_argument("--baud", type=int, default=115200, help="baud rate")
    ap.add_argument("--out", default="captures_jpeg", help="output directory")
    ap.add_argument("--show", action="store_true", help="live display with OpenCV if installed")
    ap.add_argument("--rotate", type=int, default=0, choices=(0, 90, 180, 270), help="rotate decoded JPEG before display/save")
    ap.add_argument("--save-every", type=int, default=1, help="save every Nth frame")
    ap.add_argument("--probe-seconds", type=float, default=2.0, help="print a raw-byte probe if no JPEG header appears")
    args = ap.parse_args()

    out_dir = os.path.join(os.path.dirname(__file__), args.out)
    os.makedirs(out_dir, exist_ok=True)

    cv2 = None
    if args.show:
        try:
            import cv2 as _cv2

            cv2 = _cv2
        except ImportError:
            print("opencv not installed, live display disabled", file=sys.stderr)

    ser = serial.Serial(args.port, args.baud, timeout=0.1)
    print(f"Opened {args.port} @ {args.baud}")
    print(f"Saving to: {out_dir}")
    print("JPEG mode enabled: waiting for JPEG headers.")

    buf = bytearray()
    frame_idx = 0
    saved_idx = 0
    total_bytes = 0
    t0 = time.time()
    last_reported_seq = None
    probe_reported = False

    try:
        while True:
            chunk = ser.read(4096)
            if chunk:
                buf.extend(chunk)
                total_bytes += len(chunk)

            if not probe_reported:
                elapsed = time.time() - t0
                if elapsed >= args.probe_seconds:
                    preview = bytes(buf[:32])
                    if preview:
                        hex_preview = " ".join(f"{b:02X}" for b in preview)
                        print(f"\nProbe: bytes={total_bytes} buffered={len(buf)} first32={hex_preview}")
                    else:
                        print(f"\nProbe: bytes={total_bytes} buffered=0 no data yet")
                    probe_reported = True

            buf = drain_debug_prefix(buf)

            while True:
                parsed, buf, last_reported_seq = parse_jpeg_frame(buf, last_reported_seq)
                if parsed is None:
                    break

                probe_reported = True
                frame, width, height, seq = parsed
                output_frame = rotate_jpeg_payload(frame, args.rotate)
                output_width, output_height = (height, width) if args.rotate in (90, 270) else (width, height)
                frame_idx += 1
                elapsed = time.time() - t0
                fps = frame_idx / elapsed if elapsed > 0 else 0.0
                print(
                    f"\rframes={frame_idx} seq={seq} {output_width}x{output_height} jpeg  "
                    f"bytes={total_bytes}  fps={fps:.2f}  buffered={len(buf)}",
                    end="",
                    flush=True,
                )

                if cv2 is not None:
                    import numpy as np

                    img = cv2.imdecode(np.frombuffer(output_frame, dtype=np.uint8), cv2.IMREAD_COLOR)
                    if img is not None:
                        cv2.imshow("OV2640 JPEG", img)
                        if cv2.waitKey(1) & 0xFF == ord("q"):
                            raise KeyboardInterrupt

                if args.save_every > 0 and (frame_idx % args.save_every == 0):
                    saved_idx += 1
                    path = os.path.join(out_dir, f"frame_{saved_idx:06d}.jpg")
                    with open(path, "wb") as f:
                        f.write(output_frame)

    except KeyboardInterrupt:
        elapsed = time.time() - t0
        print(f"\nStopped. frames={frame_idx} saved={saved_idx} bytes={total_bytes} elapsed={elapsed:.1f}s")
    finally:
        ser.close()
        if cv2 is not None:
            cv2.destroyAllWindows()


if __name__ == "__main__":
    main()
