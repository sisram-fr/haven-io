# haven-io: reads and rebuilds the LittleFS image of a board, keeping its device files.
# Needs the "littlefs-python" package (pip install littlefs-python), or its folder in
# the HAVEN_LFS_LIB environment variable. Run it with "python -I".
#
#   fs_tool.py list    <image>                      files, blinds, position and sequence
#   fs_tool.py extract <image> <folder>             copies every file of the image
#   fs_tool.py rebuild <board image> <data folder> <new image>
#       new image = the files of <data folder> (firmware/data, or a release filesystem
#       extracted with "extract") + the device files of <board image>
import json
import os
import sys

if os.environ.get("HAVEN_LFS_LIB"):
    sys.path.insert(0, os.environ["HAVEN_LFS_LIB"])
from littlefs import LittleFS  # noqa: E402

BLOCK_SIZE = 4096
# Files written by the board itself: never replaced by the ones of a build (empty "{}").
DEVICE_FILES = ("1W.json", "RemoteMap.json", "Cozy2W.json", "sysTable.json")


def mount(path):
    data = open(path, "rb").read()
    fs = LittleFS(block_size=BLOCK_SIZE, block_count=len(data) // BLOCK_SIZE, mount=False)
    fs.context.buffer[:] = data
    fs.mount()
    return fs, len(data)


def blinds(raw):
    try:
        doc = json.loads(raw)
    except ValueError:
        return "1W.json is not valid JSON"
    if not isinstance(doc, dict):
        return "1W.json is not a JSON object"
    rows = [f"{v.get('name', '?')}: position {v.get('position', '?')}, sequence {v.get('sequence', '?')}"
            for v in doc.values() if isinstance(v, dict)]
    return f"{len(rows)} blind(s)" + "".join("\n  " + r for r in rows)


def cmd_list(image):
    fs, size = mount(image)
    print(f"{image}: {size} bytes, files: {sorted(fs.listdir('/'))}")
    if "1W.json" in fs.listdir("/"):
        print(blinds(fs.open("/1W.json", "rb").read()))


def cmd_extract(image, folder):
    fs, _ = mount(image)
    count = 0
    for root, _, files in fs.walk("/"):
        for name in files:
            src = root.rstrip("/") + "/" + name
            dst = os.path.join(folder, src.lstrip("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with fs.open(src, "rb") as a, open(dst, "wb") as b:
                b.write(a.read())
            count += 1
    print(f"extracted {count} files to {folder}")


def cmd_rebuild(board_image, data_dir, out):
    old, size = mount(board_image)
    present = old.listdir("/")
    keep = {n: old.open("/" + n, "rb").read() for n in DEVICE_FILES if n in present}
    if "1W.json" not in keep:
        sys.exit("refused: the board image has no 1W.json (wrong image or offset?)")
    # A release image has an empty 1W.json: taking it for the board's would lose every blind.
    if json.loads(keep["1W.json"] or b"{}") == {} and os.environ.get("HAVEN_ALLOW_NO_BLIND") != "1":
        sys.exit("refused: the board image has no blind. Is it really read from the board? "
                 "(set HAVEN_ALLOW_NO_BLIND=1 for a board with no blind yet)")
    new = LittleFS(block_size=BLOCK_SIZE, block_count=size // BLOCK_SIZE)
    for root, _, files in os.walk(data_dir):
        rel = os.path.relpath(root, data_dir).replace("\\", "/")
        if rel != ".":
            new.makedirs("/" + rel, exist_ok=True)
        for name in files:
            path = "/" + name if rel == "." else "/" + rel + "/" + name
            with new.open(path, "wb") as f:
                f.write(open(os.path.join(root, name), "rb").read())
    for name, raw in keep.items():
        with new.open("/" + name, "wb") as f:
            f.write(raw)
    image = bytes(new.context.buffer)
    open(out, "wb").write(image)
    check, _ = mount(out)
    same = all(check.open("/" + n, "rb").read() == raw for n, raw in keep.items())
    web = sum(len(f) for _, _, f in check.walk("/web_interface_data"))
    print(f"{out}: {len(image)} bytes, device files kept: {same} ({', '.join(keep)}), web files: {web}")
    print(blinds(keep["1W.json"]))
    if not same or web == 0:
        sys.exit("refused: check the image before flashing it")


if __name__ == "__main__":
    commands = {"list": (cmd_list, 1), "extract": (cmd_extract, 2), "rebuild": (cmd_rebuild, 3)}
    if len(sys.argv) < 2 or sys.argv[1] not in commands or len(sys.argv) != commands[sys.argv[1]][1] + 2:
        sys.exit("usage: fs_tool.py list <image> | extract <image> <folder> | rebuild <board image> <data folder> <new image>")
    commands[sys.argv[1]][0](*sys.argv[2:])
