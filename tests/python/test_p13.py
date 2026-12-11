import ast
import os
import pytest

import autolang


def _is_safe_helper_expr(node: ast.AST, known_names: set[str]) -> bool:
    """Chi chap nhan bieu thuc du lieu thuan khong tac dung phu khi nap hang helper."""
    if isinstance(node, ast.Constant):
        return isinstance(node.value, (str, int, float, bool, type(None)))
    if isinstance(node, ast.Name):
        return node.id in known_names
    if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.Add, ast.Mult, ast.BitOr)):
        return _is_safe_helper_expr(node.left, known_names) and _is_safe_helper_expr(node.right, known_names)
    if isinstance(node, ast.JoinedStr):
        return all(_is_safe_helper_expr(v, known_names) for v in node.values)
    if isinstance(node, ast.FormattedValue):
        return _is_safe_helper_expr(node.value, known_names)
    if isinstance(node, (ast.Tuple, ast.List, ast.Set)):
        return all(_is_safe_helper_expr(elt, known_names) for elt in node.elts)
    if isinstance(node, ast.Starred):
        return _is_safe_helper_expr(node.value, known_names)
    if isinstance(node, ast.Call):
        if isinstance(node.func, ast.Name) and node.func.id in ("_j", "chr", "frozenset", "set", "tuple", "list"):
            return all(_is_safe_helper_expr(a, known_names) for a in node.args) and all(
                _is_safe_helper_expr(k.value, known_names) for k in node.keywords
            )
    return False


def _load_adaai_probe_cases(max_cases: int = 0) -> list[tuple[str, str]]:
    """Doc va trich xuat cac ca test tu D:\\code\\AdaAI\\tests\\fast\\test_constraint_probe_bugs.py (chi doc)."""
    probe_path = r"D:\code\AdaAI\tests\fast\test_constraint_probe_bugs.py"
    if not os.path.exists(probe_path):
        return []

    with open(probe_path, "r", encoding="utf-8") as f:
        content = f.read()

    tree = ast.parse(content)
    NL = chr(10)
    BS = chr(92)

    def _j(*lines: str) -> str:
        return NL.join(lines) + NL

    ns: dict[str, object] = {"NL": NL, "BS": BS, "_j": _j}
    collected: list[tuple[str, str]] = []
    seen_names: set[str] = set()

    for node in tree.body:
        target_name = None
        val_node = None
        if isinstance(node, ast.Assign):
            for target in node.targets:
                if isinstance(target, ast.Name):
                    target_name = target.id
                    val_node = node.value
        elif isinstance(node, ast.AnnAssign):
            if isinstance(node.target, ast.Name):
                target_name = node.target.id
                val_node = node.value

        if target_name and val_node:
            if target_name.startswith("_D") and (target_name.endswith("_ACC") or target_name.endswith("_REJ")):
                expr = ast.Expression(body=val_node)
                val = eval(compile(expr, filename="<ast>", mode="eval"), ns)
                ns[target_name] = val
                for item in val:
                    if isinstance(item, tuple) and len(item) >= 2 and item[0] not in seen_names:
                        seen_names.add(item[0])
                        collected.append(item)
            elif target_name != "_j" and _is_safe_helper_expr(val_node, set(ns)):
                expr = ast.Expression(body=val_node)
                val = eval(compile(expr, filename="<ast>", mode="eval"), ns)
                ns[target_name] = val

    if max_cases and len(collected) > max_cases:
        # Lay deu ca ACC va REJ
        return collected[:max_cases]
    return collected


def test_acceptance_1_check_script():
    """Ca nghiem thu 1: checkScript trỏ đúng token lỗi và trả về TYPE_MISMATCH."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    code = "val a: Int = 1\nval b: String = a\n"
    res = c.checkScript(code)

    assert not res["ok"], "Script phải báo lỗi"
    assert len(res["diagnostics"]) >= 1, "Phải có ít nhất 1 chẩn đoán"

    d = res["diagnostics"][0]
    assert d["line"] == 2, f"Line phải là 2, nhưng nhận {d['line']}"
    assert d["col"] == 17, f"Col phải là 17 (trỏ vào 'a'), nhưng nhận {d['col']}"
    assert d["code"] == "TYPE_MISMATCH", f"Code phải là TYPE_MISMATCH, nhưng nhận {d['code']}"

    # Gọi qua cấp module
    mod_res = autolang.checkScript(code)
    assert not mod_res["ok"]
    assert mod_res["diagnostics"][0]["col"] == 17


def test_acceptance_2_get_script_symbols():
    """Ca nghiem thu 2: getScriptSymbols trích xuất generic của method, returnType kiểu suy."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    code = 'class A { fun <T> m(x: T): T = x }\nfun g(): Int = 1\nfun h() = "a"\n'
    sym = c.getScriptSymbols(code)

    assert sym is not None, "getScriptSymbols không được trả về None"

    # Lớp A với hàm m mang generics=[T]
    classes = sym.get("classes", [])
    found_a = False
    for cls in classes:
        if cls.get("name") == "A":
            found_a = True
            funcs = cls.get("functions", {})
            assert "m" in funcs, "Lớp A phải có hàm m"
            m_overloads = funcs["m"]
            assert len(m_overloads) >= 1
            m = m_overloads[0]
            assert "generics" in m, "Hàm m phải có trường generics"
            assert len(m["generics"]) == 1, "Hàm m phải có 1 tham số generic"
            assert m["generics"][0]["name"] == "T", f"Generic param phải là T, nhưng nhận {m['generics'][0]['name']}"
    assert found_a, "Phải tìm thấy lớp A"

    # Hàm g có returnType Int, hàm h có returnType String (kiểu suy)
    functions = sym.get("functions", [])
    func_map = {f.get("name"): f for f in functions}
    assert "g" in func_map, "Phải có hàm g"
    assert func_map["g"]["returnType"]["name"] == "Int", f"g returnType phải là Int, nhưng nhận {func_map['g']['returnType']['name']}"

    assert "h" in func_map, "Phải có hàm h"
    assert func_map["h"]["returnType"]["name"] == "String", f"h returnType phải là String, nhưng nhận {func_map['h']['returnType']['name']}"

    # Gọi qua cấp module
    mod_sym = autolang.getScriptSymbols(code)
    assert mod_sym is not None
    assert len(mod_sym.get("classes", [])) == len(sym.get("classes", []))


