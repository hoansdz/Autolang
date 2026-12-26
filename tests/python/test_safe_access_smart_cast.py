"""Suy luận khác null từ truy cập an toàn: x?.f == giá_trị khác null thì x khác null."""

import autolang
import pytest

PRELUDE = '''class Owner(val name: String, val age: Int) {
    fun getAge(): Int = age
}
class Pet(val name: String, val ok: Bool, val n: Int, val note: String?, val owner: Owner?) {
    fun getN(): Int = n
    fun maybe(): Int? = null
}
class Box<T>(val item: T) {
    fun get(): T = item
}
fun getPet(id: String): Pet? {
    if (id == "x") { return null }
    return Pet("Bong", false, 3, "hen", Owner("Lan", 30))
}
fun maybeInt(): Int? = null
fun three(): Int = 3
val pet = getPet("a")
val gone = getPet("x")
val other: Int? = 3
val sure: Int = 3
val inferred = three()
val inferredNull = maybeInt()
'''


def _new_compiler() -> tuple[autolang.ACompiler, list[str]]:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    return c, errs


def _run(body: str) -> str:
    c, errs = _new_compiler()
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=PRELUDE + body))
    assert ran and not c.hasCompilerError() and not c.hasException(), errs
    return (c.getOutput() or "").replace("\r\n", "\n")


def _codes(body: str) -> list[str]:
    c, _ = _new_compiler()
    res = c.checkScript(PRELUDE + body)
    return [] if res["ok"] else [d["code"] for d in res["diagnostics"]]


# (điều kiện đúng với pet, sai với gone)
TRUE_CONDITIONS: list[str] = [
    "P?.ok == false",
    "false == P?.ok",
    "P?.n == 3",
    "P?.n == 3.0",
    'P?.name == "Bong"',
    "P?.note != null",
    "null != P?.note",
    "P?.getN() == 3",
    "P?.owner?.age == 30",
    "P?.owner?.getAge() == 30",
    "P?.name.isEmpty() == false",
    "P?.n == sure",
    "P?.n == inferred",
    "P?.n == three()",
    "P?.n == 1 + 2",
    "P?.ok == false && P.n > 1",
    "P?.n == sure && P.n > 1",
    "!(P?.ok != false)",
    "!(P?.note == null)",
]


@pytest.mark.parametrize("cond", TRUE_CONDITIONS)
def test_true_branch_is_non_null(cond: str) -> None:
    for name, expected in (("pet", "Bong\n"), ("gone", "khong\n")):
        c = cond.replace("P", name)
        body = f'if ({c}) {{ println({name}.name) }} else {{ println("khong") }}\n'
        assert _run(body) == expected, c


FALSE_CONDITIONS: list[str] = [
    "P?.ok != false",
    "false != P?.ok",
    "P?.note == null",
    "P?.n != sure",
    "P?.ok != false || P.n < 1",
]


@pytest.mark.parametrize("cond", FALSE_CONDITIONS)
def test_false_branch_and_guard_are_non_null(cond: str) -> None:
    for name, expected in (("pet", "Bong\n"), ("gone", "khong\n")):
        c = cond.replace("P", name)
        body = f'if ({c}) {{ println("khong") }} else {{ println({name}.name) }}\n'
        assert _run(body) == expected, c
        guard = (
            f"fun f({name}: Pet?): String {{\n"
            f'    if ({c}) {{ return "khong" }}\n'
            f"    return {name}.name\n}}\nprintln(f({name}))\n"
        )
        assert _run(guard) == expected, c


