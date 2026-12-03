"""Run offline Classic submissions in disposable Windows AppContainers."""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
from uuid import uuid4

from referee.evaluator import COMPILE_TIMEOUT_S, HEADER_SUFFIXES, SOURCE_SUFFIXES, CompileError, Submission


class IsolationError(RuntimeError):
    """The launch could not enforce its isolation policy."""


@contextmanager
def _profile():
    from ctypes import WinDLL, byref, c_void_p, c_wchar_p

    userenv = WinDLL("userenv")
    advapi = WinDLL("advapi32")
    kernel = WinDLL("kernel32")
    profile_name = "NecroArena." + uuid4().hex
    name = c_wchar_p(profile_name)
    raw = c_void_p()
    result = userenv.CreateAppContainerProfile(name, name, name, None, 0, byref(raw))
    if result:
        raise IsolationError(f"AppContainer profile creation failed (0x{result & 0xffffffff:08x})")
    try:
        sid = c_wchar_p()
        if not advapi.ConvertSidToStringSidW(raw, byref(sid)):
            raise IsolationError("Could not read the AppContainer SID")
        try:
            yield profile_name, sid.value
        finally:
            kernel.LocalFree(sid)
    finally:
        advapi.FreeSid(raw)
        result = userenv.DeleteAppContainerProfile(name)
        if result:
            raise IsolationError(f"AppContainer profile cleanup failed (0x{result & 0xffffffff:08x})")


def _acl(path: Path, *arguments: str, timeout: int = 60) -> None:
    icacls = Path(os.environ["SystemRoot"]) / "System32" / "icacls.exe"
    result = subprocess.run([icacls, path, *arguments], capture_output=True, timeout=timeout,
                            creationflags=subprocess.CREATE_NO_WINDOW, check=False)
    if result.returncode:
        raise IsolationError(f"Unable to set the temporary AppContainer ACL (icacls exit {result.returncode})")


def _grant(path: Path, sid: str, mode: str, *, inherit: bool = False) -> None:
    flags = "(OI)(CI)" if inherit else ""
    _acl(path, "/grant", f"*{sid}:{flags}({mode})")


@dataclass(frozen=True)
class IsolatedProcess:
    command: list[str | Path]
    status: Path
    cwd: Path

    def assert_started(self) -> None:
        status = self.status.read_text(encoding="ascii").strip() if self.status.exists() else "没有启动回执"
        if status != "started":
            raise IsolationError(f"AppContainer process launch failed: {status}")


@contextmanager
def isolated_bot(launcher: Path, binary: Path):
    with TemporaryDirectory(prefix="classic-arena-bot-") as staging, _profile() as (_, sid):
        root = Path(staging)
        host = root / "host"
        host.mkdir()
        working = root / "bot"
        working.mkdir()
        exe = working / "entry.exe"
        shutil.copyfile(binary, exe)
        _grant(root, sid, "RX")
        _grant(working, sid, "RX", inherit=True)
        status = host / "launch.status"
        yield IsolatedProcess([launcher, "bot", sid, status, working, "", exe], status, host)


def _copy_sources(submission: Submission, destination: Path) -> list[Path]:
    source = submission.source
    if source.is_symlink() or not source.exists():
        raise CompileError(f"invalid source: {source}")
    if source.is_file():
        base = source.parent
        paths = [source, *(path for path in base.iterdir() if path.suffix.lower() in HEADER_SUFFIXES)]
    else:
        base = source
        paths = sorted(source.rglob("*"))
    units = []
    for path in paths:
        suffix = path.suffix.lower()
        if suffix not in SOURCE_SUFFIXES | HEADER_SUFFIXES:
            continue
        relative = path.relative_to(base)
        if any(part.startswith(".") for part in relative.parts):
            continue
        if path.is_symlink():
            raise CompileError(f"symlink in submission: {path.name}")
        if path.is_file():
            copied = destination / relative
            copied.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, copied)
            if suffix in SOURCE_SUFFIXES:
                units.append(copied)
    if not units:
        raise CompileError("no C++ translation units")
    return units


