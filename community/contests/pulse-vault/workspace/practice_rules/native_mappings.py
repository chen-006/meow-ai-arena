# Generated from the shared practice rules.
def type_key(name: str) -> str:
    return ''.join((char for char in name.lower() if char.isalnum()))
