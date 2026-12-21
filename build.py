import datetime
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import uuid
import zipfile
from pathlib import Path

import pefile

ROOT = Path(__file__).resolve().parent
TABLES = ROOT / "installer" / "tables"
FILES = ROOT / "installer" / "files"
PATCHES = ROOT / "installer" / "patches.json"
DIST = ROOT / "dist"
SRC = ROOT / "src"
CORE = "Core601"
SERVICE = "Service"
MINGW = "x86_64-w64-mingw32-"
SQLITE_URL = "https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip"
SQLITE_SHA3 = "92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30"
CACHE = ROOT / ".cache"
LIBS = ["ws2_32", "ole32", "oleaut32", "uuid", "uxtheme", "comdlg32", "iphlpapi", "shlwapi", "shell32", "gdi32", "user32", "advapi32"]
RT_VERSION = 16
RT_DIALOG = 5
RT_MENU = 4
RT_STRING = 6
PAYPAL = re.compile(rb"(?i)paypal|p\0a\0y\0p\0a\0l\0")
EMAIL = re.compile(rb"[A-Za-z0-9._%+-]{2,}@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}")
EMAIL_WIDE = re.compile(rb"(?:[A-Za-z0-9._%+-]\0){2,}@\0(?:[A-Za-z0-9-]\0)+(?:\.\0(?:[A-Za-z0-9-]\0)+)*\.\0(?:[A-Za-z]\0){2,}")
SWITCH = re.compile(rb"\x8b[\x84\x8c\x94\x9c\xa4\xac\xb4\xbc][\x80-\xbf](....)", re.S)


def read_version():
    text = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+(\.\d+){2,3}", text):
        sys.exit(f"VERSION holds '{text}', expected major.minor.patch")
    return text


def file_version(version):
    parts = [int(p) for p in version.split(".")]
    return parts + [0] * (4 - len(parts))


class Table:
    def __init__(self, text, name):
        newline = "\r\n" if "\r\n" in text else "\n"
        lines = text.split(newline)
        self.name = name
        self.head = lines[:3]
        columns = self.head[0].count("\t")
        self.rows = []
        current = None
        for line in lines[3:]:
            if current is None and not line:
                continue
            current = line if current is None else current + newline + line
            if current.count("\t") >= columns:
                self.rows.append(current.split("\t"))
                current = None
        if current is not None:
            sys.exit(f"{name} ends in the middle of a row")

    @classmethod
    def load(cls, path):
        return cls(path.read_bytes().decode("cp1252"), path.name)

    def save(self, path):
        lines = list(self.head)
        for row in self.rows:
            fields = [field.replace("\r\n", "\x11\x19").replace("\n", "\0") for field in row]
            if any("\r" in field for field in fields):
                sys.exit(f"{self.name} holds a carriage return the installer format cannot carry")
            lines.append("\t".join(fields))
        path.write_bytes(("\r\n".join(lines) + "\r\n").encode("cp1252"))


class Block:
    def __init__(self, key, kind, value, children):
        self.key = key
        self.kind = kind
        self.value = value
        self.children = children


def align(n):
    return (n + 3) & ~3


def parse_block(data, start):
    length, value_length, kind = struct.unpack_from("<HHH", data, start)
    end = start + length
    key_end = start + 6
    while data[key_end:key_end + 2] != b"\0\0":
        key_end += 2
    key = data[start + 6:key_end].decode("utf-16-le")
    pos = start + align(key_end + 2 - start)
    size = min(value_length * 2 if kind == 1 else value_length, end - pos)
    value = data[pos:pos + size]
    pos = start + align(pos + size - start)
    children = []
    while pos < end:
        child, child_length = parse_block(data, pos)
        children.append(child)
        pos = start + align(pos + child_length - start)
    return Block(key, kind, value, children), length


def build_block(block):
    out = bytearray(6)
    out += block.key.encode("utf-16-le") + b"\0\0"
    out += b"\0" * (align(len(out)) - len(out))
    out += block.value
    for child in block.children:
        out += b"\0" * (align(len(out)) - len(out))
        out += build_block(child)
    value_length = len(block.value) // 2 if block.kind == 1 else len(block.value)
    struct.pack_into("<HHH", out, 0, len(out), value_length, block.kind)
    return bytes(out)


def walk(block):
    yield block
    for child in block.children:
        yield from walk(child)