def test_acceptance_3_type_of():
    """Ca nghiem thu 3: typeOf đúng cho biểu thức kết thúc ngay trước (line, col)."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. listOf(1).map { it } -> List<Int> hoặc Array<Int>
    code1 = "listOf(1).map { it }"
    t1 = c.typeOf(code1, 1, 20)
    assert t1 is not None, "typeOf cho listOf(1).map { it } không được trả về None"
    assert t1["name"] in ("List", "Array"), f"Expected List or Array, got {t1['name']}"
    assert len(t1.get("inputs", [])) >= 1, "Phải có generic input"
    assert t1["inputs"][0]["name"] == "Int", f"Generic input phải là Int, got {t1['inputs'][0]['name']}"

    # 2. val n = 1 as Int?\nn -> Int?
    code2 = "val n = 1 as Int?\nn"
    t2 = c.typeOf(code2, 2, 1)
    assert t2 is not None, "typeOf cho n không được trả về None"
    assert t2["name"] == "Int", f"Expected Int, got {t2['name']}"
    assert t2["nullable"] is True, f"Expected nullable=True, got {t2['nullable']}"

    # Gọi qua cấp module
    mod_t2 = autolang.typeOf(code2, 2, 1)
    assert mod_t2 is not None
    assert mod_t2["name"] == "Int" and mod_t2["nullable"] is True


def test_error_locations_5_types():
    """Kiem tra vị trí lỗi (col bắt đầu từ 1, trỏ đúng token lỗi) cho 5 loại lỗi trong đặc tả."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Sai kiểu khi gán: val a: Int = 1\nval b: String = a\n
    res1 = c.checkScript("val a: Int = 1\nval b: String = a\n")
    assert not res1["ok"]
    assert len(res1["diagnostics"]) >= 1
    d1 = res1["diagnostics"][0]
    assert d1["line"] == 2
    assert d1["col"] == 17  # trỏ đúng vào 'a'
    assert d1["code"] == "TYPE_MISMATCH"

    # 2. Tên không tồn tại: val x = undefinedVar\n
    res2 = c.checkScript("val x = undefinedVar\n")
    assert not res2["ok"]
    assert len(res2["diagnostics"]) >= 1
    d2 = res2["diagnostics"][0]
    assert d2["line"] == 1
    assert d2["col"] == 9  # trỏ đúng vào 'undefinedVar'
    assert d2["code"] == "UNRESOLVED_NAME"

    # 3. Không suy được tham số kiểu generic: val f = { x -> x }\n
    res3 = c.checkScript("val f = { x -> x }\n")
    assert not res3["ok"]
    assert len(res3["diagnostics"]) >= 1
    d3 = res3["diagnostics"][0]
    assert d3["line"] == 1
    assert d3["col"] == 11  # trỏ đúng vào 'x'
    assert d3["code"] == "CANNOT_INFER_TYPE_PARAM"

    # 4. Dùng nullable chưa kiểm: var s: String? = null\nval l = s.length\n
    res4 = c.checkScript("var s: String? = null\nval l = s.length\n")
    assert not res4["ok"]
    assert len(res4["diagnostics"]) >= 1
    d4 = res4["diagnostics"][0]
    assert d4["line"] == 2
    assert d4["col"] == 9  # trỏ đúng vào 's'
    assert d4["code"] == "NULLABLE_NOT_CHECKED"

    # 5. Lambda sai số tham số: val f: (Int) -> Int = { a, b -> a + b }\n
    res5 = c.checkScript("val f: (Int) -> Int = { a, b -> a + b }\n")
    assert not res5["ok"]
    assert len(res5["diagnostics"]) >= 1
    d5 = res5["diagnostics"][0]
    assert d5["line"] == 1
    assert 23 <= d5["col"] <= 25  # trỏ vào '{' hoặc 'a, b'
    assert d5["code"] == "TYPE_MISMATCH"


def test_cross_check_with_compile_on_adaai_cases():
    """Doi chieu checkScript va compile tren TOAN BO ca lay tu test_constraint_probe_bugs.py (max_cases=0) voi compiler moi."""
    cases = _load_adaai_probe_cases(max_cases=0)
    assert len(cases) >= 200, f"Phải đối chiếu trên ít nhất 200 đoạn mã, nhưng chỉ tìm thấy {len(cases)}"

    matched = 0
    mismatched = 0
    compile_ok_count = 0
    compile_fail_count = 0
    mismatch_details = []

    for name, code in cases:
        # Đường 1: compile voi compiler moi
        err_fired = False
        def on_err(msg):
            nonlocal err_fired
            err_fired = True

        c_comp = autolang.ACompiler()
        c_comp.setOnError(on_err)
        comp_res = c_comp.compile("probe.al", code)
        compile_ok = bool(comp_res) and (not err_fired) and (not c_comp.hasException())
        if compile_ok:
            compile_ok_count += 1
        else:
            compile_fail_count += 1

        # Đường 2: checkScript voi compiler moi
        c_chk = autolang.ACompiler()
        res_check = c_chk.checkScript(code)
        check_ok = res_check.get("ok", False)

        if compile_ok == check_ok:
            matched += 1
        else:
            mismatched += 1
            mismatch_details.append((name, compile_ok, check_ok))

    print(f"\nP13 Kết quả đối chiếu checkScript vs compile (compiler mới) trên {len(cases)} ca:")
    print(f"  Số ca hợp lệ (compile_ok): {compile_ok_count}")
    print(f"  Số ca lỗi (compile_fail): {compile_fail_count}")
    print(f"  Số khớp: {matched}/{len(cases)}")
    print(f"  Số lệch: {mismatched}/{len(cases)}")

    assert compile_ok_count > 0, "Phải có ca compile hợp lệ (> 0)"
    assert compile_fail_count > 0, "Phải có ca compile lỗi (> 0)"
    if mismatch_details:
        print("  Chi tiết 5 ca lệch đầu tiên:")
        for name, comp, chk in mismatch_details[:5]:
            print(f"    - {name}: compile={comp}, checkScript={chk}")

    assert mismatched == 0, f"checkScript và compile phải cho cùng kết quả trên mọi ca, nhưng lệch {mismatched} ca"


