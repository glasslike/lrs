# Changelog

All notable changes to `lrs` are documented in this file.

## [Unreleased]

## [0.2.0] - 2026-12-21

- Append an echo tag to the optional `scanthis` file when a sync changes that echo's lastread, so GoldED's selective scan reloads the cursor.
- Add support for GoldED Fido `*.MSG` areas (`msguser` config key and `lastread` word synchronization compatible with GoldED, HPT, and FTS-0001).
- Pick up Squish and JAM bases stored one level inside subdirectories of `echodir` without treating container directories as echoes.
- Update `lrs.conf.example` and manuals (`README.md`, `README_RU.md`).

## [0.1.5] - 2026-12-12

- First stable release from `master`, consolidating all changes from `0.1.1-dev` through `0.1.5-dev`.

## [0.1.5-dev] - 2026-12-08

- Distinguish missing lastread files (`.sql`, `.jlr`) from I/O read failures.
- Reject non-regular lastread paths portably across platforms.

## [0.1.4-dev] - 2026-12-07

- Add `debuglog` configuration option to trace base lookups, file opens, and lastread reads/writes.
- Write debug lines only to the `log` file so `sync` and `show` stderr output stays readable.
- Log each accepted inbound snapshot before applying it.
- Document when base filenames must match echo tags for automatic setup.

## [0.1.3-dev] - 2026-12-05

- Remember a client's position request (`request: 1`) until the node can name a cursor instead of dropping it with the inbound snapshot.

## [0.1.2-dev] - 2026-11-27

- Drop separate version flags and print the build ident from `--help`.
- Smoke-test binary builds with `--help`.

## [0.1.1-dev] - 2026-11-15

- Initial public builds of `lrs` with Squish and JAM lastread synchronization (`lrp` v2).
- Forget a reinstalled client's generation counter when its newest snapshot asks for the cursor again (`request: 1`).
- Add automated binary builds for Windows (`win32`/`win64`, XP-compatible msvcrt), Debian 12 and 13 (`amd64`/`arm64`), and NetBSD 11 (`amd64`).
- Expose `flock` (`_NETBSD_SOURCE`) when building on NetBSD.

[Unreleased]: https://github.com/glasslike/lrs/compare/v0.2.0...dev
[0.2.0]: https://github.com/glasslike/lrs/compare/v0.1.5...v0.2.0
[0.1.5]: https://github.com/glasslike/lrs/compare/v0.1.5-dev...v0.1.5
[0.1.5-dev]: https://github.com/glasslike/lrs/compare/v0.1.4-dev...v0.1.5-dev
[0.1.4-dev]: https://github.com/glasslike/lrs/compare/v0.1.3-dev...v0.1.4-dev
[0.1.3-dev]: https://github.com/glasslike/lrs/compare/v0.1.2-dev...v0.1.3-dev
[0.1.2-dev]: https://github.com/glasslike/lrs/compare/v0.1.1-dev...v0.1.2-dev
[0.1.1-dev]: https://github.com/glasslike/lrs/releases/tag/v0.1.1-dev