def stamp(source, target, version):
    numbers = file_version(version)
    text = ", ".join(str(n) for n in numbers)
    pe = pefile.PE(str(source))
    data = bytearray(pe.__data__)
    entries = [e for e in pe.DIRECTORY_ENTRY_RESOURCE.entries if e.id == RT_VERSION]
    if len(entries) != 1:
        sys.exit(f"{source} has no single version resource")
    leaf = entries[0].directory.entries[0].directory.entries[0].data
    offset = pe.get_offset_from_rva(leaf.struct.OffsetToData)
    size = leaf.struct.Size
    root, length = parse_block(bytes(data[offset:offset + size]), 0)
    if build_block(root) != bytes(data[offset:offset + length]):
        sys.exit(f"{source} has a version resource this build cannot rewrite")
    fixed = bytearray(root.value)
    ms = (numbers[0] << 16) | numbers[1]
    ls = (numbers[2] << 16) | numbers[3]
    struct.pack_into("<IIII", fixed, 8, ms, ls, ms, ls)
    root.value = bytes(fixed)
    for block in walk(root):
        if block.kind == 1 and block.key in ("FileVersion", "ProductVersion"):
            block.value = (text + "\0").encode("utf-16-le")
    rebuilt = build_block(root)
    if len(rebuilt) > size:
        sys.exit(f"{source} has no room for version {version}")
    data[offset:offset + size] = rebuilt + b"\0" * (size - len(rebuilt))
    if len(rebuilt) != length:
        struct.pack_into("<I", data, leaf.struct.get_file_offset() + 4, len(rebuilt))
    pe.close()
    pe = pefile.PE(data=bytes(data))
    pe.OPTIONAL_HEADER.CheckSum = pe.generate_checksum()
    target.write_bytes(pe.write())
    pe.close()


def load_patches():
    return json.loads(PATCHES.read_text(encoding="utf-8"))


def resource_tree(pe):
    tree = []
    for kind in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        names = []
        for name in kind.directory.entries:
            langs = []
            for lang in name.directory.entries:
                if kind.name or name.name or lang.name:
                    sys.exit("a resource carries a name this build cannot rewrite")
                entry = lang.data.struct
                langs.append([lang.id, pe.get_data(entry.OffsetToData, entry.Size), entry.CodePage])
            names.append([name.id, langs])
        tree.append([kind.id, names])
    return tree


def align8(n):
    return (n + 7) & ~7


def pack_resources(tree, rva, timestamp):
    def header(count):
        return struct.pack("<IIHHHH", 0, timestamp, 0, 0, 0, count)

    name_dirs = [names for _, names in tree]
    lang_dirs = [langs for names in name_dirs for _, langs in names]
    offset = 16 + 8 * len(tree)
    name_offsets = []
    for names in name_dirs:
        name_offsets.append(offset)
        offset += 16 + 8 * len(names)
    lang_offsets = []
    for langs in lang_dirs:
        lang_offsets.append(offset)
        offset += 16 + 8 * len(langs)
    leaves = [leaf for langs in lang_dirs for leaf in langs]
    entries_at = offset
    data_at = align8(entries_at + 16 * len(leaves))
    out = bytearray(header(len(tree)))
    for (kind, _), at in zip(tree, name_offsets):
        out += struct.pack("<II", kind, 0x80000000 | at)
    subdir = iter(lang_offsets)
    for names in name_dirs:
        out += header(len(names))
        for name, _ in names:
            out += struct.pack("<II", name, 0x80000000 | next(subdir))
    leaf = 0
    for langs in lang_dirs:
        out += header(len(langs))
        for lang, _, _ in langs:
            out += struct.pack("<II", lang, entries_at + 16 * leaf)
            leaf += 1
    records = bytearray()
    blobs = bytearray()
    for _, data, codepage in leaves:
        records += struct.pack("<IIII", rva + data_at + len(blobs), len(data), codepage, 0)
        blobs += data + b"\0" * (align8(len(data)) - len(data))
    out += records
    out += b"\0" * (data_at - len(out))
    return bytes(out + blobs)


def skip_text(data, pos):
    first = struct.unpack_from("<H", data, pos)[0]
    if first == 0:
        return pos + 2
    if first == 0xFFFF:
        return pos + 4
    while data[pos:pos + 2] != b"\0\0":
        pos += 2
    return pos + 2


