# Dianagon

Dianagon is a small symbol-based language interpreter. Its current interpreter is implemented in C in `src/main.c`.

## Numeric source format

Writing repeated counter instructions by hand is tedious. The host-side translator in `scripts/numeric_to_dianagon.py` accepts one numeric call per line and emits ordinary Dianagon source. It requires Python 3.10 or newer.

Example input:

```text
# Linux syscall number, followed by its arguments
62 1 0
```

On x86-64 Linux, syscall number `62` is `kill`; signal number zero does not send a signal and is used for a process-existence/permission check. Syscall numbers are platform- and architecture-dependent.

Translate from stdin to stdout:

```sh
python3 scripts/numeric_to_dianagon.py < program.num > program.dianagon
```

Or use files:

```sh
python3 scripts/numeric_to_dianagon.py program.num -o program.dianagon
```

Run the generated source with the existing interpreter:

```sh
./dianagon program.dianagon
```

### First runnable numeric program

The repository now includes `examples/getpid.num`, a complete numeric-source program for x86-64 Linux:

```text
39
```

Syscall 39 is `getpid` on x86-64 Linux. The interpreter prints the syscall's numeric return value, so this program prints its own process ID. Its translated Dianagon source is checked in as `examples/getpid.dianagon`.

Run it from the repository root:

```sh
python3 scripts/numeric_to_dianagon.py examples/getpid.num -o /tmp/getpid.dianagon
diff -u examples/getpid.dianagon /tmp/getpid.dianagon
cc -O2 src/main.c -o /tmp/dianagon
/tmp/dianagon examples/getpid.dianagon
```

The last command prints the process ID of that interpreter process.

### Format and validation

- Each non-empty line is one call: `CALL_NUMBER [ARGUMENT ...]`.
- Decimal signed integers are accepted, within the host C `long` range.
- Blank lines and text after `#` are ignored.
- The first value is the syscall number or builtin number; up to six following values are accepted.
- Builtins `-1`, `-2`, and `-3` take no arguments. Builtins `-4` and `-5` require one jump-target argument. Other negative call numbers are rejected.
- Invalid tokens, out-of-range integers, excess arguments, and invalid builtin arity are reported with a line number.
- The translator emits only existing Dianagon instructions (`.`, `,`, `!`, and `;`). It does not change the C interpreter.
- Each integer is represented by repeated increments or decrements of the syscall counter. To prevent accidentally producing enormous output, the default limit is 1,000,000 repeated operations per integer. Change it with `--max-repeat`.

Builtin jump targets remain byte offsets into the generated Dianagon source, not source line numbers. The translator does not rewrite labels or calculate jump targets.

Run the translator tests with:

```sh
python3 -m unittest discover -s tests -v
```

The current numeric-call format represents syscall/builtin call values. It does not yet provide syntax for switching to and initializing the two user counters, so it cannot yet express every program that can be written directly in Dianagon (for example, a program that prepares operands for the arithmetic builtins).

## Self-hosting status

This translator is a **host-side Python source translator**, not a self-hosted Dianagon program.

The current Dianagon interpreter can invoke Linux syscalls, but it has no instruction that dereferences an arbitrary address or inspects bytes read into a memory buffer. For example, `read` can place bytes at a supplied user-space address, and `mmap` can return an address, but the current language cannot load a byte from that address into a counter or branch on that byte. A syscall return value alone is not the contents of the buffer.

Consequently, the current instruction set cannot yet parse its own numeric source input and implement this translator in Dianagon. This repository change does not claim self-hosting or prove Turing completeness. A genuine self-hosting implementation needs a way to inspect input bytes and use the inspected values in Dianagon control flow, while preserving the decision not to add interpreter-specific memory instructions.
