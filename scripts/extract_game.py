#!/usr/bin/env python3
"""Распаковка Lock On: Горячие скалы 1.1 (1C) без установщика.

lo1/lo2/lo3.dat — обычные ZIP-архивы. Порядок: CD1 (lo1, lo2) -> CD2 (lo3)
-> патч 1.12b -> No-CD. Каталоги/файлы сливаются без учёта регистра
(как на Windows), имена в архивах декодируются из CP1251.
"""
import argparse
import fnmatch
import os
import shutil
import sys
import zipfile


def decode_name(info):
    name = info.filename
    if info.flag_bits & 0x800:
        return name
    try:
        raw = name.encode("cp437")
    except UnicodeEncodeError:
        return name
    if any(b > 127 for b in raw):
        try:
            return raw.decode("cp1251")
        except UnicodeDecodeError:
            return name
    return name


class Tree:
    def __init__(self, root):
        self.root = root
        self.cache = {}

    def ls(self, path):
        if path not in self.cache:
            try:
                self.cache[path] = os.listdir(path)
            except FileNotFoundError:
                self.cache[path] = []
        return self.cache[path]

    def invalidate(self, path=None):
        if path is None:
            self.cache.clear()
        else:
            self.cache.pop(path, None)

    def resolve(self, parts, create=False):
        cur = self.root
        out = []
        for part in parts:
            if part in ("", "."):
                continue
            match = next((e for e in self.ls(cur) if e.casefold() == part.casefold()), None)
            if match is None:
                match = part
                if create:
                    os.makedirs(os.path.join(cur, match), exist_ok=True)
                    self.invalidate(cur)
                    self.invalidate(os.path.join(cur, match))
            out.append(match)
            cur = os.path.join(cur, match)
        return out

    def write_entry(self, zf, info, name):
        parts = name.split("/")
        if name.endswith("/") or info.is_dir():
            self.resolve(parts, create=True)
            return
        dirs = self.resolve(parts[:-1], create=True)
        parent = os.path.join(self.root, *dirs) if dirs else self.root
        fname = parts[-1]
        target = next((e for e in self.ls(parent) if e.casefold() == fname.casefold()), fname)
        path = os.path.join(parent, target)
        with zf.open(info) as src, open(path, "wb") as dst:
            shutil.copyfileobj(src, dst, 1024 * 1024)
        self.invalidate(parent)


def find_file(src, wanted):
    wanted = {w.casefold() for w in wanted}
    for root, _dirs, files in os.walk(src):
        for f in files:
            if f.casefold() in wanted:
                yield os.path.join(root, f)


def find_patch(src):
    """Патч 1.12b — exe с ZIP-хвостом, внутри 1.12_readme.rtf."""
    for root, _dirs, files in os.walk(src):
        for f in files:
            if not f.lower().endswith(".exe"):
                continue
            p = os.path.join(root, f)
            try:
                z = zipfile.ZipFile(p)
            except (zipfile.BadZipFile, OSError):
                continue
            names = {i.filename.casefold() for i in z.infolist()}
            if "1.12_readme.rtf" in names or ("lockon.exe" in names and "afmbase.dll" in names):
                return p
    return None


def find_nocd(src):
    """Каталог No-CD: содержит LOCKON.EXE и WORLD.DLL."""
    for root, _dirs, files in os.walk(src):
        low = {f.casefold() for f in files}
        if "lockon.exe" in low and "world.dll" in low:
            return root
    return None


def apply_obsolete_bat(game_dir, tree):
    bat = None
    for name in tree.ls(game_dir):
        if name.casefold() == "deleteobsoletefiles.bat":
            bat = os.path.join(game_dir, name)
            break
    if not bat:
        return 0
    text = open(bat, "rb").read().decode("cp1251", "replace")
    removed = 0
    for line in text.splitlines():
        line = line.strip()
        low = line.lower()
        if low.startswith("del "):
            path = line.split()[-1]
            if "*" in path:
                d, pat = path.replace("\\", "/").rsplit("/", 1)
                dirs = tree.resolve(d.split("/"))
                base = os.path.join(game_dir, *dirs) if dirs else game_dir
                for root, _dirs, files in os.walk(base):
                    for f in files:
                        if fnmatch.fnmatch(f.casefold(), pat.casefold()):
                            os.remove(os.path.join(root, f))
                            removed += 1
            else:
                dirs = tree.resolve(path.replace("\\", "/").split("/")[:-1])
                parent = os.path.join(game_dir, *dirs) if dirs else game_dir
                target = next((e for e in tree.ls(parent) if e.casefold() == path.replace("\\", "/").split("/")[-1].casefold()), None)
                if target:
                    os.remove(os.path.join(parent, target))
                    removed += 1
        elif low.startswith("rd "):
            dirs = tree.resolve(line.split()[-1].replace("\\", "/").split("/"))
            p = os.path.join(game_dir, *dirs) if dirs else None
            if p and os.path.isdir(p):
                shutil.rmtree(p)
                removed += 1
    tree.invalidate()
    return removed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    ap.add_argument("--dst", required=True)
    args = ap.parse_args()

    src, dst = os.path.abspath(args.src), os.path.abspath(args.dst)
    os.makedirs(dst, exist_ok=True)

    dat = {}
    for p in find_file(src, ["lo1.dat", "lo2.dat", "lo3.dat"]):
        dat[os.path.basename(p).casefold()] = p
    missing = {"lo1.dat", "lo2.dat", "lo3.dat"} - set(dat)
    if missing:
        sys.exit(f"Не найдены файлы: {', '.join(sorted(missing))} (--src={src})")

    patch = find_patch(src)
    nocd = find_nocd(src)
    if not patch:
        sys.exit("Не найден патч 1.12b (exe с 1.12_readme.rtf внутри)")
    if not nocd:
        sys.exit("Не найден каталог No-CD (LOCKON.EXE + WORLD.DLL)")

    tree = Tree(dst)
    total = 0
    for path in (dat["lo1.dat"], dat["lo2.dat"], dat["lo3.dat"], patch):
        print(f"  + {os.path.basename(path)}")
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                entry = decode_name(info).replace("\\", "/")
                if entry.startswith("/") or ".." in entry.split("/"):
                    continue
                tree.write_entry(z, info, entry)
                total += info.file_size

    removed = apply_obsolete_bat(dst, tree)
    print(f"  удалено устаревших файлов 1.1: {removed}")

    print(f"  + No-CD ({os.path.basename(nocd)})")
    for root, _dirs, files in os.walk(nocd):
        rel = os.path.relpath(root, nocd)
        parts = [] if rel == "." else rel.split(os.sep)
        tree.resolve(parts, create=True)
        for f in files:
            dirs = tree.resolve(parts, create=True)
            parent = os.path.join(dst, *dirs)
            target = next((e for e in tree.ls(parent) if e.casefold() == f.casefold()), f)
            shutil.copy2(os.path.join(root, f), os.path.join(parent, target))

    print(f"  распаковано: {total / 1048576:.1f} МиБ")


if __name__ == "__main__":
    main()
