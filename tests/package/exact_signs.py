#!/usr/bin/env python3
"""The signs that a consumer of the installed library printed, computed again.

    exact_signs.py <the repository's tools directory> <output of the program>

The programs of tests/package/consumer print every call as
"<predicate> <coordinates as hexadecimal floating-point numbers> <sign>".
This reads those lines and computes each sign from the printed coordinates
with the oracle of tools/oracle_check.py: the sign of the homogeneous
determinant by Gaussian elimination over Python's fractions.Fraction, which
shares no code, no arithmetic and no language with the library. Exits with
status 1 if a sign differs, if a predicate is missing, or if the lines do
not have all three signs for every predicate (inputs that an always-zero or
a one-sided answer would pass say nothing).
"""
import sys
from fractions import Fraction


def main():
    sys.path.insert(0, sys.argv[1])
    from oracle_check import DIMENSION, oracle

    seen = {predicate: set() for predicate in DIMENSION}
    calls = disagreements = 0
    with open(sys.argv[2], encoding="utf-8", errors="replace") as file:
        for line in file:
            fields = line.split()
            if not fields or fields[0] not in DIMENSION:
                continue
            predicate = fields[0]
            coordinates = [Fraction(float.fromhex(field)) for field in fields[1:-1]]
            printed = int(fields[-1])
            points = DIMENSION[predicate] + 1 + (predicate in ("incircle", "insphere"))
            if len(coordinates) != points * DIMENSION[predicate]:
                print(f"NOT A CALL: {line.strip()}")
                disagreements += 1
                continue
            exact = oracle(predicate, coordinates)
            calls += 1
            seen[predicate].add(exact)
            if exact != printed:
                disagreements += 1
                print(f"DISAGREE: {line.strip()}: the exact sign is {exact}")
    one_sided = sorted(predicate for predicate, signs in seen.items() if signs != {-1, 0, 1})
    if one_sided:
        print("the printed calls do not have a positive, a negative and a zero determinant for: "
              + ", ".join(one_sided))
    print(f"the exact oracle (Python fractions) computed the sign of {calls} printed calls "
          f"again: {disagreements} disagreements")
    return 1 if disagreements or one_sided or not calls else 0


if __name__ == "__main__":
    sys.exit(main())
