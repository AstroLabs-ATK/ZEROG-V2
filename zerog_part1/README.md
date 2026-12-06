# zerog core

Header-only C++17 core for the ZERO-G texture engine idea. No dependencies.

    make test        # build with -O2 and run all checks, writes out/results.csv
    make test-san    # same under AddressSanitizer + UBSan
    make bench       # host cost benchmark (not the Vita)

Python cross-check of the DSP numbers (needs numpy): `python3 tools/crosscheck.py`

- `include/zerog/` the library (features, world, orbit, input, dsp)
- `tests/` the checks; every check is written to `out/results.csv` with spare columns
- `STATUS.md` what exists, results, findings
- `SUMMER.md` the summing-mixer Vita app (ZERO-G SUMMER)
- `VITA_TESTS.md` the tests to run on a PS Vita and the MPC

All original code written for this project. No third-party code is used.

- **ZERO-G PERF** (`vita/perf/`, `PERF.md`): per-game clock and graphics profiles with a test before applying. Written and unit-tested on a PC; never run on a Vita.
