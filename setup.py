from __future__ import annotations

import os
import shlex
import subprocess
import sys
from pathlib import Path

from setuptools import find_packages, setup
from setuptools.command.build_py import build_py as _build_py

try:
    from setuptools.command.editable_wheel import editable_wheel as _editable_wheel
except ImportError:  # pragma: no cover
    _editable_wheel = None

try:
    from setuptools.command.bdist_wheel import bdist_wheel as _bdist_wheel
except ImportError:  # pragma: no cover
    try:
        from wheel.bdist_wheel import bdist_wheel as _bdist_wheel
    except ImportError:  # pragma: no cover
        _bdist_wheel = None


ROOT = Path(__file__).resolve().parent
PACKAGE_ROOT = ROOT / "python" / "balarama"
INCLUDE_DIR = ROOT / "include"
VECTOR_SOURCE = ROOT / "src" / "vector" / "vector.c"
TABLE_SOURCE = ROOT / "src" / "core" / "table.c"


def shared_library_name(kind: str) -> str:
    if sys.platform == "darwin":
        ext = "dylib"
    elif sys.platform == "win32":
        ext = "dll"
    else:
        ext = "so"
    return f"libbalarama_{kind}.{ext}"


def build_native_library(output_path: Path, sources: list[Path], *, mode: str = "release") -> None:
    output_path.parent.mkdir(parents=True, exist_ok=True)
    compiler = shlex.split(os.environ.get("CC", "cc"))
    common_flags = [
        "-std=c11",
        "-D_POSIX_C_SOURCE=200809L",
        "-Wall",
        "-Wextra",
        "-Wpedantic",
        "-fPIC",
        "-I",
        str(INCLUDE_DIR),
    ]
    if mode == "release":
        common_flags.extend(["-O3", "-DNDEBUG"])
    else:
        common_flags.append("-g")

    if sys.platform == "darwin":
        link_flags = ["-dynamiclib"]
    else:
        link_flags = ["-shared"]

    env_cflags = shlex.split(os.environ.get("BALARAMA_NATIVE_CFLAGS", ""))
    env_ldflags = shlex.split(os.environ.get("BALARAMA_NATIVE_LDFLAGS", ""))
    command = (
        compiler
        + common_flags
        + env_cflags
        + [str(source) for source in sources]
        + link_flags
        + ["-o", str(output_path)]
        + env_ldflags
        + ["-lm"]
    )
    subprocess.check_call(command)


def build_all_native_libraries(output_dir: Path, *, mode: str = "release") -> None:
    build_native_library(
        output_dir / shared_library_name("vector"),
        [VECTOR_SOURCE],
        mode=mode,
    )
    build_native_library(
        output_dir / shared_library_name("table"),
        [TABLE_SOURCE],
        mode=mode,
    )


class build_py(_build_py):
    def run(self) -> None:
        super().run()
        output_dir = Path(self.build_lib) / "balarama" / "_native"
        build_all_native_libraries(output_dir, mode="release")


if _editable_wheel is not None:

    class editable_wheel(_editable_wheel):
        def run(self) -> None:
            output_dir = PACKAGE_ROOT / "_native"
            build_all_native_libraries(output_dir, mode="release")
            super().run()


cmdclass = {"build_py": build_py}
if _editable_wheel is not None:
    cmdclass["editable_wheel"] = editable_wheel

if _bdist_wheel is not None:

    class bdist_wheel(_bdist_wheel):
        def finalize_options(self) -> None:
            super().finalize_options()
            self.root_is_pure = False


    cmdclass["bdist_wheel"] = bdist_wheel


setup(
    name="balarama",
    version="0.1.0",
    description="Local in-memory hybrid analytical index for Python",
    long_description=ROOT.joinpath("README.md").read_text(encoding="utf-8"),
    long_description_content_type="text/markdown",
    author="Mayank Agrawal",
    license="MIT",
    license_files=("LICENSE",),
    url="https://github.com/mayankagrawalbro/ai-eng-db",
    project_urls={
        "Homepage": "https://github.com/mayankagrawalbro/ai-eng-db",
        "Repository": "https://github.com/mayankagrawalbro/ai-eng-db",
        "Issues": "https://github.com/mayankagrawalbro/ai-eng-db/issues",
    },
    keywords=[
        "analytics",
        "database",
        "in-memory",
        "hybrid storage",
        "python",
        "developer tools",
    ],
    classifiers=[
        "Development Status :: 3 - Alpha",
        "Intended Audience :: Developers",
        "Operating System :: OS Independent",
        "Programming Language :: C",
        "Programming Language :: Python :: 3",
        "Programming Language :: Python :: 3 :: Only",
        "Programming Language :: Python :: 3.9",
        "Programming Language :: Python :: 3.10",
        "Programming Language :: Python :: 3.11",
        "Programming Language :: Python :: 3.12",
        "Topic :: Database",
        "Topic :: Software Development :: Libraries :: Python Modules",
    ],
    python_requires=">=3.9",
    extras_require={
        "benchmark": ["duckdb>=1.5.1", "lancedb>=0.30.2", "pyarrow>=20.0.0"],
    },
    package_dir={"": "python"},
    packages=find_packages(where="python"),
    include_package_data=True,
    package_data={"balarama": ["_native/*"]},
    cmdclass=cmdclass,
)
