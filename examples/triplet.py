"""Lossless decimal transport for an arbitrary binary archive. No learned state."""

from pathlib import Path
from argparse import ArgumentParser
from gmpy2 import mpz


def encode(data):
    # A nonzero high byte preserves leading zero bytes and the exact length.
    # A final decimal 1 ensures a finite fraction never needs trailing zeros.
    n = (len(data) + 2) // 3
    return tuple(
        "0."
        + mpz.from_bytes(b"\x01" + data[i * n : (i + 1) * n], "big").digits(10)
        + "1"
        for i in range(3)
    )


def decode(values):
    if len(values) != 3:
        raise ValueError("Expected exactly three decimal fractions")
    output = bytearray()
    for value in values:
        if (
            not value.startswith("0.")
            or not value.endswith("1")
            or not value[2:-1].isascii()
            or not value[2:-1].isdigit()
        ):
            raise ValueError("Invalid decimal fraction")
        n = mpz(value[2:-1], 10)
        part = n.to_bytes((n.bit_length() + 7) // 8, "big")
        if part[:1] != b"\x01":
            raise ValueError("Missing length marker")
        output.extend(part[1:])
    return bytes(output)


if __name__ == "__main__":
    p = ArgumentParser(description=__doc__)
    p.add_argument("command", choices=["pack", "unpack"])
    p.add_argument("source", type=Path)
    p.add_argument("destination", type=Path)
    args = p.parse_args()
    if args.source.resolve() == args.destination.resolve():
        p.error("Choose a separate output file")
    if args.command == "pack":
        source = args.source.read_bytes()
        params = encode(source)
        if decode(params) != source:
            raise ValueError("Round trip failed")
        args.destination.write_text("\n".join(params) + "\n", encoding="ascii")
        print("Decimal places:", *[len(x) - 2 for x in params])
    else:
        args.destination.write_bytes(
            decode(args.source.read_text(encoding="ascii").split())
        )
