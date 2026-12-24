#!/usr/bin/env python3
"""Sets up, builds and tests a checkout of Psychic UI quickly, a git worktree or a clone, on Linux, macOS and Windows.

    python3 tools/worktree.py setup [--preset P] [--fresh] [-- <cmake arguments>]
    python3 tools/worktree.py build [--preset P] [-j N] [--all]
    python3 tools/worktree.py test  [--preset P] [-j N] [-- <psychic-ui-tests arguments>]

setup checks out the submodules, a worktree's borrowing the git objects of the main checkout's, and configures the
preset (debug, or windows on Windows) with what every checkout would otherwise build again: Skia, SDL3, GLFW and Catch2
when CMake downloads them, and vcpkg's packages on Windows. Those are built once, into a cache directory
(PSYCHIC_UI_CACHE, by default the user's: ~/.cache/psychic-ui, ~/Library/Caches/psychic-ui or
%LOCALAPPDATA%\\psychic-ui), under a key made of what they depend on, so a branch that changes one of them gets its own.
Nothing prunes the cache: delete it when it grows, then run setup again in the checkouts still in use.

build builds the tests, or everything with --all; test does so then runs them. Nothing here is needed to build: it only
runs git and CMake. On Windows it finds Visual Studio's environment itself, and where CMake is missing but Nix is there
it runs itself in the flake's shell.
"""

import argparse
import contextlib
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

WINDOWS = sys.platform == "win32"
MACOS = sys.platform == "darwin"
ROOT = Path(__file__).resolve().parent.parent
SKIA = "extlib/external/skia"


def say(message):
    print(f"-- worktree: {message}", flush=True)


def run(*command, cwd=ROOT, env=None):
    subprocess.run([str(c) for c in command], cwd=cwd, env=env, check=True)


