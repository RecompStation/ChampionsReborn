"""Keep the documented root command for local setup refreshes."""
from pathlib import Path
import runpy

if __name__ == "__main__":
    runpy.run_path(str(Path(__file__).resolve().parent / "Packaging" / "refresh_setups.py"), run_name="__main__")
