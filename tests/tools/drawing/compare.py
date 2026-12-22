#!/usr/bin/env python3
"""Tells in which steps and windows two commits draw the app differently."""

import argparse
import pathlib
import re
import shutil
import subprocess
import tempfile


def run(*command, cwd):
    print("+", *command[:4], flush=True)
    subprocess.run(command, cwd=cwd, check=True, stdout=subprocess.DEVNULL)


def dependencies(build):
    """Has CMake take the sources `build` has instead of downloading them."""
    for line in (build / "CMakeCache.txt").read_text().splitlines():
        if found := re.match(r"(FETCHCONTENT_SOURCE_DIR_(\w+)):PATH=(.*)", line):
            name, dependency, source = found.groups()
            source = source or build / "_deps" / f"{dependency.lower()}-src"
            yield f"-D{name}={source}"


def drawing(build):
    """What each window draws, by step and window, in the order drawn."""
    tool = next(p for p in build.glob("ui_drawing*") if p.suffix in ("", ".exe"))

    def play(*scene):
        return subprocess.run([tool, *scene], check=True, text=True,
                              encoding="utf-8", stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL).stdout.splitlines()

    windows = {}
    for scene in play():
        for line in play(scene):
            step, window, values = line.split(" | ")
            windows[step, window] = dict(v.split("=", 1) for v in values.split())
    return windows


def differences(old, new):
    for key in dict.fromkeys([*old, *new]):
        if key not in new:
            yield key, "gone"
        elif key not in old:
            yield key, "new"
        elif old[key] != new[key]:
            yield key, ", ".join(
                f"{name} {old[key].get(name)} -> {value}"
                for name, value in new[key].items() if old[key].get(name) != value)
    for step in dict.fromkeys(step for step, _ in new):
        # A window's place among those drawn, when they are the same ones.
        orders = [[w for s, w in windows if s == step] for windows in (old, new)]
        if orders[0] != orders[1] and sorted(orders[0]) == sorted(orders[1]):
            yield (step, "(order)"), " < ".join(orders[1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("old")
    parser.add_argument("new")
    parser.add_argument("build", type=pathlib.Path,
                        help="a build folder to take the dependencies from")
    options = parser.parse_args()
    here = pathlib.Path(__file__).resolve().parent
    commits = [subprocess.check_output(["git", "rev-parse", f"{c}^{{commit}}"],
                                       cwd=here, text=True).strip()
               for c in (options.old, options.new)]
    folder = pathlib.Path(tempfile.mkdtemp(prefix="megatoy_drawing_"))
    tree, build = folder / "tree", folder / "build"
    drawings = []
    try:
        run("git", "worktree", "add", "--detach", tree, commits[0], cwd=here)
        for commit in commits:
            run("git", "checkout", "--force", "--detach", commit, cwd=tree)
            run("cmake", "-S", tree, "-B", build, "-DCMAKE_BUILD_TYPE=Debug",
                *dependencies(options.build.resolve()), cwd=tree)
            run("cmake", "--build", build, "--target", "ui_drawing", cwd=tree)
            drawings.append(drawing(build))
    finally:
        subprocess.run(["git", "worktree", "remove", "--force", tree], cwd=here)
        shutil.rmtree(folder, ignore_errors=True)
    steps = {}
    for (step, window), what in differences(*drawings):
        steps.setdefault(step, []).append(f"  {window}: {what}")
    for step, lines in steps.items():
        print(step, *lines, sep="\n")
    print(f"{len(steps)} of {len({step for step, _ in drawings[1]})} steps differ")


if __name__ == "__main__":
    main()
