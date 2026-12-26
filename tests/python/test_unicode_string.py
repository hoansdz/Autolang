"""Chuỗi có dấu tiếng Việt: vị trí và độ dài đều tính theo ký tự, không theo byte."""

import autolang
import pytest


def _run(code: str) -> str:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errors: list[str] = []
    c.setOnError(lambda msg: errors.append(msg))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    c.compileAndRun(path="script.al", data=code)
    assert not c.hasCompilerError(), errors
    output = (c.getOutput() or "").replace("\r\n", "\n")
    assert not c.hasException(), output
    return output


CASES: dict[str, tuple[str, str]] = {
    "len": (
        """val s = "Đơn hàng"
println(s.length())
""",
        """8
""",
    ),
    "idx": (
        """val s = "Đơn hàng"
println(s[0])
println(s[1])
println(s[5])
""",
        """Đ
ơ
à
""",
    ),
    "charAt": (
        """val s = "Đơn hàng"
println(s.charAt(1))
""",
        """ơ
""",
    ),
    "get": (
        """val s = "Đơn hàng"
println(s.get(1))
""",
        """ơ
""",
    ),
    "indices": (
        """val s = "Đơn hàng"
var o = ""
for (i in 0..<s.length()) {
 o = s[i] + o
}
println(o)
""",
        """gnàh nơĐ
""",
    ),
    "reversed": (
        """val s = "Đơn hàng"
println(s.reversed())
""",
        """gnàh nơĐ
""",
    ),
    "toarr": (
        """val s = "Đơn hàng"
println(s.toCharArray().size())
""",
        """8
""",
    ),
    "indexof": (
        """val s = "Đơn hàng"
println(s.indexOf("h"))
println(s.lastIndexOf("n"))
""",
        """4
6
""",
    ),
    "substr": (
        """val s = "Đơn hàng"
println(s.substring(4))
println(s.substring(1, 3))
""",
        """hàng
ơn
""",
    ),
    "take": (
        """val s = "Đơn hàng"
println(s.take(3))
println(s.drop(4))
println(s.takeLast(3))
println(s.dropLast(5))
""",
        """Đơn
hàng
àng
Đơn
""",
    ),
    "pad": (
        """println("à".padStart(3, "*"))
println("à".padEnd(3, "*"))
""",
        """**à
à**
""",
    ),
    "up": (
        """println("đơn hàng ậ".uppercase())
println("ĐƠN HÀNG Ậ".lowercase())
""",
        """ĐƠN HÀNG Ậ
đơn hàng ậ
""",
    ),
    "cap": (
        """println("đơn".capitalize())
""",
        """Đơn
""",
    ),
    "repl": (
        """val s = "Đơn hàng"
println(s.replace("à", "a"))
""",
        """Đơn hang
""",
    ),
    "firstlast": (
        """val s = "Đơn hàng"
println(s.first())
println(s.last())
""",
        """Đ
g
""",
    ),
    "forc": (
        """var n = 0
for (c in "Đơn hàng") {
 n += 1
}
println(n)
""",
        """8
""",
    ),
    "mapc": (
        """val s = "Đơn hàng"
println(s.map { |c| c }.size())
""",
        """8
""",
    ),
    "starts": (
        """val s = "Đơn hàng"
println(s.startsWith("Đơn"))
println(s.endsWith("hàng"))
println(s.contains("ơn h"))
""",
        """true
true
true
""",
    ),
    "cmp": (
        """println("à" == "à")
println("Đ".compareTo("đ") == 0)
""",
        """true
false
""",
    ),
    "regex": (
        """val s = "Đơn hàng"
println(s.trim().isEmpty())
""",
        """false
""",
    ),
    "chr": (
        """val c: Char = 'đ'
println(c)
println(c.uppercase())
""",
        """đ
Đ
""",
    ),
    "find": (
        """val s = "Đơn hàng: số 5"
println(s.find("số"))
""",
        """10
""",
    ),
    "before": (
        """val s = "Đơn hàng: số 5"
println(s.substringBefore(":"))
println(s.substringAfter(": "))
""",
        """Đơn hàng
số 5
""",
    ),
    "beforeLast": (
        """val s = "Đơn hàng: số 5"
println(s.substringBeforeLast(" "))
println(s.substringAfterLast(" "))
""",
        """Đơn hàng: số
5
""",
    ),
    "combo": (
        """val s = "Đơn hàng: số 5"
println(s.substring(0, s.indexOf(":")))
""",
        """Đơn hàng
""",
    ),
    "idxFrom": (
        """val s = "Đơn hàng: số 5"
println(s.indexOf("n", 3))
""",
        """6
""",
    ),
    "replRange": (
        """val s = "Đơn hàng: số 5"
println(s.replaceRange(0, 3, "X"))
println(s.removeRange(0, 4))
""",
        """X hàng: số 5
hàng: số 5
""",
    ),
    "replFirst": (
        """val s = "Đơn hàng: số 5"
println(s.replaceFirst("n", "N"))
""",
        """ĐơN hàng: số 5
""",
    ),
    "chunk": (
        """println("đơnhàng".chunked(3))
""",
        """[đơn, hàn, g]
""",
    ),
    "wind": (
        """println("đơn".windowed(2))
""",
        """[đơ, ơn]
""",
    ),
    "sb": (
        """val b = StringBuilder("đơn")
b.append(" hàng")
println(b.length())
b.insert(1, "X")
println(b.toString())
println(b.indexOf("h"))
b.reverse()
println(b.toString())
""",
        """8
đXơn hàng
5
gnàh nơXđ
""",
    ),
    "sb2": (
        """val b = StringBuilder("đơn")
b.deleteAt(0)
println(b.toString())
b.setCharAt(0, 'ô')
println(b.toString())
println(b.substring(1))
""",
        """ơn
ôn
n
""",
    ),
    "splitv": (
        """println("áo;quần".split(";"))
println("a,b".split(","))
""",
        """[áo, quần]
[a, b]
""",
    ),
    "emoji": (
        """println("a😀b".length())
println("a😀b".reversed())
println("a😀b".substring(1, 2))
""",
        """3
b😀a
😀
""",
    ),
    "cmpv": (
        """val l = ["b", "a", "á"].sorted()
println(l)
""",
        """[a, b, á]
""",
    ),
    "foreach": (
        """var n = 0
"đơn".forEach { |c| n += 1 }
println(n)
""",
        """3
""",
    ),
    "forIndexed": (
        """var o = ""
for (i in "đơn".indices()) {
 o += i
}
println(o)
""",
        """012
""",
    ),
}

KNOWN_BUGS: dict[str, str] = {
    "indexof": "indexOf/lastIndexOf đếm theo byte",
    "find": "find đếm theo byte",
    "combo": "indexOf theo byte, substring theo ký tự",
    "idxFrom": "indexOf(startIndex) đếm theo byte",
    "forc": "for trên String lặp theo byte",
    "sb": "StringBuilder tính theo byte",
    "sb2": "StringBuilder tính theo byte",
}


@pytest.mark.parametrize(
    "name",
    [
        pytest.param(n, marks=pytest.mark.xfail(strict=True, reason=KNOWN_BUGS[n]))
        if n in KNOWN_BUGS
        else n
        for n in CASES
    ],
)
def test_unicode_string(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