def edit_dialog(data, drop, layout, texts, where):
    if struct.unpack_from("<HH", data) != (1, 0xFFFF):
        sys.exit(f"dialog {where} is not a DIALOGEX this build can rewrite")
    style = struct.unpack_from("<I", data, 12)[0]
    count = struct.unpack_from("<H", data, 16)[0]
    pos = 26
    for _ in range(3):
        pos = skip_text(data, pos)
    if style & 0x40:
        pos = skip_text(data, pos + 6)
    head = bytearray(data[:pos])
    items = []
    for _ in range(count):
        pos = align(pos)
        start = pos
        pos = skip_text(data, skip_text(data, pos + 24))
        pos += 2 + struct.unpack_from("<H", data, pos)[0]
        items.append(bytearray(data[start:pos]))
    if pos != len(data):
        sys.exit(f"dialog {where} has bytes after its last control")
    ids = [struct.unpack_from("<I", item, 20)[0] & 0xFFFF for item in items]
    for control in drop:
        if control not in ids:
            sys.exit(f"dialog {where} has no control {control}")
    for control, rect in layout.items():
        if ids.count(control) != 1:
            sys.exit(f"dialog {where} has {ids.count(control)} controls {control}")
        struct.pack_into("<hhhh", items[ids.index(control)], 12, *rect)
    for control, text in texts.items():
        if ids.count(control) != 1:
            sys.exit(f"dialog {where} has {ids.count(control)} controls {control}")
        item = items[ids.index(control)]
        start = skip_text(item, 24)
        if struct.unpack_from("<H", item, start)[0] in (0, 0xFFFF):
            sys.exit(f"dialog {where} control {control} has no text this build can rewrite")
        item[start:skip_text(item, start)] = text.encode("utf-16-le") + b"\0\0"
    kept =[item for item, control in zip(items, ids) if control not in drop]
    struct.pack_into("<H", head, 16, len(kept))
    out = head
    for item in kept:
        out += b"\0" * (align(len(out)) - len(out))
        out += item
    return bytes(out)


def edit_menu(data, drop, where):
    if struct.unpack_from("<HH", data) != (0, 0):
        sys.exit(f"menu {where} is not a MENU this build can rewrite")

    def read(pos):
        items = []
        while True:
            flags = struct.unpack_from("<H", data, pos)[0]
            if flags & 0x10:
                end = skip_text(data, pos + 2)
                raw = bytearray(data[pos:end])
                children, pos = read(end)
                items.append([None, raw, children])
            else:
                end = skip_text(data, pos + 4)
                items.append([struct.unpack_from("<H", data, pos + 2)[0], bytearray(data[pos:end]), None])
                pos = end
            if flags & 0x80:
                return items, pos

    def write(items):
        kept = [item for item in items if item[0] not in drop]
        out = bytearray()
        for n, (_, raw, children) in enumerate(kept):
            flags = struct.unpack_from("<H", raw)[0] & ~0x80
            struct.pack_into("<H", raw, 0, flags | (0x80 if n == len(kept) - 1 else 0))
            out += raw
            if children is not None:
                out += write(children)
        return out

    def ids(items):
        found = []
        for control, _, children in items:
            found += [control] if children is None else ids(children)
        return found

    items, end = read(4)
    if end != len(data):
        sys.exit(f"menu {where} has bytes after its last item")
    for control in drop:
        if ids(items).count(control) != 1:
            sys.exit(f"menu {where} has {ids(items).count(control)} items {control}")
    return bytes(data[:4] + write(items))