def test_cross_check_with_compile_reused_compiler():
    """Doi chieu checkScript va compile tren cung 1 compiler tai su dung (refresh)."""
    cases = _load_adaai_probe_cases(max_cases=0)
    assert len(cases) >= 200

    matched = 0
    mismatched = 0
    compile_ok_count = 0
    compile_fail_count = 0
    mismatch_details = []

    c = autolang.ACompiler()

    for name, code in cases:
        # Đường 1: compile
        err_fired = False
        def on_err(msg):
            nonlocal err_fired
            err_fired = True

        c.refresh()
        c.setOnError(on_err)
        comp_res = c.compile("probe.al", code)
        compile_ok = bool(comp_res) and (not err_fired) and (not c.hasException())
        if compile_ok:
            compile_ok_count += 1
        else:
            compile_fail_count += 1

        # Đường 2: checkScript
        res_check = c.checkScript(code)
        check_ok = res_check.get("ok", False)

        if compile_ok == check_ok:
            matched += 1
        else:
            mismatched += 1
            mismatch_details.append((name, compile_ok, check_ok))

    print(f"\nP13 Kết quả đối chiếu checkScript vs compile (tái sử dụng compiler) trên {len(cases)} ca:")
    print(f"  Số ca hợp lệ (compile_ok): {compile_ok_count}")
    print(f"  Số ca lỗi (compile_fail): {compile_fail_count}")
    print(f"  Số khớp: {matched}/{len(cases)}")
    print(f"  Số lệch: {mismatched}/{len(cases)}")

    assert compile_ok_count > 0, "Phải có ca compile hợp lệ (> 0)"
    assert compile_fail_count > 0, "Phải có ca compile lỗi (> 0)"
    assert mismatched == 0, f"checkScript và compile phải khớp trên cùng compiler, nhưng lệch {mismatched} ca"


def test_regression_refresh_p13():
    """Kiem tra refresh() khong lam hong checkScript, getScriptSymbols, typeOf."""
    c = autolang.ACompiler()
    c.refresh()

    # 1. checkScript sau khi refresh tren compiler moi
    valid_code = "val a = 1\nprintln(a)\n"
    res = c.checkScript(valid_code)
    assert res["ok"] is True, f"checkScript sau refresh phải ok=True nhưng nhận: {res}"
    assert len(res["diagnostics"]) == 0, f"checkScript sau refresh không được có diagnostics: {res['diagnostics']}"

    # 2. typeOf sau khi refresh
    t = c.typeOf(valid_code, 1, 5)
    assert t is not None, "typeOf sau refresh phải trả về kiểu của 'a', không được trả None"
    assert t.get("name") == "Int", f"typeOf phải là Int nhưng nhận {t}"

    # 3. getScriptSymbols sau khi refresh
    syms = c.getScriptSymbols(valid_code)
    assert syms is not None, "getScriptSymbols sau refresh không được trả None"
    assert len(syms.get("globals", [])) >= 1, "getScriptSymbols phải chứa biến toàn cục 'a'"

    # 4. 2000 lời gọi liên tiếp trên một compiler đan xen compile/refresh/checkScript
    mix_cases = [
        ("val x = 1\nprintln(x)\n", True),
        ("val a: Int = \"str\"\n", False),
        ("fun add(x: Int, y: Int) = x + y\nprintln(add(2, 3))\n", True),
        ("val bad = = =\n", False),
    ]

    c_loop = autolang.ACompiler()
    for i in range(2000):
        code, exp_ok = mix_cases[i % len(mix_cases)]
        if i % 3 == 0:
            c_loop.refresh()
        elif i % 3 == 1:
            c_loop.setOnError(lambda msg: None)
            c_loop.compile("loop.al", code)
        res_loop = c_loop.checkScript(code)
        assert res_loop["ok"] == exp_ok, f"Lần gọi {i} thất bại: kỳ vọng {exp_ok}, nhận {res_loop['ok']}"


def test_regression_syntax_token_columns():
    """Kiem tra loi SYNTAX trỏ dung token, khong tro dau dong (col > 1)."""
    c = autolang.ACompiler()

    # Ca a: "val x = \n" trỏ sau = hoặc tại =
    res_a = c.checkScript("val x = \n")
    assert not res_a["ok"]
    assert len(res_a["diagnostics"]) >= 1
    d_a = res_a["diagnostics"][0]
    assert d_a["line"] == 1
    assert d_a["col"] >= 7, f"Ca a: col phải >= 7 (trỏ '=' hoặc sau '='), nhưng nhận {d_a['col']}"

    # Ca b: "val a = (1 + \n" trỏ toán tử +
    res_b = c.checkScript("val a = (1 + \n")
    assert not res_b["ok"]
    assert len(res_b["diagnostics"]) >= 1
    d_b = res_b["diagnostics"][0]
    assert d_b["line"] == 1
    assert d_b["col"] >= 10, f"Ca b: col phải >= 10 (trỏ '+'), nhưng nhận {d_b['col']}"

    # Ca c: "fun f( {}\n" trỏ {
    res_c = c.checkScript("fun f( {}\n")
    assert not res_c["ok"]
    assert len(res_c["diagnostics"]) >= 1
    d_c = res_c["diagnostics"][0]
    assert d_c["line"] == 1
    assert d_c["col"] == 8, f"Ca c: col phải == 8 (trỏ '{{'), nhưng nhận {d_c['col']}"

    # Ca d: "val a = 1\nval a = 2\n" trỏ 'a' dòng 2
    res_d = c.checkScript("val a = 1\nval a = 2\n")
    assert not res_d["ok"]
    assert len(res_d["diagnostics"]) >= 1
    d_d = res_d["diagnostics"][0]
    assert d_d["line"] == 2, f"Ca d: line phải là 2, nhưng nhận {d_d['line']}"
    assert d_d["col"] == 5, f"Ca d: col phải == 5 (trỏ 'a'), nhưng nhận {d_d['col']}"


