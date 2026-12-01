#!/usr/bin/env python3
"""Создаёт симлинки под то написание путей, которое запрашивает игра.

Игра (Windows) нечувствительна к регистру: просит Bazar\\Terrain\\Surface,
а в архивах каталог называется surface. На Linux такой путь не находится,
поэтому создаём ссылки из case-links.txt. Отсутствующие цели пропускаются —
скрипт безопасно запускать повторно.
"""
import argparse
import os


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True)
    ap.add_argument("--links", required=True)
    args = ap.parse_args()

    game = os.path.abspath(args.game)
    created = skipped = 0
    with open(args.links, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or "->" not in line:
                continue
            link, target = (x.strip() for x in line.split("->", 1))
            link_path = os.path.join(game, link)
            # Цель в case-links.txt задана относительно каталога самой ссылки.
            target_path = os.path.normpath(os.path.join(os.path.dirname(link_path), target))
            if not os.path.lexists(target_path):
                skipped += 1
                continue
            if os.path.lexists(link_path):
                skipped += 1
                continue
            os.makedirs(os.path.dirname(link_path), exist_ok=True)
            os.symlink(target, link_path)
            created += 1
    print(f"  симлинков создано: {created}, пропущено: {skipped}")


if __name__ == "__main__":
    main()
