# Game files

This project does not contain Lock On: Горячие скалы, its patches, No-CD
executables, Wine, DXVK or Microsoft redistributable components.

## What the installer expects

`install.sh --game PATH` expects a directory that is already prepared:

```text
LockOn/
├── LOCKON.EXE
├── Bazar/
│   ├── Shapes/
│   ├── Terrain/
│   └── World/
├── Config/
│   └── Graphics.cfg
├── MSXML.DLL
├── MOM.dll
├── 1.12_readme.rtf      # official 1.12b patch marker
└── ...
```

The exact file list depends on the edition. The installer only requires:

- `LOCKON.EXE` (case-insensitive);
- a `Bazar/` directory;
- `Config/Graphics.cfg` (the lowercase variant is accepted too).

If the official 1.12b patch marker is missing, the installer continues but
prints a warning. The project has been tested with the official 1.12b patch.

## How to prepare the directory

1. Install Lock On: Горячие скалы 1.1 (1C) in Windows or in a temporary Wine
   prefix.
2. Apply the official 1.12b patch.
3. Copy a No-CD that matches 1.12b over the installed files.
4. Point `install.sh --game` at the resulting directory.

The installer does not do these steps. Keeping the Windows installation and
the Linux compatibility layer separate makes both easier to verify and lets
you update or replace the game directory without reinstalling Wine.

A No-CD is required because the original disc check does not work under Wine.
Use a No-CD that matches the installed patch version. There is no reliable
marker for it, so the installer cannot verify it; if the game asks for a disc
at startup, the No-CD is missing or does not match the patch.

## Tested configuration

- Lock On: Горячие скалы 1.1, Russian 2-CD release (1C, 2005);
- official patch 1.12b;
- a working 1.12b No-CD.

Other editions are not covered by the project. The Linux fixes themselves are
not edition-specific, but the validation and the tested file layout target the
1C release above.

## Legal note

The game is out of print. Original disc images are preserved by community
archives; this repository does not host, link to or distribute them. The
maintainers treat preservation of out-of-print software as legitimate, but
users are responsible for complying with the laws of their jurisdiction.

Lock On: Flaming Cliffs, its patches and No-CD fixes remain the property of
their respective authors. This project only provides scripts and
documentation for running an existing installation on Linux.
