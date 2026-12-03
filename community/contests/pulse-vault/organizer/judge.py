"""Portable entry point for the current Pulse Vault organizer."""

from multiprocessing import freeze_support
from pathlib import Path
import sys


if __name__ == "__main__":
    freeze_support()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from tournament.run_classic_tournament import main

    raise SystemExit(main())
