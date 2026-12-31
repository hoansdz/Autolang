# PYTHON_RELEASE_CHECKLIST — `autolang`

## 1. Current State
- Package name (`release/pybind11/release/setup.py` / `pyproject.toml`): `autolang`
- Current metadata version: `0.1.0`
- Python compatibility: `>=3.8` (cibuildwheel configured for CPython 3.8–3.13)
- Verified local binary: `autolang.cp313-win_amd64.pyd` (MSVC Release, 0 MinGW DLL dependencies)
- Verified tests: `test_compiled_program.py` (5/5, 0.131 s), `test_fast_batch.py`, `test_ai_dx.py`
- Known parity gaps: scalar fast paths (`callFast*`) and numeric columnar batch are pending.
- Distribution status: PyPI wheel (`.whl`) not yet built or uploaded.

## 2. Pre-Release Checklist
- [ ] Confirm package version in `release/pybind11/release/setup.py` and `pyproject.toml`.
- [ ] Build wheel locally (`python -m build` or `cibuildwheel`).
- [ ] Create clean virtual environment and install the built `.whl`.
- [ ] Import `autolang` outside the build tree with no dev `PATH` entries.
- [ ] Verify native callbacks (instance method `self` binding), `CompiledProgram`, `runBatch`/`callBatch`, cancellation, and exception mapping.
- [ ] Inspect wheel contents (ensure no `.env`, secrets, debug symbols, or absolute paths).

## 3. Exact Publish Procedure (Manual Only — Do Not Auto-Run)
1. Upload to TestPyPI first: `twine upload --repository testpypi dist/*`.
2. Smoke-test install from TestPyPI in a clean venv.
3. Upload to PyPI: `twine upload dist/*`.
4. Verify `pip install autolang==<version>` on target platforms.
