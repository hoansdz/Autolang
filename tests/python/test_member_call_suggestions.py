"""Gọi hàm không có qua lớp hoặc đối tượng: gợi ý chỉ gồm thứ cách truy cập đó gọi được.

Trước đây `Customers.getCustomer(...)` gợi ý đầu tiên là `Customers` (hàm khởi tạo), nên bên dùng gợi ý
để giới hạn tên coi danh sách là thiếu và bỏ giới hạn. Sau `Lớp.` chỉ gọi được hàm tĩnh.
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


DECLS: str = (
    "class Repo {\n"
    '    val label: String = "r"\n'
    "    static fun listItems(): Array<Int> { return [1] }\n"
    "    static fun searchItems(q: String): Array<Int> { return [2] }\n"
    "    fun getItem(id: Int): Int { return id }\n"
    "}\n"
)


def _suggestions(call: str) -> list[str]:
    res = _compiler().checkScript(DECLS + call)
    hits = [d for d in res["diagnostics"] if d["code"] == "OVERLOAD_NOT_FOUND"]
    assert hits, res["diagnostics"]
    return list(hits[-1]["suggestions"])


@pytest.mark.parametrize("op", [".", "?."])
def test_static_access_suggests_static_functions_only(op: str) -> None:
    s = _suggestions(f"val x = Repo{op}getItems(1)\n")
    assert "listItems" in s
    assert s[0] in {"listItems", "searchItems"}
    for bad in ("Repo", "getItem", "label"):
        assert bad not in s


def test_instance_access_never_suggests_constructor() -> None:
    s = _suggestions("val r = Repo()\nval x = r.getItems(1)\n")
    assert "getItem" in s
    assert "Repo" not in s