def test_regression_multiple_errors_recovery():
    """Kiem tra compiler phuc hoi qua cac cau lenh va tra toan bo loi theo thu tu dong."""
    c = autolang.ACompiler()

    # Ca 1: 3 câu lệnh lỗi -> trả đúng 3 chẩn đoán theo thứ tự dòng 1, 2, 3
    code1 = "val a: Int = \"x\"\nval b: Int = \"y\"\nprintln(q)\n"
    res1 = c.checkScript(code1)
    assert not res1["ok"]
    diags1 = res1["diagnostics"]
    assert len(diags1) == 3, f"Kỳ vọng 3 diagnostics nhưng nhận {len(diags1)}: {diags1}"
    assert diags1[0]["line"] == 1 and diags1[0]["code"] == "TYPE_MISMATCH"
    assert diags1[1]["line"] == 2 and diags1[1]["code"] == "TYPE_MISMATCH"
    assert diags1[2]["line"] == 3 and diags1[2]["code"] == "UNRESOLVED_NAME"

    # Ca 2: 2 câu lệnh lỗi -> trả đúng 2 chẩn đoán dòng 1, 2
    code2 = "val a: Int = \"x\"\nval b: Int = \"y\"\n"
    res2 = c.checkScript(code2)
    assert not res2["ok"]
    diags2 = res2["diagnostics"]
    assert len(diags2) == 2, f"Kỳ vọng 2 diagnostics nhưng nhận {len(diags2)}: {diags2}"
    assert diags2[0]["line"] == 1 and diags2[0]["code"] == "TYPE_MISMATCH"
    assert diags2[1]["line"] == 2 and diags2[1]["code"] == "TYPE_MISMATCH"


def test_regression_cannot_infer_type_param():
    """Kiem tra ma CANNOT_INFER_TYPE_PARAM khi tham so kieu khong suy duoc tu doi so."""
    c = autolang.ACompiler()

    # Generic function: fun <T> g(x: Int) = 1; g(1)
    code_func = "fun <T> g(x: Int) = 1\ng(1)\n"
    res_f = c.checkScript(code_func)
    assert not res_f["ok"]
    assert len(res_f["diagnostics"]) >= 1
    d_f = res_f["diagnostics"][0]
    assert d_f["code"] == "CANNOT_INFER_TYPE_PARAM", f"Kỳ vọng CANNOT_INFER_TYPE_PARAM nhưng nhận {d_f['code']}"
    assert d_f["line"] == 2
    assert d_f["col"] == 1, f"Col phải trỏ vào 'g' (col 1) nhưng nhận {d_f['col']}"

    # Generic class: class B<T>(val v: Int); B(1)
    code_class = "class B<T>(val v: Int)\nB(1)\n"
    res_c = c.checkScript(code_class)
    assert not res_c["ok"]
    assert len(res_c["diagnostics"]) >= 1
    d_c = res_c["diagnostics"][0]
    assert d_c["code"] == "CANNOT_INFER_TYPE_PARAM", f"Kỳ vọng CANNOT_INFER_TYPE_PARAM nhưng nhận {d_c['code']}"
    assert d_c["line"] == 2
    assert d_c["col"] == 1, f"Col phải trỏ vào 'B' (col 1) nhưng nhận {d_c['col']}"


def test_compiler_state_isolation():
    """Kiem tra checkScript, getScriptSymbols, typeOf khong lam hong trang thai compiler."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Chay checkScript loi cu phap
    c.checkScript("val x = = = 123 +++")

    # 2. Chay checkScript khong loi
    res_ok = c.checkScript("val x = 1\nprintln(x)\n")
    assert res_ok["ok"]

    # 3. Chay getScriptSymbols tren ma loi
    bad_sym = c.getScriptSymbols("class ??? {")
    assert bad_sym is None

    # 4. Chay compileAndRun binh thuong
    c.refresh()
    c.clearOutput()
    run_ok = c.compileAndRun("test.al", "val a = 10\nval b = 20\nprintln(a + b)\n")
    assert run_ok, "compileAndRun phải thành công sau các lời gọi ngữ nghĩa"
    assert "30" in c.getOutput(), f"Output phải chứa 30, got: {c.getOutput()}"


def test_regression_closure_unresolved_symbol_no_segfault():
    """Kiem tra cac ca bien dich/kiem tra closure chua ten chua khai bao khong gay segfault."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Cac ca loi cu phap / unresolved name trong closure (phai bao loi, khong sap)
    error_cases = [
        "run { qq }",
        "run { qq + 1 }",
        "listOf(1).map { qq }",
        "repeat(2) { qq }",
        "val f = { qq }",
        "fun g(): Int = run { qq }",
    ]

    for code in error_cases:
        c.refresh()
        c.clearOutput()
        ok = c.compile("probe.al", code)
        assert not ok, f"compile phai bao loi (tra ve False) cho ca: {code}"

        chk = c.checkScript(code)
        assert not chk["ok"], f"checkScript phai bao loi (ok == False) cho ca: {code}"
        assert len(chk["diagnostics"]) >= 1, f"checkScript phai co diagnostics cho ca: {code}"

    # 2. Cac ca hop le van chay dung
    c.refresh()
    c.clearOutput()
    valid_ok1 = c.compileAndRun("test_run.al", "println(run { 1 + 2 })")
    assert valid_ok1, "compileAndRun phai thanh cong cho println(run { 1 + 2 })"
    assert c.getOutput().strip() == "3", f"Output ky vong '3' nhung nhan: {c.getOutput()}"

    c.refresh()
    c.clearOutput()
    valid_ok2 = c.compileAndRun("test_map.al", "listOf(1, 2).map { it * 2 }")
    assert valid_ok2, "compileAndRun phai thanh cong cho listOf(1, 2).map { it * 2 }"