def edit_strings(data, block, drop, fixes, where):
    texts = []
    pos = 0
    for _ in range(16):
        length = struct.unpack_from("<H", data, pos)[0]
        texts.append(data[pos + 2:pos + 2 + 2 * length])
        pos += 2 + 2 * length
    for string in drop:
        if not texts[string - (block - 1) * 16]:
            sys.exit(f"string table {where} has no string {string}")
        texts[string - (block - 1) * 16] = b""
    for string, old, new in fixes:
        text = texts[string - (block - 1) * 16].decode("utf-16-le")
        if text.count(old) != 1:
            sys.exit(f"string {string} in string table {where} holds '{old}' {text.count(old)} times")
        texts[string - (block - 1) * 16] = text.replace(old, new).encode("utf-16-le")
    return b"".join(struct.pack("<H", len(text) // 2) + text for text in texts)


def rebuild_resources(data, rules):
    pe = pefile.PE(data=bytes(data))
    tree = resource_tree(pe)
    remove = {tuple(pair) for pair in rules["remove"]}
    found = set()
    for kind in tree:
        found |= {(kind[0], name) for name, _ in kind[1]}
        kind[1] = [entry for entry in kind[1] if (kind[0], entry[0]) not in remove]
    if remove - found:
        sys.exit(f"resources {sorted(remove - found)} are missing")
    tree = [kind for kind in tree if kind[1]]
    drop = {}
    for dialog, control in rules["remove_controls"]:
        drop.setdefault(dialog, set()).add(control)
    layout = {}
    for dialog, lang, control, x, y, cx, cy in rules["layout"]:
        layout.setdefault((dialog, lang), {})[control] = (x, y, cx, cy)
    texts = {}
    for dialog, lang, control, text in rules["dialog_texts"]:
        texts.setdefault((dialog, lang), {})[control] = text
    used = set()
    for kind, names in tree:
        if kind != RT_DIALOG:
            continue
        for name, langs in names:
            for leaf in langs:
                key = (name, leaf[0])
                if name in drop or key in layout or key in texts:
                    leaf[1] = edit_dialog(leaf[1], drop.get(name, set()), layout.get(key, {}), texts.get(key, {}), f"{name}/{leaf[0]}")
                    used.add(key)
    if (set(layout) | set(texts)) - used:
        sys.exit(f"dialogs {sorted((set(layout) | set(texts)) - used)} are missing")
    menus = {}
    for menu, control in rules["remove_menu_items"]:
        menus.setdefault(menu, set()).add(control)
    blocks = {}
    for string in rules["remove_strings"]:
        blocks.setdefault(string // 16 + 1, set()).add(string)
    fixes = {}
    for lang, string, old, new in rules["string_fixes"]:
        fixes.setdefault((string // 16 + 1, lang), []).append((string, old, new))
    edited = set()
    fixed = set()
    for kind, names in tree:
        for name, langs in names:
            for leaf in langs:
                if kind == RT_MENU and name in menus:
                    leaf[1] = edit_menu(leaf[1], menus[name], f"{name}/{leaf[0]}")
                    edited.add((kind, name))
                if kind == RT_STRING and (name in blocks or (name, leaf[0]) in fixes):
                    leaf[1] = edit_strings(leaf[1], name, blocks.get(name, set()), fixes.get((name, leaf[0]), []), f"{name}/{leaf[0]}")
                    edited.add((kind, name))
                    fixed.add((name, leaf[0]))
            langs[:] = [leaf for leaf in langs if not (kind == RT_STRING and leaf[1] == bytes(32))]
        names[:] = [entry for entry in names if entry[1]]
    wanted = {(RT_MENU, name) for name in menus} | {(RT_STRING, name) for name in blocks}
    if wanted - edited:
        sys.exit(f"resources {sorted(wanted - edited)} are missing")
    if set(fixes) - fixed:
        sys.exit(f"string tables {sorted(set(fixes) - fixed)} are missing")
    slot = pe.OPTIONAL_HEADER.DATA_DIRECTORY[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_RESOURCE"]]
    section = [s for s in pe.sections if s.VirtualAddress == slot.VirtualAddress]
    if len(section) != 1:
        sys.exit("the resources do not start a section of their own")
    section = section[0]
    blob = pack_resources(tree, slot.VirtualAddress, pe.DIRECTORY_ENTRY_RESOURCE.struct.TimeDateStamp)
    if len(blob) > section.SizeOfRawData:
        sys.exit("the rewritten resources no longer fit their section")
    start = section.PointerToRawData
    data[start:start + section.SizeOfRawData] = blob + b"\0" * (section.SizeOfRawData - len(blob))
    struct.pack_into("<I", data, slot.get_file_offset() + 4, len(blob))
    pe.close()
    return data


def patch(source, spec, rules, version):
    data = bytearray(source.read_bytes())
    if hashlib.sha256(data).hexdigest() != spec["sha256"]:
        sys.exit(f"{source} is not the file installer/patches.json was written for")
    for offset, value in spec["bytes"]:
        value = bytes.fromhex(value)
        data[offset:offset + len(value)] = value
    for offset, length, value in spec["fill"]:
        data[offset:offset + length] = bytes.fromhex(value) * length
    if "version_text" in spec:
        old = spec["version_text"]
        new = old.replace(old.split(" ")[0], version, 1)
        hits = [m.start() for m in re.finditer(re.escape(old.encode("utf-16-le")), data)]
        if len(hits) != 1 or hits[0] % 2:
            sys.exit(f"{source} holds '{old}' {len(hits)} times")
        end = hits[0]
        while data[end:end + 2] != b"\0\0":
            end += 2
        text = data[hits[0]:end].decode("utf-16-le").replace(old, new, 1).encode("utf-16-le")
        if len(text) > end - hits[0]:
            sys.exit(f"{source} has no room for version {version} in '{old}'")
        data[hits[0]:end] = text + b"\0" * (end - hits[0] - len(text))
    if spec.get("resources"):
        data = rebuild_resources(data, rules)
    return bytes(data)


def read_stamp(path):
    pe = pefile.PE(str(path))
    info = pe.VS_FIXEDFILEINFO[0]
    numbers = [info.FileVersionMS >> 16, info.FileVersionMS & 0xFFFF, info.FileVersionLS >> 16, info.FileVersionLS & 0xFFFF]
    strings = {}
    for entry in pe.FileInfo[0]:
        for table in getattr(entry, "StringTable", []):
            strings.update({k.decode(): v.decode() for k, v in table.entries.items()})
    checksum_ok = pe.OPTIONAL_HEADER.CheckSum == pe.generate_checksum()
    pe.close()
    return numbers, strings, checksum_ok


def filled_switch_cases(data, fills):
    pe = pefile.PE(data=data)
    code = next(s for s in pe.sections if s.Characteristics & 0x20)
    funcs = [(e.struct.BeginAddress, e.struct.EndAddress) for e in pe.DIRECTORY_ENTRY_EXCEPTION]
    filled = [(pe.get_rva_from_offset(o), pe.get_rva_from_offset(o) + n) for o, n, v in fills if v == "cc"]
    found = []
    for match in SWITCH.finditer(data, code.PointerToRawData, code.PointerToRawData + code.Misc_VirtualSize):
        at = pe.get_rva_from_offset(match.start())
        table = struct.unpack("<I", match.group(1))[0]
        if not code.VirtualAddress <= table < code.VirtualAddress + code.Misc_VirtualSize or any(a <= at < b for a, b in filled):
            continue
        begin, end = next(((b, e) for b, e in funcs if b <= at < e), (0, 0))
        pos = pe.get_offset_from_rva(table)
        while begin <= (target := struct.unpack_from("<I", data, pos)[0]) < end:
            if any(a <= target < b for a, b in filled):
                found.append(target)
            pos += 4
    pe.close()
    return found


def run(*args, cwd=None):
    result = subprocess.run(args, cwd=cwd, capture_output=True)
    if result.returncode != 0:
        sys.exit(f"{' '.join(map(str, args))} failed:\n{result.stdout.decode(errors='replace')}{result.stderr.decode(errors='replace')}")
    return result.stdout


def fetch_sqlite(work):
    archive = CACHE / SQLITE_URL.rsplit("/", 1)[-1]
    if not archive.exists() or hashlib.sha3_256(archive.read_bytes()).hexdigest() != SQLITE_SHA3:
        CACHE.mkdir(exist_ok=True)
        with urllib.request.urlopen(SQLITE_URL, timeout=120) as response:
            archive.write_bytes(response.read())
    if hashlib.sha3_256(archive.read_bytes()).hexdigest() != SQLITE_SHA3:
        sys.exit(f"{SQLITE_URL} does not match the SQLite release this build was written for")
    with zipfile.ZipFile(archive) as bundle:
        for name in bundle.namelist():
            if name.endswith(("/sqlite3.c", "/sqlite3.h")):
                (work / name.rsplit("/", 1)[-1]).write_bytes(bundle.read(name))


def write_version(work, version):
    numbers = file_version(version)
    (work / "version.h").write_text(
        f"#define NSM_FILEVERSION {','.join(map(str, numbers))}\n"
        f"#define NSM_FILEVERSION_TEXT \"{', '.join(map(str, numbers))}\"\n"
        f"#define NSM_VERSION_TEXT L\"{version}\"\n", encoding="ascii")


def compile_service(version, out):
    work = Path(tempfile.mkdtemp(prefix="nsm-service-"))
    try:
        write_version(work, version)
        flags = ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-DUNICODE", "-D_UNICODE", "-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00", "-fno-exceptions", "-fno-rtti"]
        objects = [str(work / "nsmsvc.o"), str(work / "resources.o")]
        run(MINGW + "g++", "-c", *flags, "-o", objects[0], str(SRC / "service" / "nsmsvc.cpp"))
        run(MINGW + "windres", "-c", "65001", "-I", str(work), "-O", "coff", "-o", objects[1], str(SRC / "service" / "nsmsvc.rc"))
        run(MINGW + "g++", "-s", "-static", "-static-libgcc", "-static-libstdc++", "-o", str(out), *objects, "-ladvapi32")
    finally:
        shutil.rmtree(work, ignore_errors=True)


def compile_core(version, out):
    work = Path(tempfile.mkdtemp(prefix="nsm-core-"))
    try:
        fetch_sqlite(work)
        write_version(work, version)
        flags = ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-DUNICODE", "-D_UNICODE", "-DWINVER=0x0601", "-D_WIN32_WINNT=0x0601", "-fno-exceptions", "-fno-rtti", "-I", str(work)]
        objects = [str(work / "sqlite3.o")]
        run(MINGW + "gcc", "-c", "-O2", "-DSQLITE_OMIT_LOAD_EXTENSION", "-DSQLITE_DEFAULT_MEMSTATUS=0", "-DSQLITE_DQS=0", "-DSQLITE_OMIT_DEPRECATED", "-o", objects[-1], str(work / "sqlite3.c"))
        for source in sorted(SRC.glob("*.cpp")):
            objects.append(str(work / (source.stem + ".o")))
            run(MINGW + "g++", "-c", *flags, "-o", objects[-1], str(source))
        resources = str(work / "resources.o")
        run(MINGW + "windres", "-c", "65001", "-I", str(work), "-I", str(SRC / "res"), "-O", "coff", "-o", resources, str(SRC / "res" / "nsm.rc"))
        run(MINGW + "g++", "-shared", "-s", "-static", "-static-libgcc", "-static-libstdc++", "-o", str(out), *objects, resources, str(SRC / "nsm.def"), *[f"-l{lib}" for lib in LIBS])
    finally:
        shutil.rmtree(work, ignore_errors=True)


def build(version, core=None, service=None):
    tables = {path.stem: Table.load(path) for path in sorted(TABLES.glob("*.idt"))}
    properties = {row[0]: row[1] for row in tables["Property"].rows}
    numbers = file_version(version)
    values = {
        "@VERSION@": version,
        "@FILEVERSION@": ".".join(str(n) for n in numbers),
        "@PRODUCTCODE@": "{%s}" % str(uuid.uuid5(uuid.UUID(properties["UpgradeCode"]), "ProductCode " + version)).upper(),
        "@PACKAGECODE@": "{%s}" % str(uuid.uuid4()).upper(),
        "@TIMESTAMP@": datetime.datetime.now(datetime.timezone.utc).strftime("%Y/%m/%d %H:%M:%S"),
    }

    patches = load_patches()
    work = Path(tempfile.mkdtemp(prefix="nsm-build-"))
    try:
        cab = work / "cab"
        cab.mkdir()
        patched = work / "patched"
        patched.mkdir()
        unused = set(patches["files"])
        for row in tables["File"].rows:
            target = cab / row[0]
            name = row[2].split("|")[-1]
            source = FILES / row[1] / name
            spec = patches["files"].get(f"{row[1]}/{name}")
            if core and row[1] == CORE and name == "nsm.dll":
                unused.discard(f"{row[1]}/{name}")
                source, spec = core, None
            if row[1] == SERVICE:
                if not service:
                    sys.exit("the installer ships the service but no service was compiled")
                source, spec = service, None
            if spec:
                unused.discard(f"{row[1]}/{name}")
                (patched / row[0]).write_bytes(patch(source, spec, patches["resources"], version))
                source = patched / row[0]
            stamp(source, target, version)
            row[3] = str(target.stat().st_size)
        if unused:
            sys.exit(f"installer/patches.json names files the installer does not ship: {sorted(unused)}")

        out = work / "tables"
        out.mkdir()
        for name, table in tables.items():
            for row in table.rows:
                for i, field in enumerate(row):
                    for key, value in values.items():
                        field = field.replace(key, value)
                    if re.search(r"@[A-Z]+@", field):
                        sys.exit(f"{name}.idt still holds a placeholder")
                    row[i] = field
            table.save(out / f"{name}.idt")
        for folder in TABLES.iterdir():
            if folder.is_dir():
                shutil.copytree(folder, out / folder.name)

        cabinet = tables["Media"].rows[0][3].lstrip("#")
        order = [row[0] for row in sorted(tables["File"].rows, key=lambda r: int(r[7]))]
        run("gcab", "-c", "-z", "-n", str(work / cabinet), *order, cwd=cab)

        DIST.mkdir(exist_ok=True)
        msi = DIST / ("netspeedmonitor_%s_x64_setup.msi" % version.replace(".", "_"))
        if msi.exists():
            msi.unlink()
        imports = []
        for name in tables:
            if name != "_SummaryInformation":
                imports += ["-i", f"{name}.idt"]
        run("msibuild", str(msi), *imports, cwd=out)
        run("msibuild", str(msi), "-a", cabinet, str(work / cabinet), cwd=out)
        run("msibuild", str(msi), "-i", "_SummaryInformation.idt", cwd=out)
        return msi
    finally:
        shutil.rmtree(work, ignore_errors=True)


def export(msi, table):
    return Table(run("msiinfo", "export", str(msi), table).decode("cp1252"), table)


def verify(msi, version, compiled=False):
    numbers = file_version(version)
    text = ", ".join(str(n) for n in numbers)
    problems = []
    patches = load_patches()
    properties = {row[0]: row[1] for row in export(msi, "Property").rows}
    if properties.get("ProductVersion") != version:
        problems.append(f"ProductVersion is {properties.get('ProductVersion')}")
    if version not in properties.get("ProductName", ""):
        problems.append(f"ProductName is {properties.get('ProductName')}")
    work = Path(tempfile.mkdtemp(prefix="nsm-verify-"))
    try:
        cabinet = export(msi, "Media").rows[0][3].lstrip("#")
        (work / cabinet).write_bytes(run("msiinfo", "extract", str(msi), cabinet))
        files = work / "files"
        files.mkdir()
        run("gcab", "-x", "-C", str(files), str(work / cabinet))
        rows = export(msi, "File").rows
        if not rows:
            problems.append("the installer lists no files")
        for row in rows:
            path = files / row[0]
            if not path.is_file():
                problems.append(f"{row[0]} is missing from {cabinet}")
                continue
            if row[3] != str(path.stat().st_size) or row[4] != ".".join(str(n) for n in numbers):
                problems.append(f"{row[0]} is listed with size {row[3]} and version {row[4]}")
            stamped, strings, checksum_ok = read_stamp(path)
            if stamped != numbers:
                problems.append(f"{row[0]} carries file version {stamped}")
            for key in ("FileVersion", "ProductVersion"):
                if strings.get(key) != text:
                    problems.append(f"{row[0]} carries {key} '{strings.get(key)}'")
            if not checksum_ok:
                problems.append(f"{row[0]} has a wrong PE checksum")
            data = path.read_bytes()
            if PAYPAL.search(data):
                problems.append(f"{row[0]} still carries a PayPal link")
            if EMAIL.search(data) or EMAIL_WIDE.search(data):
                problems.append(f"{row[0]} still carries an e-mail address")
            spec = patches["files"].get(f"{row[1]}/{row[2].split('|')[-1]}")
            if compiled and row[1] == CORE and row[2].split("|")[-1] == "nsm.dll":
                spec = None
            if spec and "version_text" in spec:
                shown = (version + spec["version_text"][spec["version_text"].index(" "):]).encode("utf-16-le")
                if shown not in data:
                    problems.append(f"{row[0]} does not show version {version} in its Info window")
            if spec and filled_switch_cases(data, spec["fill"]):
                problems.append(f"{row[0]} has switch cases that jump into code its patch filled with int3")
            if spec and spec.get("resources"):
                pe = pefile.PE(str(path))
                dialogs = [{name for name, _ in names} for kind, names in resource_tree(pe) if kind == RT_DIALOG]
                pe.close()
                for kind, name in patches["resources"]["remove"]:
                    if kind == RT_DIALOG and any(name in found for found in dialogs):
                        problems.append(f"{row[0]} still carries dialog {name}")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if problems:
        sys.exit(f"Built installer disagrees with VERSION {version}:\n" + "\n".join(problems))


def main():
    version = read_version()
    DIST.mkdir(exist_ok=True)
    core = DIST / "nsm.dll"
    compile_core(version, core)
    service = DIST / "nsmsvc.exe"
    compile_service(version, service)
    msi = build(version, core, service)
    verify(msi, version, compiled=True)
    print(msi.relative_to(ROOT).as_posix())


if __name__ == "__main__":
    main()
