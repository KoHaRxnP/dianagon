#!/usr/bin/env python3
"""Translate one-call-per-line numeric Dianagon source into symbol code.

Each non-empty, non-comment line has this form:
    CALL_NUMBER [ARGUMENT ...]

The generated program uses only the existing Dianagon instructions:
    . , ! ;

Numbers are encoded by repeated increments/decrements of the syscall counter.
This is intentionally simple and can produce large output for large literals.
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
from pathlib import Path
from typing import Iterable, TextIO

MAX_VALUES = 7  # syscall/builtin number + at most six arguments
MAX_ARGUMENTS = MAX_VALUES - 1
LONG_BITS = struct.calcsize("l") * 8
LONG_MIN = -(1 << (LONG_BITS - 1))
LONG_MAX = (1 << (LONG_BITS - 1)) - 1
INTEGER_RE = re.compile(r"[+-]?[0-9]+\Z")
DEFAULT_MAX_REPEAT = 1_000_000


class SourceError(ValueError):
    """An invalid numeric source line."""


def parse_integer(token: str, *, line_number: int) -> int:
    if not INTEGER_RE.fullmatch(token):
        raise SourceError(
            f"line {line_number}: invalid integer {token!r}; use decimal digits"
        )

    value = int(token, 10)
    if value < LONG_MIN or value > LONG_MAX:
        raise SourceError(
            f"line {line_number}: {token!r} is outside C long range "
            f"({LONG_MIN}..{LONG_MAX})"
        )
    return value


def parse_source(lines: Iterable[str]) -> list[tuple[int, ...]]:
    calls: list[tuple[int, ...]] = []

    for line_number, raw_line in enumerate(lines, start=1):
        # A hash begins a comment; blank and comment-only lines are ignored.
        content = raw_line.split("#", 1)[0].strip()
        if not content:
            continue

        tokens = content.split()
        if len(tokens) > MAX_VALUES:
            raise SourceError(
                f"line {line_number}: too many values; maximum is "
                f"{MAX_VALUES} including the call number"
            )

        values = tuple(
            parse_integer(token, line_number=line_number)
            for token in tokens
        )
        number, *arguments = values

        # Validate the builtin calling convention implemented by src/main.c.
        if number in (-1, -2, -3) and arguments:
            raise SourceError(
                f"line {line_number}: builtin {number} takes no arguments"
            )
        if number in (-4, -5) and len(arguments) != 1:
            raise SourceError(
                f"line {line_number}: builtin {number} requires exactly "
                "one jump-target argument"
            )

        calls.append(values)

    return calls


def encode_integer(value: int, *, max_repeat: int) -> str:
    magnitude = abs(value)
    if magnitude > max_repeat:
        raise SourceError(
            f"integer {value} needs {magnitude} repeated counter operations; "
            f"limit is {max_repeat} (raise --max-repeat to override)"
        )
    return ("." if value >= 0 else ",") * magnitude + "!"


def translate_calls(
    calls: Iterable[tuple[int, ...]], *, max_repeat: int = DEFAULT_MAX_REPEAT
) -> str:
    if max_repeat < 0:
        raise ValueError("max_repeat must be non-negative")

    output: list[str] = []
    for call in calls:
        # Every literal is placed in the syscall counter and pushed in order.
        # The mode remains COUNTER_SYSCALL throughout the generated program.
        output.extend(encode_integer(value, max_repeat=max_repeat) for value in call)
        output.append(";")

    return "\n".join(output) + ("\n" if output else "")


def translate_text(text: str, *, max_repeat: int = DEFAULT_MAX_REPEAT) -> str:
    return translate_calls(parse_source(text.splitlines()), max_repeat=max_repeat)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Translate numeric Dianagon source into symbol instructions."
    )
    parser.add_argument(
        "input",
        nargs="?",
        default="-",
        help="input file, or - for stdin (default)",
    )
    parser.add_argument(
        "-o",
        "--output",
        default="-",
        help="output file, or - for stdout (default)",
    )
    parser.add_argument(
        "--max-repeat",
        type=int,
        default=DEFAULT_MAX_REPEAT,
        help=f"maximum repeated counter operations per integer (default: {DEFAULT_MAX_REPEAT})",
    )
    args = parser.parse_args(argv)

    try:
        if args.max_repeat < 0:
            raise SourceError("--max-repeat must be non-negative")

        if args.input == "-":
            source = sys.stdin.read()
        else:
            source = Path(args.input).read_text(encoding="utf-8")

        generated = translate_text(source, max_repeat=args.max_repeat)

        if args.output == "-":
            sys.stdout.write(generated)
        else:
            Path(args.output).write_text(generated, encoding="utf-8")
    except (OSError, UnicodeError, SourceError) as error:
        print(f"numeric-to-dianagon: error: {error}", file=sys.stderr)
        return 2

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
