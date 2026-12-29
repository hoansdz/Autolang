"""Biến khai báo trong nhánh `when` phải nằm trong phạm vi của nhánh đó (scopeAt, gợi ý mã), giống nhánh `if`.

Đầu ra thật của mô hình (AdaAI, bộ đề U3, wr_09_t30) viết `val target = ...` trong `else -> { ... }` của
`when` rồi gõ sai thuộc tính `target?.releaseNote ?: ""`. getCompletions sau `target?.` trả danh sách rỗng
vì bộ thu phạm vi không đi vào nhánh `when`, nên vòng sinh có kiểm không giới hạn được tên thuộc tính.
"""

import autolang
import pytest

DECLS: str = 'class P { val id: String = "a"; val keeperId: String = "k" }\nval n = 1\n'

WRAPS: dict[str, tuple[str, str]] = {
    "if": ("if (n == 0) {\n", "    "),
    "when-branch": ("when {\n    n == 0 -> {\n", "        "),
    "when-else": ('when {\n    n == 0 -> println("x")\n    else -> {\n', "        "),
    "when-subject": ("when (n) {\n    0 -> {\n", "        "),
}


def _compiler() -> autolang.ACompiler:
    c: autolang.ACompiler = autolang.ACompiler()
    c.setOnError(lambda msg: None)
    return c


@pytest.mark.parametrize("wrap", sorted(WRAPS))
def test_scope_at_sees_branch_local(wrap: str) -> None:
    pre, ind = WRAPS[wrap]
    code: str = DECLS + pre + ind + "val t: P? = P()\n" + ind + "println(t)\n"
    line: int = code.split("\n").index(ind + "println(t)") + 1
    names: list[str] = [v["name"] for v in _compiler().scopeAt(code, line, len(ind) + 1)]
    assert "t" in names, names


def test_branch_local_not_visible_in_other_branch() -> None:
    code: str = (
        DECLS
        + "when {\n    n == 0 -> {\n        val t = P()\n        println(t)\n    }\n"
        + "    else -> {\n        val u = P()\n        println(u)\n    }\n}\n"
    )
    names: list[str] = [v["name"] for v in _compiler().scopeAt(code, 10, 9)]
    assert "u" in names and "t" not in names, names


@pytest.mark.parametrize("wrap", sorted(WRAPS))
@pytest.mark.parametrize("tail", ["", "penId", 'penId ?: ""', 'penId ?: ""\n'])
def test_member_completions_after_unknown_member(wrap: str, tail: str) -> None:
    pre, ind = WRAPS[wrap]
    code: str = DECLS + pre + ind + "val t: P? = P()\n" + ind + "val z = t?." + tail
    lines: list[str] = code.split("\n")
    line: int = next(i for i, text in enumerate(lines) if "t?." in text) + 1
    col: int = lines[line - 1].index("t?.") + 4
    labels: set[str] = {item["label"] for item in _compiler().getCompletions(code, line, col)}
    assert labels == {"id", "keeperId"}, sorted(labels)