def output(*command, cwd=ROOT):
    """What a command prints, or an empty string when it fails or isn't there."""
    try:
        done = subprocess.run([str(c) for c in command], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    except OSError:
        return ""
    return done.stdout.decode(errors="replace").strip() if done.returncode == 0 else ""


# ENVIRONMENT


def enter_environment():
    """Makes CMake and the compilers available, as a Developer prompt or the flake's shell does."""
    if WINDOWS:
        if os.environ.get("VCINSTALLDIR") and os.environ.get("VCPKG_ROOT") and shutil.which("clang-cl"):
            return
        program_files = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
        vswhere = Path(program_files, "Microsoft Visual Studio", "Installer", "vswhere.exe")
        found = output(vswhere, "-latest", "-products", "*", "-property", "installationPath", cwd=None)
        vcvars = Path(found, "VC", "Auxiliary", "Build", "vcvars64.bat")
        if not found or not vcvars.exists():
            sys.exit("Visual Studio's Build Tools are missing: run tools\\windows\\setup.ps1 first.")
        os.environ["VSCMD_SKIP_SENDTELEMETRY"] = "1"
        # vcvars64.bat runs vswhere by its bare name, which prints an error where the current directory isn't searched
        os.environ["PATH"] += os.pathsep + str(vswhere.parent)
        done = subprocess.run(f'cmd.exe /d /s /c ""{vcvars}" >NUL && set"', stdout=subprocess.PIPE, check=True)
        for line in done.stdout.decode("oem", errors="replace").splitlines():
            name, separator, value = line.partition("=")
            if separator and name:
                os.environ[name] = value
    elif not shutil.which("cmake") and shutil.which("nix") and not os.environ.get("IN_NIX_SHELL"):
        say("no CMake here, using the flake's shell")
        os.execvp("nix", ["nix", "develop", str(ROOT), "-c", "python3", str(Path(__file__).resolve()), *sys.argv[1:]])
    if not shutil.which("cmake"):
        sys.exit("CMake is missing: see README.md, Building.")


# SUBMODULES


def update_submodules():
    """Checks out the submodules; in a worktree, the main checkout's lend their objects rather than being copied."""
    git_dir = Path(output("git", "rev-parse", "--absolute-git-dir"))
    common_dir = Path(ROOT, output("git", "rev-parse", "--git-common-dir")).resolve()
    if git_dir.resolve() != common_dir:
        listed = output("git", "config", "-f", ".gitmodules", "--get-regexp", r"^submodule\..*\.path$")
        for line in listed.splitlines():
            key, path = line.split(" ", 1)
            name = key[len("submodule."):-len(".path")]
            lender, own = common_dir / "modules" / name, git_dir / "modules" / name
            if not own.exists() and not (ROOT / path / ".git").exists() and (lender / "objects").exists():
                say(f"{path}: borrowing the main checkout's objects")
                own.parent.mkdir(parents=True, exist_ok=True)
                run("git", "clone", "--quiet", "--shared", "--no-checkout", "-c", "core.longpaths=true",
                    "--separate-git-dir", own, lender, ROOT / path)
                # A commit the main checkout doesn't have still comes from the submodule's own remote
                url = output("git", "config", f"submodule.{name}.url") or output(
                    "git", "config", "-f", ".gitmodules", f"submodule.{name}.url")
                run("git", "remote", "set-url", "origin", url, cwd=ROOT / path)
            if own.exists() and not (own / "index").exists():
                # Never checked out, so there is nothing to lose; without --force git may see its HEAD at the right
                # commit already and leave it empty
                run("git", "submodule", "update", "--init", "--force", "--", path)
    run("git", "submodule", "update", "--init", "--recursive")


# SHARED DEPENDENCIES


def cache_root():
    if os.environ.get("PSYCHIC_UI_CACHE"):
        return Path(os.environ["PSYCHIC_UI_CACHE"]).resolve()
    if WINDOWS:
        return Path(os.environ["LOCALAPPDATA"], "psychic-ui")
    if MACOS:
        return Path.home() / "Library" / "Caches" / "psychic-ui"
    return Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "psychic-ui"


def dependencies_key(preset, cmake_args):
    """A hash of what the shared dependencies are built from and with."""
    parts = [preset, *cmake_args, output("git", "rev-parse", "HEAD", cwd=ROOT / SKIA)]

    def read(name):
        return (ROOT / name).read_text(encoding="utf-8")

    # Only the parts of these files about dependencies: they change with every new source file otherwise
    fetched = re.search(r"^include\(FetchContent\)$.*?^# YOGA$", read("CMakeLists.txt"), re.S | re.M)
    catch2 = re.search(r"FetchContent_Declare\(Catch2.*?\)", read("tests/CMakeLists.txt"), re.S)
    if not fetched or not catch2:
        sys.exit("tools/worktree.py no longer finds the FetchContent parts of CMakeLists.txt or tests/CMakeLists.txt.")
    parts += [fetched[0], catch2[0], read("extlib/skia/CMakeLists.txt"), read("CMakePresets.json")]

    variables = ["CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_PREFIX_PATH"]
    compilers = [os.environ.get("CC", "cc"), os.environ.get("CXX", "c++")]
    if WINDOWS:
        parts.append(read("vcpkg.json"))
        variables += ["VCToolsVersion", "WindowsSDKVersion"]
        compilers = ["clang-cl"]
    parts += [f"{name}={os.environ.get(name, '')}" for name in variables]
    for argument in cmake_args:
        match = re.match(r"-DCMAKE_C(?:XX)?_COMPILER(?::\w+)?=(.+)", argument)
        if match:
            compilers.append(match[1])
    for compiler in compilers:
        found = shutil.which(compiler)
        parts += [os.path.realpath(found) if found else compiler, output(compiler, "--version", cwd=None)]

    # The system libraries Skia is compiled against (ICU's symbols carry its version)
    parts += [output("pkg-config", "--modversion", library) for library in ("icu-uc", "harfbuzz", "freetype2")]
    if MACOS:
        parts += [os.path.realpath(output("brew", "--prefix", formula)) for formula in ("icu4c", "harfbuzz")]
    for name in ("NIX_CFLAGS_COMPILE", "NIX_LDFLAGS"):
        parts += re.findall(r"/nix/store/\S+", os.environ.get(name, ""))
    return hashlib.sha256("\0".join(parts).encode()).hexdigest()[:12]


@contextlib.contextmanager
def locked(path):
    """Holds a lock the system drops if this process dies, so an interrupted setup never blocks the next one."""
    with open(path, "a+b") as file:
        waiting = False
        while True:
            try:
                if WINDOWS:
                    import msvcrt
                    file.seek(0)
                    msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
                else:
                    import fcntl
                    fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except OSError:
                if not waiting:
                    say("waiting for another setup to build the shared dependencies")
                waiting = True
                time.sleep(1)
        yield  # closing the file unlocks it


def remove_tree(path):
    def make_writable(function, name, _):  # git's objects are read-only, which stops Windows
        os.chmod(name, 0o700)
        function(name)

    if path.exists():
        shutil.rmtree(path, onerror=make_writable)


def cached_variables(build):
    entries = re.findall(r"^([^#/\n:]+):[^=\n]*=(.*)$", (build / "CMakeCache.txt").read_text(encoding="utf-8"), re.M)
    return dict(entries)


def shared_dependencies(preset, cmake_args, fresh, jobs):
    """The directory of the built dependencies, which it builds first when they aren't there."""
    root = cache_root()
    root.mkdir(parents=True, exist_ok=True)
    name = f"{preset}-{dependencies_key(preset, cmake_args)}"
    directory, ready = root / name, root / name / "ready"
    with locked(root / f"{name}.lock"):
        if ready.exists() and not fresh:
            say(f"shared dependencies: {directory}")
            return directory
        say(f"building the shared dependencies, once, into {directory}")
        remove_tree(directory)
        build, prefix = directory / "build", directory / "prefix"
        build.mkdir(parents=True)
        run("cmake", "--preset", preset, "-B", build, *cmake_args, "-DPSYCHIC_UI_INSTALL_FETCHED=ON",
            "-DPSYCHIC_UI_BUILD_TESTS=ON", *vcpkg_arguments(directory))
        run("cmake", "--build", build, "--target", "skia-build")
        (directory / "skia").mkdir()
        for library in (build / "extlib" / "skia" / "build").glob("*.lib" if WINDOWS else "*.a"):
            shutil.copy2(library, directory / "skia")

        # What CMake found on the system has no sources here
        fetched = build / "_deps"
        for source, target in (("sdl3", "SDL3-static"), ("glfw3", "glfw")):
            if (fetched / f"{source}-src").exists():
                run("cmake", "--build", build, "-j", jobs, "--target", target)
                run("cmake", "--install", fetched / f"{source}-build", "--prefix", prefix)
        if (fetched / "catch2-src").exists():
            # Catch2 only installs as a project of its own; in C++23, as tests/CMakeLists.txt builds it
            variables = cached_variables(build)
            forwarded = [f"-D{key}={variables[key]}" for key in (
                "CMAKE_BUILD_TYPE", "CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER", "CMAKE_C_FLAGS", "CMAKE_CXX_FLAGS",
                "CMAKE_EXE_LINKER_FLAGS", "CMAKE_MAKE_PROGRAM", "CMAKE_MSVC_RUNTIME_LIBRARY",
                "CMAKE_OSX_ARCHITECTURES", "CMAKE_OSX_SYSROOT", "CMAKE_OSX_DEPLOYMENT_TARGET") if variables.get(key)]
            run("cmake", "-S", fetched / "catch2-src", "-B", build / "catch2", "-G", variables["CMAKE_GENERATOR"],
                *forwarded, "-DCMAKE_CXX_STANDARD=23", "-DBUILD_TESTING=OFF", "-DCATCH_INSTALL_DOCS=OFF")
            run("cmake", "--build", build / "catch2", "-j", jobs)
            run("cmake", "--install", build / "catch2", "--prefix", prefix)
        remove_tree(build)
        ready.touch()
        return directory


def vcpkg_arguments(directory):
    return [f"-DVCPKG_INSTALLED_DIR={(directory / 'vcpkg_installed').as_posix()}"] if WINDOWS else []


# COMMANDS


def setup(options):
    update_submodules()
    shared = shared_dependencies(options.preset, options.rest, options.fresh, options.jobs)
    arguments = [f"-DPSYCHIC_UI_SKIA_DIR={(shared / 'skia').as_posix()}", *vcpkg_arguments(shared)]
    if WINDOWS:
        arguments.append("-DVCPKG_MANIFEST_INSTALL=OFF")
    for package in ("SDL3", "glfw3", "Catch2"):
        for config in (shared / "prefix").rglob(f"{package}Config.cmake"):
            arguments.append(f"-D{package}_DIR={config.parent.as_posix()}")
    run("cmake", "--preset", options.preset, *arguments, *options.rest)
    say(f"ready: python{'' if WINDOWS else '3'} tools/worktree.py test")


def build(options):
    if not (ROOT / "build" / options.preset / "CMakeCache.txt").exists():
        sys.exit(f"build/{options.preset} isn't configured: run tools/worktree.py setup first.")
    target = [] if getattr(options, "all", False) else ["--target", "psychic-ui-tests"]
    run("cmake", "--build", "--preset", options.preset, "-j", options.jobs, *target)


def test(options):
    build(options)
    directory = ROOT / "build" / options.preset / "tests"
    run(directory / f"psychic-ui-tests{'.exe' if WINDOWS else ''}", *options.rest, cwd=directory)


def main():
    arguments, rest = sys.argv[1:], []
    if "--" in arguments:
        split = arguments.index("--")
        arguments, rest = arguments[:split], arguments[split + 1:]
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, function in (("setup", setup), ("build", build), ("test", test)):
        command = commands.add_parser(name)
        command.set_defaults(function=function)
        command.add_argument("--preset", default="windows" if WINDOWS else "debug", help="CMake's preset (%(default)s)")
        command.add_argument("-j", "--jobs", type=int, default=int(os.environ.get("JOBS") or os.cpu_count() or 1),
                             help="how many compilers at once (JOBS, else %(default)s)")
    commands.choices["setup"].add_argument("--fresh", action="store_true", help="build the shared dependencies again")
    commands.choices["build"].add_argument("--all", action="store_true", help="everything, not only the tests")
    options = parser.parse_args(arguments)
    options.rest = rest
    if rest and options.command == "build":
        parser.error("build takes no arguments after --")
    enter_environment()
    try:
        options.function(options)
    except subprocess.CalledProcessError as error:
        say(f"failed: {subprocess.list2cmdline(error.cmd)}")
        sys.exit(error.returncode if 0 < error.returncode < 256 else 1)


if __name__ == "__main__":
    main()
