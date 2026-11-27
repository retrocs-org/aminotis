"""Build the classic four-pen AmiNotis Workbench icons."""
from pathlib import Path
from struct import pack, pack_into

ROOT = Path(__file__).resolve().parents[1]
WIDTH = 44
HEIGHT = 44


def encode_planes(pens):
    stride = (WIDTH + 15) // 16 * 16
    data = bytearray()
    for plane in range(2):
        for y in range(HEIGHT):
            for start in range(0, stride, 16):
                bits = 0
                for x in range(start, min(start + 16, WIDTH)):
                    bits |= ((pens[y * WIDTH + x] >> plane) & 1) << (15 - x + start)
                data.extend(pack('>H', bits))
    return data


def disk_object(planes, tool=None):
    data = bytearray(78)
    pack_into('>HH', data, 0, 0xE310, 1)
    pack_into('>hhhhHHH', data, 8, 0, 0, WIDTH, HEIGHT, 4, 1, 1)
    pack_into('>I', data, 22, 1)
    pack_into('>I', data, 44, 1)
    data[48] = 4 if tool else 3
    pack_into('>I', data, 50, bool(tool))
    pack_into('>II', data, 58, 0x80000000, 0x80000000)
    pack_into('>I', data, 74, 32768)
    data.extend(pack('>hhhhhIBBI', 0, 0, WIDTH, HEIGHT, 2, 1, 3, 0, 0))
    data.extend(planes)
    if tool:
        encoded = tool.encode('ascii') + b'\0'
        data.extend(pack('>I', len(encoded)) + encoded)
    return data


def application_planes(preferences):
    """Draw the two tool icons using the Workbench four-pen palette."""
    pixels = [0] * (WIDTH * HEIGHT)

    def rect(x, y, w, h, pen):
        for row in range(y, y + h):
            pixels[row * WIDTH + x:row * WIDTH + x + w] = [pen] * w

    rect(5, 9, 37, 32, 1)  # cast shadow
    rect(2, 5, 38, 33, 1)
    rect(3, 6, 36, 31, 2)
    rect(4, 7, 34, 8, 3)
    rect(6, 9, 4, 4, 2)
    rect(31, 9, 5, 3, 1)
    if preferences:
        for y, x in ((20, 15), (26, 26), (32, 20)):
            rect(8, y, 24, 1, 1)
            rect(x, y - 2, 5, 5, 1)
            rect(x + 1, y - 1, 3, 3, 3)
    else:
        for y, length in ((19, 17), (25, 12), (31, 18)):
            rect(8, y, 4, 4, 3)
            rect(15, y + 1, length, 2, 1)
        rect(29, 26, 7, 7, 3)
        rect(31, 28, 3, 3, 2)
    return encode_planes(pixels)


if __name__ == '__main__':
    icons = ROOT / 'Icons'
    (icons / 'AmiNotisDashboard.info').write_bytes(disk_object(application_planes(False)))
    (icons / 'AmiNotisPrefs.info').write_bytes(disk_object(application_planes(True)))
    (icons / 'AmiNotis.guide.info').write_bytes(
        disk_object(application_planes(False), 'SYS:Utilities/MultiView'))
