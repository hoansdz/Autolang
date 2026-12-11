import os
import sys
from pathlib import Path
from typing import TextIO

# Chạy với -s thì print đi thẳng ra console; console Windows không phải UTF-8 sẽ
# làm print tiếng Việt ném UnicodeEncodeError (lỗi môi trường, không phải lỗi compiler).
# Đặt lại luồng gốc sang UTF-8, ký tự không mã hóa được thì thay thế thay vì ném lỗi.


def _force_utf8(stream: TextIO | None) -> None:
    if stream is None or not hasattr(stream, "reconfigure"):
        return
    encoding = (getattr(stream, "encoding", "") or "").lower().replace("-", "")
    if encoding != "utf8":
        stream.reconfigure(encoding="utf-8", errors="replace")


_force_utf8(sys.__stdout__)
_force_utf8(sys.__stderr__)

PROJECT_ROOT: Path = Path(__file__).resolve().parents[2]
RELEASE_PYD_DIR: Path = PROJECT_ROOT / "release" / "pybind11" / "release"
MINGW_BIN_DIR: Path = Path(r"D:\mingw64\bin")


def _has_autolang_binary(directory: Path) -> bool:
    if not directory.is_dir():
        return False
    return any(directory.glob("autolang*.pyd")) or any(directory.glob("autolang*.so"))


def _resolve_autolang_pyd_dir() -> tuple[Path, bool]:
    env_dir = (os.environ.get("AUTOLANG_PYD_DIR") or "").strip()
    if env_dir:
        resolved = Path(env_dir).resolve()
        if not resolved.is_dir():
            raise FileNotFoundError(f"AUTOLANG_PYD_DIR does not exist: {resolved}")
        return resolved, True

    for candidate in (PROJECT_ROOT, RELEASE_PYD_DIR):
        if _has_autolang_binary(candidate):
            return candidate, False

    return PROJECT_ROOT, False


def _add_dll_dirs(pyd_dir: Path) -> None:
    if not hasattr(os, "add_dll_directory"):
        return
    for dll_dir in (MINGW_BIN_DIR, pyd_dir):
        if dll_dir.is_dir():
            try:
                os.add_dll_directory(str(dll_dir))
            except OSError:
                pass


def _configure_autolang_module() -> Path:
    pyd_dir, is_override = _resolve_autolang_pyd_dir()
    _add_dll_dirs(pyd_dir)

    pyd_dir_str = str(pyd_dir)
    sys.path[:] = [p for p in sys.path if p != pyd_dir_str]
    sys.path.insert(0, pyd_dir_str)

    import autolang

    if is_override:
        loaded_file = Path(autolang.__file__).resolve()
        if loaded_file.parent != pyd_dir:
            raise ImportError(
                f"Must load autolang from {pyd_dir}, but got {loaded_file}"
            )
    return pyd_dir


AUTOLANG_PYD_DIR: Path = _configure_autolang_module()
