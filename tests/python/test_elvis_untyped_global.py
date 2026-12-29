"""Biến toàn cục `val n = c ?: ...` với `c` không có kiểu (khởi tạo lỗi) từng làm trình biên dịch sập.

Phép gán được tối ưu hai lần lồng nhau; lần đầu giải phóng vế trái của `?:`, lần sau dùng lại.
Gặp khi gợi ý `c.x ?: 1`: getCompletions sửa thành `c ?: 1` rồi biên dịch.
"""

import autolang
import pytest


def _compiler() -> autolang.ACompiler:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    c.setOnError(lambda msg: None)
    c.setShowWarnings(False)
    return c


BAD: list[str] = [
    "val c = undefinedFn(1)\nval n = c ?: 1\n",
    'val c = undefinedFn(1)\nval n = c ?: ""\nprintln(n)\n',
    "val c = undefinedFn(1)\nval d = c\nval n = d ?: 1\n",
]


@pytest.mark.parametrize("code", BAD)
def test_untyped_left_reports_error(code: str) -> None:
    res = _compiler().checkScript(code)
    assert not res["ok"]
    assert any("undefinedFn" in d["message"] for d in res["diagnostics"])


@pytest.mark.parametrize(
    "code,expected",
    [
        ("val c: Int? = null\nval n = c ?: 1\nprintln(n + 1)\n", "2"),
        ('val c: String? = "a"\nval n = c ?: "b"\nprintln(n)\n', "a"),
    ],
)
def test_typed_globals_still_run(code: str, expected: str) -> None:
    c = _compiler()
    c.compile("init_preload.al", "")
    c.clearOutput()
    assert c.compileAndRun(path="script.al", data=code)
    assert (c.getOutput() or "").strip() == expected


def test_member_completion_after_untyped_receiver() -> None:
    c = _compiler()
    # Đầu ra thô của mô hình (H22, AppTask shop tier 30) đã làm sập vòng sinh có kiểm
    code = (
        "val customer = undefinedFn(1)\n"
        'val customerName = customer?.name ?: ""\n'
    )
    assert c.getCompletions(code, 2, 30) is not None
    assert c.getCompletions("val c = undefinedFn(1)\nval n = c.x ?: 1", 2, 11) is not None
