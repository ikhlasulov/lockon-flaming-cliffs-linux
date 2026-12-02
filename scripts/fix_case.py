#!/usr/bin/env python3
"""Удаляет старые симлинки регистра из установки игры.

Раньше игра просила Bazar\\Terrain\\Surface, а в архивах каталог называется
surface; на Linux это разные пути, поэтому создавались симлинки. Сейчас
регистр обрабатывает Wine + LD_PRELOAD-кэш fs_cache, поэтому ссылки больше
не нужны. Скрипт удаляет только симлинки из case-links.txt и никогда не
трогает обычные файлы/каталоги. Для отладки можно вернуть создание:
--create.
"""
import argparse
import os


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True)
    ap.add_argument("--links", required=True)
    ap.add_argument("--create", action="store_true",
                    help="создать ссылки заново (устаревший режим)")
    args = ap.parse_args()

    game = os.path.abspath(args.game)
    created = removed = skipped = 0
    with open(args.links, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or "->" not in line:
                continue
            link, target = (x.strip() for x in line.split("->", 1))
            link_path = os.path.join(game, link)

            if args.create:
                target_path = os.path.normpath(
                    os.path.join(os.path.dirname(link_path), target))
                if not os.path.lexists(target_path) or os.path.lexists(link_path):
                    skipped += 1
                    continue
                os.makedirs(os.path.dirname(link_path), exist_ok=True)
                os.symlink(target, link_path)
                created += 1
            else:
                if os.path.islink(link_path):
                    os.unlink(link_path)
                    removed += 1
                else:
                    skipped += 1

    if args.create:
        print(f"  симлинков создано: {created}, пропущено: {skipped}")
    else:
        print(f"  старых симлинков удалено: {removed}, пропущено: {skipped}")


if __name__ == "__main__":
    main()