@dataclass(frozen=True)
class Toolchain:
    launcher: Path
    staging: Path
    compiler: Path

    def compile(self, submission: Submission, target: Path) -> Path:
        with TemporaryDirectory(prefix="classic-arena-compile-") as directory, _profile() as (profile_name, sid):
            work = Path(directory)
            sources = work / "sources"
            units = _copy_sources(submission, sources)
            low = work / "build"
            (low / "Packages" / profile_name.casefold() / "AC" / "Temp").mkdir(parents=True)
            _grant(work, sid, "RX")
            _grant(sources, sid, "RX", inherit=True)
            _grant(self.staging, sid, "RX", inherit=True)
            _grant(low, sid, "M", inherit=True)
            _acl(low, "/setintegritylevel", "(OI)(CI)L", "/T")
            status = work / "launch.status"
            log = work / "compiler.log"
            binary = low / "entry.exe"
            process = IsolatedProcess([self.launcher, "compile", sid, status, low, self.compiler.parent,
                                       self.compiler, "-O2", "-std=c++20", "-static", *units, "-o", binary],
                                      status, work)
            try:
                with log.open("wb") as stream:
                    completed = subprocess.run(process.command, cwd=process.cwd, stdin=subprocess.DEVNULL,
                                               stdout=stream, stderr=subprocess.STDOUT, timeout=COMPILE_TIMEOUT_S,
                                               creationflags=subprocess.CREATE_NO_WINDOW, check=False)
            except subprocess.TimeoutExpired as error:
                process.assert_started()
                raise CompileError(f"compilation exceeded {COMPILE_TIMEOUT_S} seconds") from error
            process.assert_started()
            if completed.returncode:
                with log.open("rb") as stream:
                    diagnostic = stream.read(8192).decode(errors="replace").strip()
                raise CompileError(diagnostic or f"compiler exited {completed.returncode}")
            if not binary.is_file() or binary.is_symlink():
                raise CompileError("compiler did not produce a regular executable")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(binary, target)
            return target


@contextmanager
def isolated_toolchain(compiler: str):
    if os.name != "nt":
        raise IsolationError("正式入口需要支持 AppContainer 的 Windows 10/11。")
    discovered = shutil.which(compiler)
    if discovered is None:
        raise IsolationError("找不到指定的 C++20 编译器。")
    source = Path(discovered).resolve()
    distribution = source.parent.parent
    if not (distribution / "lib/gcc").is_dir() or not (distribution / "include").is_dir():
        raise IsolationError("请通过 --compiler 指定独立 MinGW-w64 工具链的 bin/g++.exe。")
    with TemporaryDirectory(prefix="classic-arena-toolchain-") as directory:
        work = Path(directory)
        launcher = work / "classic-process.exe"
        completed = subprocess.run(
            [source, "-std=c++20", "-O2", "-static", "-municode", Path(__file__).with_name("classic_process_win.cpp"),
             "-o", launcher, "-ladvapi32"], cwd=work, stdin=subprocess.DEVNULL, capture_output=True, timeout=30,
            creationflags=subprocess.CREATE_NO_WINDOW, check=False,
        )
        if completed.returncode:
            raise IsolationError("Unable to build the trusted AppContainer launcher: " +
                                 completed.stderr[:8192].decode(errors="replace"))
        tools = work / "toolchain"
        tools.mkdir()
        bin_dir = tools / "bin"
        bin_dir.mkdir()
        for file in source.parent.iterdir():
            if file.name.lower() in {source.name.lower(), "as.exe", "ld.exe"} or file.suffix.lower() == ".dll":
                shutil.copyfile(file, bin_dir / file.name)
        for name in ("include", "lib", "libexec", "x86_64-w64-mingw32"):
            original = distribution / name
            if original.is_dir():
                shutil.copytree(original, tools / name)
        yield Toolchain(launcher, tools, bin_dir / source.name)
