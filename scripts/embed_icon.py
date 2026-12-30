import ctypes
import struct
import sys

kernel32 = ctypes.windll.kernel32
kernel32.BeginUpdateResourceW.argtypes = [ctypes.c_wchar_p, ctypes.c_int]
kernel32.BeginUpdateResourceW.restype = ctypes.c_void_p
kernel32.UpdateResourceW.argtypes = [
    ctypes.c_void_p,
    ctypes.c_void_p,
    ctypes.c_void_p,
    ctypes.c_ushort,
    ctypes.c_void_p,
    ctypes.c_uint,
]
kernel32.UpdateResourceW.restype = ctypes.c_int
kernel32.EndUpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_int]
kernel32.EndUpdateResourceW.restype = ctypes.c_int

RT_ICON = ctypes.c_void_p(3)
RT_GROUP_ICON = ctypes.c_void_p(14)
LANG_NEUTRAL = 0x0409


def embed_ico(exe_path: str, ico_path: str) -> None:
    with open(ico_path, "rb") as f:
        data = f.read()

    reserved, ico_type, count = struct.unpack_from("<HHH", data, 0)
    if reserved != 0 or ico_type != 1 or count == 0:
        raise ValueError("Invalid ICO file")

    h = kernel32.BeginUpdateResourceW(exe_path, 0)
    if not h:
        raise OSError(f"BeginUpdateResourceW failed for {exe_path}")

    grp = bytearray(struct.pack("<HHH", 0, 1, count))
    for i in range(count):
        off = 6 + i * 16
        w, h_px, colors, res, planes, bpp, size, img_off = struct.unpack_from("<BBBBHHII", data, off)
        img = data[img_off : img_off + size]
        res_id = i + 1
        ok = kernel32.UpdateResourceW(h, RT_ICON, ctypes.c_void_p(res_id), LANG_NEUTRAL, img, len(img))
        if not ok:
            kernel32.EndUpdateResourceW(h, 1)
            raise OSError(f"UpdateResourceW RT_ICON {res_id} failed")
        grp.extend(struct.pack("<BBBBHHIH", w, h_px, colors, res, planes, bpp, size, res_id))

    ok = kernel32.UpdateResourceW(h, RT_GROUP_ICON, ctypes.c_void_p(1), LANG_NEUTRAL, bytes(grp), len(grp))
    if not ok:
        kernel32.EndUpdateResourceW(h, 1)
        raise OSError("UpdateResourceW RT_GROUP_ICON failed")

    if not kernel32.EndUpdateResourceW(h, 0):
        raise OSError("EndUpdateResourceW failed")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print("Usage: embed_icon.py <exe_path> <ico_path>")
        sys.exit(1)
    embed_ico(sys.argv[1], sys.argv[2])
    print(f"Embedded {sys.argv[2]} into {sys.argv[1]}")
