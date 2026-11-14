from pathlib import Path
import runpy


def main():
    return runpy.run_path(str(Path(__file__).resolve().with_name('reuse-renderer.py')))['main']()


if __name__ == '__main__':
    main()