def test_p13_typeof_positions_and_generics():
    """Kiem tra typeOf theo dung vi tri ket thuc va dung kieu sau thay tham so generic."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. listOf(1).map { it }: cot 21 (sau '}'), cot 20 (-> Array/List<Int>), cot 19 (sau 'it' -> Int)
    code_map = "listOf(1).map { it }"
    t_map_21 = c.typeOf(code_map, 1, 21)
    assert t_map_21 is not None, "cot 21 cua listOf(1).map { it } khong duoc None"
    assert t_map_21["name"] in ("Array", "List"), f"cot 21 ky vong Array/List, nhan {t_map_21}"
    assert len(t_map_21.get("inputs", [])) >= 1 and t_map_21["inputs"][0]["name"] == "Int", (
        f"cot 21 ky vong generic Int, nhan {t_map_21}"
    )

    t_map_20 = c.typeOf(code_map, 1, 20)
    assert t_map_20 is not None, "cot 20 cua listOf(1).map { it } khong duoc None"
    assert t_map_20["name"] in ("Array", "List"), f"cot 20 ky vong Array/List, nhan {t_map_20}"
    assert len(t_map_20.get("inputs", [])) >= 1 and t_map_20["inputs"][0]["name"] == "Int", (
        f"cot 20 ky vong generic Int, nhan {t_map_20}"
    )

    t_map_19 = c.typeOf(code_map, 1, 19)
    assert t_map_19 is not None and t_map_19["name"] == "Int" and t_map_19["nullable"] is False, (
        f"cot 19 sau 'it' ky vong Int, nhan {t_map_19}"
    )

    # 2. val a = 1\nprintln(a)\n: (1, 10) -> Int; (2, 10) -> Int
    code_a = "val a = 1\nprintln(a)\n"
    t_a_1 = c.typeOf(code_a, 1, 10)
    assert t_a_1 is not None and t_a_1["name"] == "Int", f"(1, 10) ky vong Int, nhan {t_a_1}"
    t_a_2 = c.typeOf(code_a, 2, 10)
    assert t_a_2 is not None and t_a_2["name"] == "Int", f"(2, 10) ky vong Int, nhan {t_a_2}"

    # 3. val s = "ab"\ns.length: (2, 9) -> Int; (2, 2) -> String
    code_s = 'val s = "ab"\ns.length'
    t_s_9 = c.typeOf(code_s, 2, 9)
    assert t_s_9 is not None and t_s_9["name"] == "Int", f"(2, 9) ky vong Int, nhan {t_s_9}"
    t_s_2 = c.typeOf(code_s, 2, 2)
    assert t_s_2 is not None and t_s_2["name"] == "String", f"(2, 2) ky vong String, nhan {t_s_2}"

    # 4. val n = 1 as Int?\nn: (2, 2) -> Int?
    code_n = "val n = 1 as Int?\nn"
    t_n_2 = c.typeOf(code_n, 2, 2)
    assert t_n_2 is not None and t_n_2["name"] == "Int" and t_n_2["nullable"] is True, (
        f"(2, 2) ky vong Int?, nhan {t_n_2}"
    )

    # 5. fun <T> id(x: T): T = x\nid("q"): (2, 8) -> String
    code_id = 'fun <T> id(x: T): T = x\nid("q")'
    t_id = c.typeOf(code_id, 2, 8)
    assert t_id is not None and t_id["name"] == "String", f"(2, 8) ky vong String, nhan {t_id}"

    # 6. Con tro o khoang trang giua khong co bieu thuc ket thuc -> None
    t_ws = c.typeOf("val a = 1", 1, 8)
    assert t_ws is None, f"val a = 1 tai (1, 8) ky vong None, nhan {t_ws}"

    # 7. Ma co loi kieu o dong khac khong lam sap; tra kieu hoac None
    code_err = 'val a = 1\nval bad: Int = "str"\nprintln(a)\n'
    t_err_ok = c.typeOf(code_err, 1, 10)
    assert t_err_ok is None or t_err_ok["name"] == "Int", f"Dong hop le bi anh huong bat thuong: {t_err_ok}"
    t_err_bad = c.typeOf(code_err, 2, 16)
    assert t_err_bad is None or isinstance(t_err_bad, dict), f"Dong loi khong duoc sap: {t_err_bad}"
    t_err_after = c.typeOf(code_err, 3, 10)
    assert t_err_after is None or t_err_after["name"] == "Int", f"Dong sau loi bat thuong: {t_err_after}"


def test_p13b_check_script_silent(capsys):
    """Bổ sung P13: checkScript không được in bất kỳ thứ gì ra stdout/stderr."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    code_err = "val a: Int = 1\nval b: String = a\n"
    res = c.checkScript(code_err)
    captured = capsys.readouterr()
    assert captured.out == "", f"checkScript in ra stdout: {captured.out}"
    assert captured.err == "", f"checkScript in ra stderr: {captured.err}"
    assert not res["ok"]
    assert len(res["diagnostics"]) >= 1

    # Gọi qua module
    mod_res = autolang.checkScript(code_err)
    captured = capsys.readouterr()
    assert captured.out == "", f"autolang.checkScript in ra stdout: {captured.out}"
    assert captured.err == "", f"autolang.checkScript in ra stderr: {captured.err}"
    assert not mod_res["ok"]


