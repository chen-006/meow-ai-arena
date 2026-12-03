# Generated from the shared practice rules.
"""Per-entity integer random number generator."""

from __future__ import annotations

NativeRandomState = tuple[int, int, int]
_MASK32 = 0xFFFFFFFF


def _mix(left: int, right: int) -> int:
    # wosC_noise_gen3 mixes each adjacent pair with unsigned 32-bit arithmetic.
    value = (0x165667B1 - left * 0x3D4D51C3) & _MASK32
    rotated = ((value >> 15) | (value << 17)) & _MASK32
    value = (rotated * 0x27D4EB2F + right * 0x5A43FC33) & _MASK32
    value = ((value ^ (value >> 15)) * 0x85EBCA77) & _MASK32
    return ((value ^ (value >> 13)) * 0xC2B2AE3D) & _MASK32


def noise3(x: int, y: int, z: int) -> int:
    bits = _mix(x, y) ^ _mix(y, z) ^ _mix(z, x)
    return (bits & 0x7FFFFFFF) ^ (bits >> 16)


def advance_choice(state: NativeRandomState, size: int) -> tuple[NativeRandomState, int]:
    """Advance the observed entity state and return the zero-based RNG.int draw."""
    a, b, c = state
    next_state = noise3(b, c, 3470983), noise3(c, a, 3470983), noise3(a, b, 3470983)
    x, y, z = next_state
    return next_state, (x ^ y ^ z) % size
