"""Brand the unsigned CEF bootstrap as Jaura without changing executable code."""
import ctypes
import pathlib
import struct
import sys


def aligned(blob):
    return blob + b"\0" * (-len(blob) % 4)


def wide(value):
    return (value + "\0").encode("utf-16le")


def block(key, value=b"", children=(), text=False):
    data = aligned(b"\0" * 6 + wide(key)) + aligned(value)
    data += b"".join(aligned(child) for child in children)
    return struct.pack("<HHH", len(data), len(value) // 2 if text else len(value), int(text)) + data[6:]


def version_resource():
    fields = {
        "CompanyName": "DeathAmir", "FileDescription": "Jaura",
        "ProductName": "Jaura", "InternalName": "Jaura",
        "OriginalFilename": "Jaura.exe", "FileVersion": "0.1.0",
        "ProductVersion": "0.1.0",
        "LegalCopyright": "Jaura; includes the Chromium Embedded Framework Authors' bootstrap",
    }
    strings = [block(k, wide(v), text=True) for k, v in fields.items()]
    string_info = block("StringFileInfo", children=[block("040904b0", children=strings, text=True)], text=True)
    var_info = block("VarFileInfo", children=[block("Translation", struct.pack("<HH", 0x409, 1200))], text=True)
    fixed = struct.pack("<13I", 0xFEEF04BD, 0x10000, 1, 0, 1, 0, 0x3F, 0, 0x40004, 1, 0, 0, 0)
    return block("VS_VERSION_INFO", fixed, [string_info, var_info])


def signed_image(path):
    data = path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe+4] != b"PE\0\0":
        raise ValueError("Invalid PE image")
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    if magic not in (0x10B, 0x20B):
        raise ValueError("Invalid PE optional header")
    directories = opt + (96 if magic == 0x10B else 112)
    return any(struct.unpack_from("<II", data, directories + 4 * 8))


def main():
    path = pathlib.Path(sys.argv[1]).resolve()
    if signed_image(path):
        print("Signed CEF bootstrap left unchanged; preserving Authenticode.")
        return
    from ctypes import wintypes
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
    api.BeginUpdateResourceW.restype = wintypes.HANDLE
    api.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p, wintypes.DWORD]
    api.UpdateResourceW.restype = wintypes.BOOL
    api.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
    api.EndUpdateResourceW.restype = wintypes.BOOL
    handle = api.BeginUpdateResourceW(str(path), False)
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    resource = version_resource()
    buffer = ctypes.create_string_buffer(resource)
    if not api.UpdateResourceW(handle, 16, 1, 0x409, buffer, len(resource)):
        error = ctypes.get_last_error()
        api.EndUpdateResourceW(handle, True)
        raise ctypes.WinError(error)
    if not api.EndUpdateResourceW(handle, False):
        raise ctypes.WinError(ctypes.get_last_error())
    print("Jaura executable version metadata updated.")


if __name__ == "__main__":
    main()