@pytest.mark.parametrize(
    "body",
    [
        # Nhánh mà pet vẫn có thể null
        "if (pet?.ok == false) { println(1) } else { println(pet.name) }",
        "if (pet?.ok != false) { println(pet.name) }",
        "if (pet?.note == null) { println(pet.name) }",
        "if (pet?.note != null) { println(1) } else { println(pet.name) }",
        "if (pet?.ok == false) { println(1) }\nprintln(pet.name)",
        # Vế kia có thể null
        "if (pet?.n == other) { println(pet.name) }",
        "if (pet?.n == inferredNull) { println(pet.name) }",
        "if (pet?.n == maybeInt()) { println(pet.name) }",
        "if (pet?.n == pet?.maybe()) { println(pet.name) }",
        "if (pet?.n == gone?.n) { println(pet.name) }",
        "if (pet?.n == Box<Int?>(null).get()) { println(pet.name) }",
        "if (pet?.n == Box<Int?>(null).item) { println(pet.name) }",
        "val xs: Array<Int?> = [null]\nif (pet?.n == xs[0]) { println(pet.name) }",
        "if (pet?.n == other && pet.n > 1) { println(1) }",
        # Hoặc: chỉ một vế nói về pet
        "if (pet?.ok == false || sure == 3) { println(pet.name) }",
        # Chỉ gốc của chuỗi được suy ra, không phải mắt xích giữa
        "if (pet?.owner?.age == 30) { println(pet.owner.name) }",
        # ?: đã thay null bằng giá trị
        "if ((pet?.n ?: 3) == 3) { println(pet.name) }",
    ],
)
def test_still_rejected(body: str) -> None:
    assert "NULLABLE_NOT_CHECKED" in _codes(body + "\n"), body


def test_generic_type_argument_decides() -> None:
    fn = (
        "fun <T> same(p: Pet?, v: T): String {\n"
        '    if (p?.n == v) { return p.name }\n    return "khong"\n}\n'
    )
    assert _run(fn + "println(same<Int>(pet, 3))\nprintln(same<Int>(gone, 3))\n") == (
        "Bong\nkhong\n"
    )
    assert _codes(fn + "println(same<Int?>(gone, null))\n")


def test_member_of_another_instance_is_not_narrowed() -> None:
    cls = "class Cage(val pet: Pet?)\nval a = Cage(pet)\nval b = Cage(gone)\n"
    body = "if (a.pet?.ok == false) { println(b.pet.name) }\n"
    assert "NULLABLE_NOT_CHECKED" in _codes(cls + body)
    body = "if (a.pet?.n == sure) { println(b.pet.name) }\n"
    assert "NULLABLE_NOT_CHECKED" in _codes(cls + body)
    body = "if (a.pet?.n == sure && b.pet.n == 3) { println(1) }\n"
    assert "NULLABLE_NOT_CHECKED" in _codes(cls + body)


def test_while_and_when() -> None:
    loop = (
        "var p = getPet(\"a\")\nvar i = 0\n"
        "while (p?.n == sure && i < 2) {\n    println(p.name)\n    i = i + 1\n}\n"
    )
    assert _run(loop) == "Bong\nBong\n"
    ends = (
        'fun f(): Int {\n    var p = getPet("a")\n    var count = 0\n'
        '    while (p?.ok == false) {\n        count = count + p.n\n        p = getPet("x")\n    }\n'
        "    return count\n}\nprintln(f())\n"
    )
    assert _run(ends) == "3\n"
    when = (
        "val r = when {\n    gone?.ok == false -> gone.name\n"
        '    pet?.ok == false -> pet.name\n    else -> "khong"\n}\nprintln(r)\n'
    )
    assert _run(when) == "Bong\n"


def test_reassigned_variable_loses_the_guarantee() -> None:
    plain = (
        'fun f(): String {\n    var p = getPet("a")\n    if (COND) {\n'
        '        p = getPet("x")\n        return p.name\n    }\n    return ""\n}\n'
    )
    # Phải giống hệt cách viết p != null
    base = _codes(plain.replace("COND", "p != null"))
    assert _codes(plain.replace("COND", "p?.ok == false")) == base


def test_type_of_and_scope_at_see_the_guarantee() -> None:
    c, _ = _new_compiler()
    for cond in ("p?.ok == false", "p?.n == k"):
        code = PRELUDE + f"fun f(p: Pet?, k: Int) {{\n if ({cond}) {{\n  val z = p\n }}\n}}\n"
        line = code[: code.index("val z = p")].count("\n") + 1
        info = c.typeOf(code, line, 11)
        assert info is not None and info["name"] == "Pet" and not info["nullable"], cond
        code = code.replace("if (", "while (")
        info = c.typeOf(code, line, 11)
        assert info is not None and info["name"] == "Pet" and not info["nullable"], cond