def test_p13b_type_of_loop_variables():
    """Bổ sung P13b: typeOf phải đúng cho biến lặp qua g(), a.xs, listOf<Int?>, vòng lồng, destructuring Map."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Ca của Claude: fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) { val y = x }\n tai (2, 32)
    code_g = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) { val y = x }\n"
    t_g_32 = c.typeOf(code_g, 2, 32)
    assert t_g_32 is not None, "typeOf tại (2, 32) không được trả về None"
    assert t_g_32["name"] == "Int", f"Expected Int, got {t_g_32['name']}"
    assert t_g_32["nullable"] is True, f"Expected nullable=True, got {t_g_32['nullable']}"

    # Kiểm tra tại biến x ở vế phải (2, 26)
    t_g_26 = c.typeOf(code_g, 2, 26)
    assert t_g_26 is not None
    assert t_g_26["name"] == "Int" and t_g_26["nullable"] is True

    # 2. class A(val xs: List<Int?>), val a = A(listOf(null)), for (x in a.xs) { val y = x }
    code_a = "class A(val xs: List<Int?>)\nval a = A(listOf(null))\nfor (x in a.xs) { val y = x }\n"
    t_a = c.typeOf(code_a, 3, 30)
    assert t_a is not None, "typeOf cho x in a.xs không được None"
    assert t_a["name"] == "Int" and t_a["nullable"] is True

    # 3. val xs = listOf<Int?>(1, null), for (x in xs) { val y = x }
    code_xs = "val xs = listOf<Int?>(1, null)\nfor (x in xs) { val y = x }\n"
    t_xs = c.typeOf(code_xs, 2, 28)
    assert t_xs is not None, "typeOf cho x in xs không được None"
    assert t_xs["name"] == "Int" and t_xs["nullable"] is True

    # 4. val m: List<List<Int?>> = ..., for (r in m) { for (x in r) { val y = x } }
    code_nest = "val m: List<List<Int?>> = listOf(listOf(1, null))\nfor (r in m) {\n  for (x in r) { val y = x }\n}\n"
    t_nest = c.typeOf(code_nest, 3, 29)
    assert t_nest is not None, "typeOf vòng lặp lồng không được None"
    assert t_nest["name"] == "Int" and t_nest["nullable"] is True

    # 5. for ((k, v) in mp) { v với mp: Map<String, Int?>
    code_map = 'val mp: Map<String, Int?> = mapOf("k" to 1)\nfor ((k, v) in mp) { val y = v }\n'
    t_map_v = c.typeOf(code_map, 2, 32)
    assert t_map_v is not None, "typeOf cho Map value không được None"
    assert t_map_v["name"] == "Int" and t_map_v["nullable"] is True


def test_p13b_smart_cast_type_of():
    """Bổ sung P13b: Smart cast trong if (n != null) -> nullable=False; ngoài if -> nullable=True."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Ca của Claude: fun f(n: Int?) {\n if (n != null) { val y = n }\n}\n tai (2, 27)
    code_if = "fun f(n: Int?) {\n if (n != null) { val y = n }\n}\n"
    t_in_if = c.typeOf(code_if, 2, 27)
    assert t_in_if is not None, "typeOf trong if không được None"
    assert t_in_if["name"] == "Int"
    assert t_in_if["nullable"] is False, f"Trong if (n != null) phải có smart cast nullable=False, nhưng nhận {t_in_if['nullable']}"

    # 2. Ngoài if: n phải là Int? (nullable=True)
    code_out_if = "fun f(n: Int?) {\n if (n != null) {\n   val y = n\n }\n val z = n\n}\n"
    t_out_if = c.typeOf(code_out_if, 5, 10)
    assert t_out_if is not None
    assert t_out_if["name"] == "Int"
    assert t_out_if["nullable"] is True, f"Ngoài if phải giữ nullable=True, nhưng nhận {t_out_if['nullable']}"

    # 3. Guard return: if (n == null) return; sau đó n là Int (nullable=False)
    code_guard = "fun f(n: Int?) {\n if (n == null) return\n val y = n\n}\n"
    t_guard = c.typeOf(code_guard, 3, 10)
    assert t_guard is not None
    assert t_guard["name"] == "Int"
    assert t_guard["nullable"] is False, f"Sau guard return phải có smart cast nullable=False, nhưng nhận {t_guard['nullable']}"


def test_p13b_unclosed_code_no_throw():
    """Bổ sung P13b: Mã chưa viết xong (ngoặc chưa đóng) tự đóng ngoặc hoặc trả None, không ném ngoại lệ."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # Thiếu dấu đóng ngoặc '}'
    code_unclosed = "fun f() {\n  val a = 1\n"
    t = c.typeOf(code_unclosed, 2, 11)
    assert t is not None
    assert t["name"] == "Int"


def test_p13c_scope_at():
    """Bổ sung P13c: scopeAt(code, line, col) -> [VarMeta] đầy đủ biến visible, smart cast, khử shadow."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Ca nghiệm thu 1: fun f(p: Int) { val a = "s"\n  listOf(1).forEach {  tại cuối -> có p: Int, a: String, it: Int
    code_fe = 'fun f(p: Int) { val a = "s"\n  listOf(1).forEach { '
    vars_fe = c.scopeAt(code_fe, 2, 23)
    assert isinstance(vars_fe, list), "scopeAt phải trả về list"
    var_map = {v["name"]: v for v in vars_fe}

    assert "p" in var_map, f"scopeAt phải có tham số p, danh sách: {[v['name'] for v in vars_fe]}"
    assert var_map["p"]["type"]["name"] == "Int"
    assert var_map["p"]["type"]["nullable"] is False

    assert "a" in var_map, f"scopeAt phải có biến a, danh sách: {[v['name'] for v in vars_fe]}"
    assert var_map["a"]["type"]["name"] == "String"
    assert var_map["a"]["isVal"] is True

    assert "it" in var_map, f"scopeAt phải có tham số lambda it, danh sách: {[v['name'] for v in vars_fe]}"
    assert var_map["it"]["type"]["name"] == "Int"
    assert var_map["it"]["type"]["nullable"] is False

    # 2. Ca nghiệm thu 2: trong for ((k, v) in mp) { với mp: Map<String, Int?> -> có k: String, v: Int?
    code_map = 'val mp: Map<String, Int?> = mapOf("k" to 1)\nfor ((k, v) in mp) { '
    vars_map = c.scopeAt(code_map, 2, 22)
    vmap = {v["name"]: v for v in vars_map}
    assert "k" in vmap, f"scopeAt phải có k, danh sách: {[v['name'] for v in vars_map]}"
    assert vmap["k"]["type"]["name"] == "String"
    assert vmap["k"]["type"]["nullable"] is False

    assert "v" in vmap, f"scopeAt phải có v, danh sách: {[v['name'] for v in vars_map]}"
    assert vmap["v"]["type"]["name"] == "Int"
    assert vmap["v"]["type"]["nullable"] is True

    # 3. Shadowing: biến trong cùng che biến ngoài
    code_shadow = 'val x = 1\nfun f(x: String) {\n  val y = x\n}'
    vars_shadow = c.scopeAt(code_shadow, 3, 11)
    smap = {v["name"]: v for v in vars_shadow}
    assert "x" in smap
    assert smap["x"]["type"]["name"] == "String", f"x phải bị shadow bởi tham số String, nhưng nhận {smap['x']['type']['name']}"

    # 4. Smart cast trong scope: biến n trong if (n != null) có nullable=False
    code_sc = "fun f(n: Int?) {\n  if (n != null) {\n    val y = 1\n  }\n}"
    vars_sc = c.scopeAt(code_sc, 3, 13)
    scmap = {v["name"]: v for v in vars_sc}
    assert "n" in scmap
    assert scmap["n"]["type"]["name"] == "Int"
    assert scmap["n"]["type"]["nullable"] is False, f"n trong if phải có smart cast nullable=False, nhận {scmap['n']['type']['nullable']}"

    # 5. Gọi qua cấp module
    mod_vars = autolang.scopeAt(code_fe, 2, 23)
    assert isinstance(mod_vars, list)
    mod_vmap = {v["name"]: v for v in mod_vars}
    assert "p" in mod_vmap and "a" in mod_vmap and "it" in mod_vmap


