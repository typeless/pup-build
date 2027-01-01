---
name: project-setup
description: Setting up pup projects. Use when installing pup, initializing a project, configuring variant builds, choosing build modes, running pup in CI, running diagnostics, or using pup commands.
---

# Project Setup

Guide for initializing and configuring pup projects. For the full manual, see
<https://github.com/typeless/pup-build/blob/main/docs/reference.md>.

## Installing pup

pup ships prebuilt binaries. Install the latest release with one command:

```bash
curl -fsSL https://raw.githubusercontent.com/typeless/pup-build/main/install.sh | sh
```

This downloads a prebuilt binary to `~/.local/bin` (plus a `putup` alias). It needs
`curl` or `wget` — no compiler. Overrides:

- `PUP_VERSION=vX.Y.Z` — pin a specific release instead of the latest (also
  skips the GitHub API lookup). Pick a tag from the
  [releases page](https://github.com/typeless/pup-build/releases).
- `PUP_INSTALL_DIR=/usr/local/bin` — install elsewhere (default `~/.local/bin`).

Prebuilt binaries are published for **Linux x86_64**, **macOS arm64**, and
**Windows x86_64**. On any other platform (e.g. Linux arm64, Intel macOS) the
script stops — build from source instead (needs a C++20 compiler: GCC 11+ or
Clang 14+). See [INSTALL.md](https://github.com/typeless/pup-build/blob/main/INSTALL.md).

### Using pup in CI

Building a pup project in CI is plain shell — install the binary, put it on
`PATH`, then configure and build. These steps drop into any CI system (a GitHub
Actions `run:` block, a GitLab `script:` step, CircleCI, Jenkins, a Makefile
target, …):

```sh
# 1. Install pup (prebuilt binary; needs curl or wget, no compiler).
#    Pin PUP_VERSION to a release tag so CI is reproducible (also skips the
#    GitHub API lookup). Tags: https://github.com/typeless/pup-build/releases
export PUP_VERSION=vX.Y.Z
curl -fsSL https://raw.githubusercontent.com/typeless/pup-build/main/install.sh | sh

# 2. Put it on PATH (install.sh installs to ~/.local/bin by default).
export PATH="$HOME/.local/bin:$PATH"

# 3. Build the project from its root (where Tupfile.ini lives).
pup --version      # sanity check
pup configure      # create tup.config (config step; once per checkout)
pup                # build
```

- **Variant / out-of-tree builds:** use `pup configure -B build && pup -B build`
  (see Build Modes).
- **No prebuilt binary** for the runner (e.g. Linux arm64): install a C++20
  compiler and build from source per INSTALL.md, or vendor a binary you built.
- **Offline / locked-down runners:** cache `~/.local/bin` between runs, or commit a
  pinned binary, to avoid fetching from GitHub on every build.

## 1. Quick Start

```bash
mkdir hello && cd hello
touch Tupfile.ini
echo ': main.c |> gcc %f -o %o |> hello' > Tupfile
echo 'int main() { return 0; }' > main.c

pup configure          # creates tup.config
pup                    # build
./hello                  # run
```

Project files:

| File | Purpose |
|------|---------|
| `Tupfile.ini` | Marks project root (can be empty). Without one, pup takes the topmost directory holding a `Tupfile` as the root. A subdirectory with its own `Tupfile.ini` is a separate project — pruned from this build unless a rule references a group/file under it |
| `Tupfile` | Build rules |
| `tup.config` | Config variables (created by `pup configure`) |

## 2. Commands

| Command | What it does |
|---------|-------------|
| `pup` | Build (default command) |
| `pup parse` | Parse and validate Tupfiles without building |
| `pup clean` | Remove generated output files |
| `pup distclean` | Full reset: remove outputs, `.pup/`, and `tup.config` |
| `pup configure` | Run config-generating rules; create `tup.config` |
| `pup show <fmt>` | Show build info (`script`, `compdb`, `graph`, `var`, `instructions`) |

**Key flags:**

| Flag | Effect |
|------|--------|
| `-j N` | Parallel jobs (default: CPU count) |
| `-k` | Continue after failures |
| `-n` | Dry run (print commands, don't execute) |
| `-v` | Verbose output |
| `-q` | Name only the commands that fail or write output |
| `--rerun` | Re-execute commands even if up to date (scoped by targets) |
| `--no-stat-cache` | Hash every file's contents; skip the size+mtime fast path |
| `-A` | Build everything (ignore CWD scoping) |
| `-a` | Include upstream deps in scoped builds |
| `-D VAR=val` | Override a CONFIG_ variable |
| `-B DIR` | Build directory (can repeat for multiple variants) |
| `-S DIR` | Source directory |
| `-C DIR` | Config directory (where Tupfiles live) |
| `-c FILE` | Install FILE as root tup.config (configure only) |
| `--stat` | Print build statistics |

## 3. Build Modes

### In-Tree (simplest)

Outputs sit alongside sources. Good for small projects:

```bash
pup configure && pup
```

### Variant Build (`-B`)

Separate output directory. Multiple variants can coexist:

```bash
pup configure -B build-debug
pup configure -B build-release
pup build-debug build-release    # build both in parallel
```

Result:
```
project/
  Tupfile.ini
  Tupfile
  main.c
  build-debug/                     # variant directory
    tup.config
    main.o
    .pup/
```

### Three-Tree Build (`-C/-S/-B`)

Source, Tupfiles, and output in three separate trees. Build third-party code
without modifying it:

```bash
pup -S vendor/busybox -C config -B build
```

| Tree | Flag | Contains |
|------|------|----------|
| Source | `-S` | Upstream source (read-only) |
| Config | `-C` | Your Tupfiles and Tuprules.tup |
| Output | `-B` | Build outputs and `.pup/` |

## 4. Variant Builds in Depth

**Create with a pre-made config:**

```bash
pup configure -B build-arm --config configs/arm-cross.config
```

**Selection is always explicit:** pup never adopts a build directory by
scanning. Without `-B` or a variant target, only unambiguous context counts —
running from inside a build directory (any depth) selects it, and a
`tup.config` at the source root means an in-tree build. If variant
directories exist but none was selected, pup errors and lists them:

```bash
pup                              # error: no build directory specified;
                                   # found: build-debug, build-release
cd build-debug && pup            # builds this variant
```

**Select by path or glob:**

```bash
pup build-debug                  # single variant
pup build-*                      # glob -- all matching variants
pup build-debug build-release    # explicit list
pup -B build-debug -B build-release   # explicit -B flags
```

**Clean a variant:**

```bash
pup clean build-debug            # remove outputs only
pup distclean build-debug        # remove entire variant directory
```

**Adopting an existing tup project:** pup builds unmodified tup projects.
The `tup variant` workflow maps directly:

```bash
# tup
tup variant configs/board.config && tup

# pup equivalent
pup configure --config configs/board.config -B build-board
pup -B build-board
```

- Kconfig-generated configs work verbatim as tup.config (`# CONFIG_X is not
  set` lines are comments).
- `configure` printing `No config-generating rules found.` is informational --
  it just means the project has no two-stage config rules.
- Start with `pup parse -B build-board` to validate all Tupfiles before the
  first build.
- The variant directory name is embedded in outputs by `-g` (debug info paths)
  and by tools that print `%f` (e.g. `objdump`), so keep the name stable if
  you compare build trees byte-for-byte.

## 5. Scoped Builds

Run from a subdirectory to build only that subtree:

```bash
cd project/lib && pup            # builds only lib/ outputs
pup lib app                      # explicit: build lib/ and app/ only
pup -A                           # full project, ignore CWD scope
```

Combine scopes with variants:

```bash
pup build-debug/src/lib          # variant + directory scope
pup build-*/src/lib              # all variants, scoped to lib/
```

Include upstream dependencies with `-a`:

```bash
pup lib                          # fast: only check files in lib/
pup -a lib                       # also check lib/'s upstream deps
```

Exclude directories with `-x` (gitignore-style pattern, repeatable):

```bash
pup -x tests/                    # build all, skip every tests/ dir
pup src -x 'src/tests/'          # composes with scoping
```

Exclusion is per-invocation and schedule-level: excluded directories keep
their index state, so toggling `-x` never causes spurious rebuilds; their
changes are deferred until a build without `-x`.

## 6. Configuration

### tup.config Format

```ini
CONFIG_CC=clang
CONFIG_CFLAGS=-Wall -O2
CONFIG_DEBUG=y
```

Names must start with `CONFIG_`. Access in Tupfiles with `@(NAME)`:

```tup
# resolves to "clang"
CC = @(CC)
```

There is no default syntax for `@(NAME)`. Supply a default with `ifeq`:

```tup
DEBUG = @(DEBUG)
ifeq ($(DEBUG),)
DEBUG = n
endif
```

### CLI Overrides (`-D`)

Highest precedence, overrides tup.config values:

```bash
pup -D CC=clang -D DEBUG=n
pup -DDEBUG                      # shorthand for -D DEBUG=y
```

### Scoped Config

Subdirectories can have their own `tup.config`. Parent values override
child values on collision (integrator wins):

```
build/tup.config           # CONFIG_CC=clang  (highest precedence)
build/gmp/tup.config       # CONFIG_CC=gcc    (overridden by parent)
```

Ship component defaults with a copy rule in the Tupfile:

```tup
: defaults.config |> cp %f %o |> tup.config
```

**Precedence:** `-D` overrides > root tup.config > intermediate > leaf configs.

## 7. Diagnostics

```bash
pup --stat                              # build statistics
pup show compdb > compile_commands.json # compilation database (for clangd)
pup show graph --summary                # text dependency overview
pup show graph | dot -Tpng -o deps.png  # graphviz visualization
pup show graph --all-deps               # include implicit header deps
pup show var CC                         # variable assignment history
pup show var --json                     # machine-readable variable dump
pup parse --check=error                 # check composability conventions (alias: --strict)
pup show instructions                   # command deduplication analysis
pup show index --summary                # on-disk index counts (forensic)
pup show index PATTERN                  # per-command implicit/sticky deps
```

Plain `parse` reports whether component `Tuprules.tup` files use `?=` for
anchor variables (`S`, `B`) and toolchain variables (`CC`, `CXX`, `AR`);
`--check=error` (alias `--strict`) makes those violations fail the exit code.

## 8. Troubleshooting

| Error | Cause | Fix |
|-------|-------|-----|
| `Not in a pup/tup project (no Tupfile.ini found)` | No `Tupfile.ini` or `Tupfile` in the current directory or above | Create `Tupfile.ini` at project root |
| `No tup.config found` | Skipped configure step | Run `pup configure` |
| Build outputs in wrong directory | In-tree when variant intended | Use `-B build` |
| Stale outputs after rule change | Normal behavior | pup auto-cleans; `pup clean` for full reset |
| `no build directory specified; found: ...` | Variant directories exist but none was selected | Pass `-B <dir>`, a path target, or a glob like `build-*` |

**Standard workflow:**

```bash
pup configure -B build       # 1. generate tup.config
pup -B build                 # 2. build
```

**Multi-variant workflow:**

```bash
pup configure -B build-debug --config configs/debug.config
pup configure -B build-release --config configs/release.config
pup build-*                  # builds both
```

For the full reference, see <https://github.com/typeless/pup-build/blob/main/docs/reference.md>.
