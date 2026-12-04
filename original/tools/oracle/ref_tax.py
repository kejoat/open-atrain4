"""Reference implementation of the balance-sheet tax block of the original (German CD build, image 0x4335...0x43E8).

All values are signed 32-bit integers in units of 10 DM; arithmetic wraps like the original's 32-bit registers and
division truncates toward zero (x86 IDIV / MS C runtime). Documented in original/README.md ("Taxes").
"""


def i32(v):
    """Wrap to signed 32 bit."""
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def tdiv(a, b):
    """Truncating integer division (C semantics), unlike Python's floor division."""
    q = abs(a) // abs(b)
    return -q if (a < 0) != (b < 0) else q


def income_tax(short_term_profit):
    return i32(tdiv(max(short_term_profit, 0), 2) + 10)


def wealth_tax(aktiva, shares, vehicles, cash):
    """5 % of land + buildings + branches (AKTIVA minus the three liquid/movable items); negative stays negative."""
    return tdiv(i32(aktiva - shares - vehicles - cash), 20)


def verbindlich(income, wealth, loans):
    """Liabilities as booked next to the taxes: loans + income tax + wealth tax."""
    return i32(wealth + income + loans)


def equity(aktiva, verb):
    return i32(aktiva - verb)