def test_p13c_scope_at_empty_lines_and_boundary():
    """Bổ sung P13c: scopeAt tại dòng trống, che biến cục bộ, for, lambda, và biên sau đóng ngoặc."""
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # Ca 1: fun f(p: Int) { val a = "s"\n  
    c1 = c.scopeAt('fun f(p: Int) { val a = "s"\n  ', 2, 3)
    c1_map = {v["name"]: v for v in c1}
    assert "p" in c1_map and c1_map["p"]["type"]["name"] == "Int"
    assert "a" in c1_map and c1_map["a"]["type"]["name"] == "String"

    # Ca 2: fun f(x: String) {\n  val q = 1\n  \n}\n
    c2 = c.scopeAt('fun f(x: String) {\n  val q = 1\n  \n}\n', 3, 3)
    c2_map = {v["name"]: v for v in c2}
    assert "x" in c2_map and c2_map["x"]["type"]["name"] == "String"
    assert "q" in c2_map and c2_map["q"]["type"]["name"] == "Int"

    # Ca 3: val x = 1\nfun f(x: String) { 
    c3 = c.scopeAt('val x = 1\nfun f(x: String) { ', 2, 20)
    c3_map = {v["name"]: v for v in c3}
    assert "x" in c3_map and c3_map["x"]["type"]["name"] == "String"

    # Ca 4: val x = 1\nfun f() {\n val x = "s"\n \n}\n
    c4 = c.scopeAt('val x = 1\nfun f() {\n val x = "s"\n \n}\n', 4, 2)
    c4_map = {v["name"]: v for v in c4}
    assert "x" in c4_map and c4_map["x"]["type"]["name"] == "String"

    # Smart cast tại dòng trống trong if
    c_sc = c.scopeAt('fun f(n: Int?) {\n  if (n != null) {\n    \n  }\n}\n', 3, 5)
    sc_map = {v["name"]: v for v in c_sc}
    assert "n" in sc_map
    assert sc_map["n"]["type"]["name"] == "Int"
    assert sc_map["n"]["type"]["nullable"] is False

    # Biến lặp tại dòng trống trong for
    c_for = c.scopeAt('fun f() {\n  for (item in listOf(1, 2)) {\n    \n  }\n}\n', 3, 5)
    for_map = {v["name"]: v for v in c_for}
    assert "item" in for_map and for_map["item"]["type"]["name"] == "Int"

    # Biến lambda nhiều dòng tại dòng trống
    c_lam = c.scopeAt('fun f() {\n  listOf("hello").forEach {\n    \n  }\n}\n', 3, 5)
    lam_map = {v["name"]: v for v in c_lam}
    assert "it" in lam_map and lam_map["it"]["type"]["name"] == "String"

    # Vị trí sau '}' đóng hàm không thấy tham số hoặc biến hàm
    c_after = c.scopeAt('fun f(p: Int) {\n  val a = 1\n}\n\n', 4, 1)
    after_map = {v["name"]: v for v in c_after}
    assert "p" not in after_map and "a" not in after_map

    c_after_inline = c.scopeAt('fun f(p: Int) { val a = 1 } ', 1, 29)
    after_inline_map = {v["name"]: v for v in c_after_inline}
    assert "p" not in after_inline_map and "a" not in after_inline_map

    # typeOf sau '}' đóng hàm không phân giải được tham số ngoài phạm vi
    t_after = c.typeOf('fun f(p: Int) {\n  val a = 1\n}\np\n', 4, 2)
    assert t_after is None


