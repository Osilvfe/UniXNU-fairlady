import runpy

from profile import ANALYSIS, BASE, DEVICE, OUTPUT


def main():
    replay = runpy.run_path(str(DEVICE / 'scripts/replay-fairlady-build.py'))['replay']
    replay(OUTPUT, ANALYSIS, BASE)


if __name__ == '__main__':
    main()
