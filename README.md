# Archivar

An archive manager for Sailfish OS (`harbour-archivar`).

- Browse archives and preview images (PNG, JPG, GIF, WebP, BMP, TIFF, SVG, ICO) and text files (with a hex view for binary files).
- Extract everything, a folder or single files.
- Change archives (add, delete, rename, new folder) and create new ones: ZIP (optionally with an AES-256 password), 7z, tar, tar.gz, tar.xz, tar.bz2, tar.zst.
- Read only: RAR, ISO, cpio, single compressed files (.gz, .xz …) and encrypted archives.
- Copy, move and delete files on the phone; an optional root mode (asks for the root password each time, never stores it) for system folders.

Safety first: a changed archive is written to a temporary file, read back completely and only then put in place of the original. Extraction never overwrites unless asked, and refuses paths that leave the target folder.

The user interface is in German and English (English for every system language other than German). The app runs unsandboxed so it can open archives anywhere (home, memory card, network mounts).

## Build

Sailfish SDK, target `SailfishOS-5.1.0.11-aarch64`:

```
sfdk build
```

Needs `libarchive` and `libarchive-devel` from the Jolla repositories. `tests/` holds a console test of the archive functions that runs on the phone.

## License

MIT (see `LICENSE`). Uses [libarchive](https://libarchive.org) (BSD-2-Clause), the system library of Sailfish OS.
