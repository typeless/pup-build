# Installation

## Quick Install

```bash
curl -fsSL https://raw.githubusercontent.com/typeless/pup-build/main/install.sh | sh
```

Options:
- `PUP_VERSION=vX.Y.Z` — install a specific version
- `PUP_INSTALL_DIR=/usr/local/bin` — install to a custom directory (default: `~/.local/bin`)

## Requirements

- C++20 compiler: GCC 11+ or Clang 14+

## Building from Source

```bash
git clone <repository-url>
cd pup-build
make
sudo install build/pup /usr/local/bin/
```

`make` is self-hosting: it invokes an existing pup (the Makefile calls
`$(PUP)`, which defaults to `$(PREFIX)/bin/pup` with `PREFIX ?= $(HOME)`, i.e.
`~/bin/pup`). On a fresh system without pup, run `./bootstrap-linux.sh` (or
`./bootstrap-macos.sh`) first to produce the initial binary, or point the Makefile
at an existing one with `make PUP=/path/to/pup`.

> **Note:** the quick-install `install.sh` installs to `~/.local/bin` by default,
> whereas the Makefile looks for pup under `~/bin`. If you installed via the
> script, pass `make PREFIX=~/.local` (or copy the binary to `~/bin`) so the
> self-hosting build can find it.

## Bootstrapping

Pup is self-hosting (it builds itself with its own Tupfiles). Bootstrap scripts are provided for initial installation on a system without `pup`:

```bash
./bootstrap-linux.sh    # Linux
./bootstrap-macos.sh    # macOS
```

Windows binaries are cross-compiled from Linux (clang-cl + xwin) by the release workflow — download a prebuilt `pup-windows-x86_64.exe` from the Releases page.

### Regenerating Bootstrap Scripts

`pup show script` emits the compile commands recorded in an already-configured
build directory. Both scripts come from a single Linux host — the macOS script
needs the macOS *config*, not a macOS machine — so regenerate them together:

```bash
make bootstrap
```

Commit the result with the `Tupfile`, `Tuprules.tup`, or `configs/` change that
caused it. CI regenerates and fails on any diff, so a stale script blocks the PR
rather than landing on someone else's.
