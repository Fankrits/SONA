"""PNG files, without an image library: solid test pictures and screenshots."""
import struct
import zlib


def write(path, width, height, rgb):
    """Writes `rgb` (width * height * 3 bytes) to `path`."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows))
                     + chunk(b"IEND", b""))


def solid(path, colour, width=120, height=120):
    """A picture of one colour, given as (r, g, b)."""
    write(path, width, height, bytes(colour) * (width * height))
    return path


def size(data):
    """(width, height) of the PNG in `data`, or None."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    return struct.unpack(">II", data[16:24])