def test_p13c_fix2_smart_cast_and_for_scope():
    """Ca nghiem thu bo sung P13c Fix 2:
    1. Khong ro ri smart cast ra ngoai if (typeOf o dong 3 van la Int?, nullable=True).
    2. Smart cast sau guard return (?: return va if == null return) phai la non-null (nullable=False).
    3. scopeAt o cap file va trong ham voi vong lap for (xs, g(), mp) tai dong trong, va typeOf cua x.
    """
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    # 1. Khong ro ri smart cast ra ngoai if
    code_no_leak = "fun f(n: Int?) {\n if (n != null) { }\n val z = n\n}\n"
    t_no_leak = c.typeOf(code_no_leak, 3, 11)
    assert t_no_leak is not None, "typeOf phai tra ve ket qua cho n"
    assert t_no_leak["name"] == "Int"
    assert t_no_leak["nullable"] is True, f"n ngoai if phai la Int? (nullable=True), nhung nhan {t_no_leak['nullable']}"

    # 2a. Smart cast sau ?: return
    code_elvis = "fun f(n: Int?) {\n val x = n ?: return\n val z = n\n}\n"
    t_elvis = c.typeOf(code_elvis, 3, 11)
    assert t_elvis is not None, "typeOf phai tra ve ket qua cho n sau ?: return"
    assert t_elvis["name"] == "Int"
    assert t_elvis["nullable"] is False, f"n sau ?: return phai la non-null (nullable=False), nhung nhan {t_elvis['nullable']}"

    # 2b. Smart cast sau if (n == null) return
    code_guard = "fun f(n: Int?) {\n if (n == null) return\n val z = n\n}\n"
    t_guard = c.typeOf(code_guard, 3, 11)
    assert t_guard is not None, "typeOf phai tra ve ket qua cho n sau if (n == null) return"
    assert t_guard["name"] == "Int"
    assert t_guard["nullable"] is False, f"n sau if == null return phai la non-null (nullable=False), nhung nhan {t_guard['nullable']}"

    # 3a. File scope for (x in xs) voi val xs = listOf<Int?>(1)
    code_file_xs = "val xs = listOf<Int?>(1)\nfor (x in xs) {\n  \n}\n"
    scope_file_xs = c.scopeAt(code_file_xs, 3, 3)
    s_fxs_map = {v["name"]: v for v in scope_file_xs}
    assert "xs" in s_fxs_map, f"scopeAt cap file phai co xs, danh sach: {list(s_fxs_map.keys())}"
    assert "x" in s_fxs_map, f"scopeAt cap file phai co x, danh sach: {list(s_fxs_map.keys())}"
    assert s_fxs_map["x"]["type"]["name"] == "Int"
    assert s_fxs_map["x"]["type"]["nullable"] is True, f"x phai la Int? (nullable=True), nhung nhan {s_fxs_map['x']['type']['nullable']}"
    t_fxs_x = c.typeOf(code_file_xs, 2, 6)
    assert t_fxs_x is not None and t_fxs_x["name"] == "Int" and t_fxs_x["nullable"] is True

    # 3b. Function scope for (x in xs)
    code_fn_xs = "fun f() {\n  val xs = listOf<Int?>(1)\n  for (x in xs) {\n    \n  }\n}\n"
    scope_fn_xs = c.scopeAt(code_fn_xs, 4, 5)
    s_fnxs_map = {v["name"]: v for v in scope_fn_xs}
    assert "xs" in s_fnxs_map and "x" in s_fnxs_map
    assert s_fnxs_map["x"]["type"]["name"] == "Int" and s_fnxs_map["x"]["type"]["nullable"] is True
    t_fnxs_x = c.typeOf(code_fn_xs, 3, 8)
    assert t_fnxs_x is not None and t_fnxs_x["name"] == "Int" and t_fnxs_x["nullable"] is True

    # 3c. File scope for (x in g())
    code_file_g = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) {\n  \n}\n"
    scope_file_g = c.scopeAt(code_file_g, 3, 3)
    s_fg_map = {v["name"]: v for v in scope_file_g}
    assert "x" in s_fg_map, f"scopeAt cap file for in g() phai co x, danh sach: {list(s_fg_map.keys())}"
    assert s_fg_map["x"]["type"]["name"] == "Int" and s_fg_map["x"]["type"]["nullable"] is True
    t_fg_x = c.typeOf(code_file_g, 2, 6)
    assert t_fg_x is not None and t_fg_x["name"] == "Int" and t_fg_x["nullable"] is True

    # 3d. Function scope for (x in g())
    code_fn_g = "fun g(): List<Int?> = listOf(1, null)\nfun f() {\n  for (x in g()) {\n    \n  }\n}\n"
    scope_fn_g = c.scopeAt(code_fn_g, 4, 5)
    s_fng_map = {v["name"]: v for v in scope_fn_g}
    assert "x" in s_fng_map
    assert s_fng_map["x"]["type"]["name"] == "Int" and s_fng_map["x"]["type"]["nullable"] is True
    t_fng_x = c.typeOf(code_fn_g, 3, 8)
    assert t_fng_x is not None and t_fng_x["name"] == "Int" and t_fng_x["nullable"] is True

    # 3e. File scope for ((k, v) in mp)
    code_file_mp = 'val mp: Map<String, Int?> = mapOf("k" to 1)\nfor ((k, v) in mp) {\n  \n}\n'
    scope_file_mp = c.scopeAt(code_file_mp, 3, 3)
    s_fmp_map = {v["name"]: v for v in scope_file_mp}
    assert "k" in s_fmp_map and "v" in s_fmp_map
    assert s_fmp_map["k"]["type"]["name"] == "String" and s_fmp_map["k"]["type"]["nullable"] is False
    assert s_fmp_map["v"]["type"]["name"] == "Int" and s_fmp_map["v"]["type"]["nullable"] is True

    # 3f. Function scope for ((k, v) in mp)
    code_fn_mp = 'fun f() {\n  val mp: Map<String, Int?> = mapOf("k" to 1)\n  for ((k, v) in mp) {\n    \n  }\n}\n'
    scope_fn_mp = c.scopeAt(code_fn_mp, 4, 5)
    s_fnmp_map = {v["name"]: v for v in scope_fn_mp}
    assert "k" in s_fnmp_map and "v" in s_fnmp_map
    assert s_fnmp_map["k"]["type"]["name"] == "String" and s_fnmp_map["k"]["type"]["nullable"] is False
    assert s_fnmp_map["v"]["type"]["name"] == "Int" and s_fnmp_map["v"]["type"]["nullable"] is True



