package autolang

import (
	"encoding/json"
	"strings"
	"testing"
)

func TestToolingFormatLintAndCodeActions(t *testing.T) {
	messy := "fun   add(a:Int,b:Int):Int{\nreturn a+b\n}\n"
	fmt1 := Format(messy, nil)
	fmt2 := Format(fmt1, nil)
	if fmt1 != fmt2 {
		t.Fatalf("Format is not idempotent:\nfirst:\n%s\nsecond:\n%s", fmt1, fmt2)
	}
	if !strings.Contains(fmt1, "return a + b") {
		t.Fatalf("expected spaced operator in formatted output, got:\n%s", fmt1)
	}

	ranged := FormatRange("val   a=1\nval   b=2\nval   c=3\n", 2, 2, nil)
	if !strings.Contains(ranged, "val   a=1") || !strings.Contains(ranged, "val b = 2") || !strings.Contains(ranged, "val   c=3") {
		t.Fatalf("FormatRange modified outside lines:\n%s", ranged)
	}

	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	lintSrc := "fun demo(unusedParam: Int): Int {\n    val dead = 1\n    if (true) {\n        return 7\n    }\n    return 0\n}\n"
	rawLint := c.LintJSON("lint.atl", lintSrc)
	var lints []map[string]any
	if err := json.Unmarshal([]byte(rawLint), &lints); err != nil {
		t.Fatalf("invalid lint json: %v (%s)", err, rawLint)
	}
	seen := map[string]bool{}
	for _, item := range lints {
		if code, ok := item["code"].(string); ok {
			seen[code] = true
		}
	}
	if !seen["AL_LINT_UNUSED_VARIABLE"] || !seen["AL_LINT_CONSTANT_CONDITION"] {
		t.Fatalf("missing expected lint codes: %v", seen)
	}

	c2, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler c2 failed: %v", err)
	}
	defer c2.Close()
	if err := c2.RegisterBuiltInLibrary("ext/unused_go", "fun h(): Int { return 1 }", LibraryConfig{AutoImport: false}, nil); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}
	rawActions := c2.GetCodeActionsJSON("qa.atl", "@import(\"ext/unused_go\")\nval a = 1\nval b = a\n", 0, 0)
	var actions []map[string]any
	if err := json.Unmarshal([]byte(rawActions), &actions); err != nil {
		t.Fatalf("invalid actions json: %v (%s)", err, rawActions)
	}
	foundRemove := false
	for _, act := range actions {
		if act["ruleCode"] == "AL_LINT_UNUSED_IMPORT" && act["safe"] == true {
			foundRemove = true
		}
	}
	if !foundRemove {
		t.Fatalf("expected safe remove unused import action, got: %s", rawActions)
	}
}
