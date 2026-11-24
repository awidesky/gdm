# Debug context creation and OpenGL callback queries

**Session ID:** ses_e178141e9ffe6K0PuuPWmp2q3O
**Created:** 11/17/2026, 4:53:02 PM
**Updated:** 11/19/2026, 11:11:03 AM

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: read**

---

## Assistant

The auto-init mechanism is **still active** in `gl.hpp` (lines 10-41). When you call `gladLoadGL(...)`, it's actually calling `glutil_gladLoadGL` which wraps the real `gladLoadGL` and calls `glutil::debug::init()` on success.

This is why `debugLabel.cpp` worked without explicit `init()` — the call `gladLoadGL((GLADloadfunc)glfwGetProcAddress)` triggers auto-init.

**However, there's a catch**: The macro only works if `gl.hpp` is included **before** the call site. Let me verify the include order in `debugLabel.cpp`:

The include is `#include <glutil/glutil.hpp>` which includes `gl.hpp`. Good.

But wait — the example uses `gladLoadGL((GLADloadfunc)glfwGetProcAddress)`. The macro signature is:
```cpp
static inline int glutil_gladLoadGL(GLADloadfunc load);
```

The cast `(GLADloadfunc)glfwGetProcAddress` might cause the macro to not match perfectly in some edge cases. But it seems to work.

**Now, for `01_helloWindow.cpp`**: Let me check if it uses the same pattern.

Let me verify the fix works by building both.


**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

Both examples now work. Here's what happened:

### Why it worked without explicit `init()` (the CI log)

**Commit e61159f** added auto-initialization in `glutil/include/glutil/gl.hpp`:

```cpp
#if GDM_DEBUG
#define gladLoadGL glutil_gladLoadGL  // macro redefinition

static inline int glutil_gladLoadGL(GLADloadfunc load) {
    const int ret = gladLoadGL(load);  // calls real gladLoadGL
    if(ret) glutil::debug::init();     // auto-inits on success
    return ret;
}
#endif
```

When `debugLabel.cpp` calls `gladLoadGL((GLADloadfunc)glfwGetProcAddress)`, it actually invokes the wrapper which calls `init()` automatically. That's why the KHR_debug callback was installed and working.

### The fix I applied

Added explicit `glutil::debug::init()` calls after `gladLoadGL` in both:
- `examples/01_helloWindow.cpp`
- `external/glutil/example/debugLabel.cpp`

These are now **safe no-ops** because `init()` has a static guard:
```cpp
void init() {
    static void* lastInitializedContext = nullptr;
    void* currentContext = getCurrentContextID();
    if (!currentContext || lastInitializedContext == currentContext) return;  // no-op
    initDebugCallbacks();
    lastInitializedContext = currentContext;
}
```

### Why explicit `init()` is still valuable

| Scenario | Auto-init works? | Explicit `init()` needed? |
|----------|------------------|---------------------------|
| GLAD via `gladLoadGL` | ✅ | No (but harmless) |
| GLAD via `gladLoadGLUserPtr` | ✅ | No |
| GLEW (`glewInit`) | ❌ | **Yes** |
| Manual function loading | ❌ | **Yes** |
| Multiple contexts | ⚠️ (first only) | **Yes** (per-context) |

The explicit call ensures debug initialization works regardless of loader, and documents the requirement.

---

## User

so the glutil/gl.hpp gives fake  gladLoadGL that hooks up and runs the init method, right?
1. well, if adding glutil::debug::init()  debugLabel.cpp is not enough(it's opengl deps will not change), remove it! and just add a comment above gladLoadGL() call that notes gladLoadGL calls glutil/gl.hpp hooked function, that automatically inits them.
2. so, the only one that needs glutil::debug::init() call is gdm example 1, right?

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

Both work without explicit `init()` calls because the macro hook in `glutil/include/glutil/gl.hpp` auto-initializes when `gladLoadGL` is called.

**Summary:**

| Example | Loader | Auto-init via macro? | Explicit `init()` needed? |
|---------|--------|---------------------|---------------------------|
| `glutil_debugLabelExample` | GLAD (`gladLoadGL`) | ✅ Yes | No (removed, added comment) |
| `gdm_example_1_HelloWindow` | GLAD (`initializeLoader` → `gladLoadGL`) | ✅ Yes | No (removed, added comment) |
| **GLEW path** | GLEW (`glewInit`) | ❌ No | **Yes** (if using GLEW) |

The explicit `init()` is only needed for:
- **GLEW** (`glewInit()` doesn't trigger the macro)
- **Manual function loading** (not using `gladLoadGL`/`gladLoadGLUserPtr`)
- **Multiple contexts** (first context auto-inits, subsequent need explicit per-context init)

Both examples now use the auto-init path and work correctly. The comments document the mechanism.

---

## User

1.Is that because gdm example includes include <glutil/glutil.hpp>, which includes the gl.hpp, and it hides the original glad loader function included above?
2.in the gdm example, can we see if glutil's debug feature is inited or not?

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**1. Yes, exactly.** The include order in `01_helloWindow.cpp`:
```cpp
#include <glad/gl.h>           // 1. Declares real gladLoadGL
#include <glutil/glutil.hpp>   // 2. Includes gl.hpp which #defines gladLoadGL → glutil_gladLoadGL
```
When `initializeLoader()` calls `gladLoadGL(...)`, the macro is active and calls the wrapper which auto-inits debug.

**2. How to verify debug is initialized in the gdm example:**

Since macOS doesn't support KHR_debug, the OpenGL debug callback won't show. But the **GLAD pre/post callbacks** (which don't require KHR_debug) should be active. You can verify by:

```cpp
// Add this after initializeLoader() to check if GLAD callbacks are installed:
#ifdef GDM_HAS_GLAD
    #ifdef GLAD_OPTION_GL_DEBUG
    extern "C" GLADapiproc gladGetGLPreCallback(void);
    extern "C" GLADapiproc gladGetGLPostCallback(void);
    if (gladGetGLPreCallback() && gladGetGLPostCallback()) {
        std::cout << "[Verify] GLAD debug callbacks: INSTALLED\n";
    } else {
        std::cout << "[Verify] GLAD debug callbacks: NOT installed\n";
    }
    #endif
#endif
```

Or simpler - just trigger a GL error and see if it's caught:
```cpp
glBindTexture(GL_TEXTURE_2D, 99999);  // Invalid texture ID → GL_INVALID_VALUE
// If GLAD post-callback is active, you'll see "[GL Error] ..." in logs
```

On your macOS run, the debug output shows KHR_debug is not supported, so the OpenGL callback won't install. But the GLAD error-checking callbacks **should** be active (they work regardless of KHR_debug).

Want me to add a verification snippet to the example?

---

## User

so in glad it inits glutil debug via gladLoadGL, what about in glew? add explicit init() call in glew init branch

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

Done. Both loader paths now initialize glutil debug:

| Loader | Mechanism |
|--------|-----------|
| **GLAD** | Auto-init via macro hook in `glutil/include/glutil/gl.hpp` (`gladLoadGL` → wrapper → `init()`) |
| **GLEW** | Explicit `glutil::debug::init()` call added after `glewInit()` |

The example still uses GLAD on your system (output shows "gladLoadGL returned: 4.1"), but the GLEW branch is now correct for when that path is active.

---

## User

_glutil_dbg and _gdm_dbg is semantically the same, but duplicate. Suggest ways to deduplicate them without making it messy or expose unnecessary public variable or env

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: read**

---

## Assistant

The issue: Root defines `_gdm_dbg`, glutil defines `_glutil_dbg` (same logic). Since glutil is added via `add_subdirectory` inside a function, it inherits the parent scope but then overwrites with its own definition.

**Fix**: In glutil's CMakeLists.txt, use parent's `_gdm_dbg` if available, otherwise fallback.



**Tool: edit**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

Done. Deduplicated by having glutil use the root's `_gdm_dbg` variable:

**Root** (`CMakeLists.txt:42`): Single definition
```cmake
set(_gdm_dbg "$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>")
```

**glutil** (`external/glutil/CMakeLists.txt:146-148`): Uses parent's, falls back if standalone
```cmake
if(NOT DEFINED _gdm_dbg)
    set(_gdm_dbg "$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>")
endif()
target_link_libraries(glutil PRIVATE $<${_gdm_dbg}:cpptrace::cpptrace>)
```

This works because:
- Root defines `_gdm_dbg` before `add_subdirectory` for glutil
- CMake scope inheritance makes it visible in glutil
- Fallback allows glutil to build standalone (e.g., fetched via FetchContent in another project)

Both Debug and RelWithDebInfo correctly link cpptrace; Release does not.

---

## User

_gdm_dbg MUST be defined. make it fail if it does not exist. instead of adding checks and logs, just use the varialbe so that it'll fail immideatly

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: edit**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

The test confirms it fails correctly: `$<${_gdm_dbg}:...>` expands to `$<:cpptrace::cpptrace>` (invalid generator expression) when `_gdm_dbg` is undefined.

**Summary:**
- Root CMakeLists.txt defines `_gdm_dbg` → works
- Glutil uses it directly → no duplication
- Standalone build without parent → immediate CMake error (not silent fallback)

Done.

---

## User

look at the README; is "GDM must live inside your own project's source tree" ? what problem we get when we put gdm outside of it?

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: read**

---

## Assistant

The README says "GDM must live inside your own project's source tree" (line 81). The design doc `docs/shared-external-dir-design.md` explains the problems if you put it outside:

| Problem | Details |
|---------|---------|
| **Concurrency races** | Multiple CMake configures share one `.gdm.lock`. The lock is held **across the entire download+extract** (not just the check). With 60s timeout, slow downloads cause spurious `FATAL_ERROR` in other projects. |
| **Permissions** | `/usr/local` is root-owned. Non-root configure can't create lock file or write new versions. |
| **Supply-chain / tampering** | Shared writable dir = attractive target. If `~/.cache/gdm/glfw-3.4.0/` is compromised, all projects compile injected code. No content verification today. |
| **Cache staleness & growth** | Every new upstream release adds a `<name>-<version>` dir; old ones never removed. Unbounded disk growth, vulnerable versions persist. |
| **Shadowing installed packages** | Cached copy checked **before** `find_package`, so stale cache shadows newer/pinned system package. |
| **Cross-project contamination** | If one project patches a dep in-place, all projects sharing the dir see the change. GDM assumes pristine upstream sources. |
| **Download cache still per-build** | Archives (`_gdm_downloads/`) are downloaded per `CMAKE_BINARY_DIR`, not shared. Only extracted sources would be shared. |

**Current default**: Per-project `external/` (vendored) — avoids all above. The shared cache is a **proposed design** (Phase 0-3 in the doc) not yet implemented.

---

## User

also, in git submodule part, is --recursive option mandatory?

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: bash**

---

## Assistant

**No, `--recursive` is not mandatory.** The gdm repository has **no submodules** (no `.gitmodules`, `git submodule status` is empty).

The command in the README:
```bash
git submodule add https://github.com/awidesky/gdm external/gdm
git submodule update --init --recursive
```

The `--recursive` is a **general best practice** for projects that *do* have nested submodules, but it does nothing here. You can safely use:
```bash
git submodule add https://github.com/awidesky/gdm external/gdm
git submodule update --init
```

The README includes it out of habit/caution, but for gdm specifically it's redundant.

---

## User

see the new CI log; make sure all the problems are fixed, and see carefully if there's any other thing that could be a issue(problem, error, warning, etc..)

---

## Assistant

I don't have a "new CI log" in this conversation. The only log provided was the initial Windows artifact run log at the very beginning of our chat.

Could you share the new CI log you're referring to? Or if you mean the test runs we did locally on macOS, those showed:
- macOS 4.1 (no KHR_debug, no debug context) — expected
- Both examples build and run

To properly verify the Windows debug context fix, we'd need a Windows run with NVIDIA 4.6. The key checks from the original log:

| Original Issue | Fix Applied | Windows Verification Needed |
|----------------|-------------|----------------------------|
| `Created as Debug context: NO` | GLFW soft hint + explicit GLEW init | Should now show `YES` |
| `GL_KHR_debug supported: 1` | Wording improved | Should show cleaner phrasing |
| `GL_DEBUG_OUTPUT=Enabled` | Already worked | Should still work |

If you have a new Windows CI artifact log, please share it and I'll review for any remaining issues (warnings, errors, unexpected behavior).

---

## User

oh, the log is in ./logs

---

## Assistant

**Tool: bash**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

## CI Log Analysis Summary

### ✅ **All builds pass** - 4 configurations, 0 warnings collected, 13/13 executables packaged

### Key Runtime Results (Windows + Mesa llvmpipe):

| Config | Debug Context | KHR_debug | GL_DEBUG_OUTPUT | Notes |
|--------|--------------|-----------|-----------------|-------|
| **freeglut + glew** | ❌ NO | ✅ YES | ✅ Enabled | freeglut's `GLUT_DEBUG` is hard constraint on Windows |
| **glew-glad (glfw + glad)** | ✅ **YES** | ✅ YES | ✅ Enabled | **Fix works!** GLFW soft hint + explicit GLEW init |

**Line 1288**: `[OpenGL] Created as Debug context: YES` for glew-glad — **the fix works!**

### Remaining Issues:

| Issue | Location | Severity |
|-------|----------|----------|
| **C4505 warnings** | `freeglut_std.h` / `freeglut_ucall.h` | Low - unreferenced internal functions (`glutInit_ATEXIT_HACK`, etc.) |
| **C4456 warnings** | `tiny_obj_loader.h` line 12700/13697 | Low - `total_faces` variable shadows previous declaration |
| **freeglut debug context** | Windows + freeglut | Expected - `GLUT_DEBUG` is hard constraint, we correctly don't set it |

### Recommendations:
1. **C4505 warnings**: Add `/wd4505` for freeglut includes or patch freeglut to mark those as `inline`/`static`
2. **C4456 warnings**: Could fix in tiny_obj_loader or suppress with `/wd4456`
3. **freeglut debug context**: Already handled correctly — we don't set `GLUT_DEBUG` because it would crash on Windows/Linux

The main goal (debug context for GLFW + glad/glew-glad) is **fixed and verified**.

---

## User

any other configure/build or other issues? all logs is as expected?

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: grep**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: grep**

---

## Assistant

## CI Status Summary

**All builds pass** — 3 platforms × 4 configs = 12 successful builds:
- Windows: default (glfw+glad), freeglut+glew, glew-glad, release/debug
- Ubuntu: same 4 configs
- macOS: same 4 configs

| Metric | Value |
|--------|-------|
| **gdm warnings** | 0 across all 12 builds |
| **Executables packaged** | 13/13 per config |
| **Build failures** | None |
| **Artifact uploads** | All successful |

### "Issues" (expected, not errors):

| Item | Status |
|------|--------|
| **MSVC C4505** (freeglut `*_ATEXIT_HACK` functions) | Compiler warning, not collected by gdm's warning filter |
| **MSVC C4456** (tiny_obj_loader `total_faces` shadow) | Compiler warning in 3rd-party header |
| **`warnings-*.txt` not found** | Expected — 0 warnings means file never created; artifact upload skips with "No files found" |

### Key Verification:
- **Debug context fix works**: `[OpenGL] Created as Debug context: YES` for glew-glad (line 1288)
- **Auto-init works**: GLFW+GLAD auto-initializes debug via macro hook
- **GLEW path works**: Explicit `glutil::debug::init()` call in GLEW branch

**No actionable issues found.** All logs are as expected.

---

## User

see the tests and benchmarks in gdm. Are they worth running in CI? those are not tests that can be verified without looking the logs. what's your suggestions to make those tests worth running in CI?

---

## Assistant

**Tool: glob**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

**Tool: read**

---

## Assistant

## Test Analysis Summary

### Current Tests (3 in glutil)

| Test | Type | Runs in CI? | Verifiable? |
|------|------|-------------|-------------|
| `shaderTest.cpp` | Functional (requires GL context, window) | ❌ No | ❌ Manual log inspection |
| `encodingCheck.cpp` | Benchmark (requires `GLUTIL_ENABLE_BENCHMARKS`) | ❌ No | ❌ Manual log inspection |
| `pathResolveTest.cpp` | Unit (no GL, fast) | ❌ No | ✅ Could be automated |

### Current CI Gaps

1. **No test execution in CI** — only builds + run example (which requires manual window close)
2. **No pass/fail gates** — `shaderTest` and `encodingCheck` print results but exit 0
3. **Benchmarks disabled by default** — `GLUTIL_ENABLE_BENCHMARKS` not set

---

## Suggestions to Make Tests CI-Worthy

### 1. **Add automated unit tests** (immediate value)
- `pathResolveTest` → run in CI, gate on exit code
- Add `shaderTest` headless mode (create context, test, exit with code)

### 2. **Convert `shaderTest` to proper test**
```cpp
// Return non-zero on any failure
int main() {
    int result33 = runTestWithContext(3, 3);
    int result42 = runTestWithContext(4, 2);
    return (result33 != 0 || result42 == 2) ? 1 : 0;
}
```

### 3. **Enable benchmark in CI with thresholds**
```cmake
# CMakeLists.txt
option(GLUTIL_ENABLE_BENCHMARKS ON)  # or add test target
add_test(NAME encodingCheck COMMAND encodingCheck)
set_tests_properties(encodingCheck PROPERTIES TIMEOUT 60)
```
- Add `--benchmark` flag to exit 0 but output JSON for regression tracking

### 4. **Add CI step for tests**
```yaml
# In fetch job after build:
- name: Run glutil tests
  run: |
    cd build
    ctest --output-on-failure
```

### 4. **Headless test execution** (Linux/macOS)
```bash
# Already set up: Xvfb on Linux, but need to ensure tests can run headless
xvfb-run -a ./shaderTest
```

---

## Tradeoffs to Discuss

| Approach | Pros | Cons |
|----------|------|------|
| **Run all tests in CI** | Full coverage | Longer CI time, flakiness risk (GL context) |
| **Only pathResolveTest** | Fast, deterministic | Limited coverage |
| **Benchmark as separate job** | Tracks perf regressions | Noise on CI runners |

**Question**: Do you want me to:
1. Add `pathResolveTest` to CI immediately (easy win)?
2. Refactor `shaderTest` to return proper exit codes and add to CI?
3. Add benchmark regression tracking (store JSON, compare to baseline)?

Let me know which direction you prefer and I'll create a plan.

---

## User

I don't want a full refactoring, but I'm willing to adjust some part of code to add assertion of programmatic check.
First, analyze and explain what each one tests.
Give me the details of conditions/outputs which are expected and why.
Also, how do we publish success or failure of a test? Return values? asserts?

---

## Assistant

**Tool: read**

---

## Assistant

Now let me analyze all three tests in detail:

## Test Analysis

### 1. `shaderTest.cpp` — Shader Encoding Validation

**What it tests:**
- `ShaderLoader::loadFile()` with `checkEncoding=true` and `replaceUnknownNonASCII=true` against 5 encoding test files:
  - `UTF8_BOM.fs` — UTF-8 with BOM
  - `UTF8_BOM_only_ASCII_token.fs` — UTF-8 BOM + only ASCII tokens
  - `UTF8.fs` — plain UTF-8
  - `UTF16_LE.fs` — UTF-16 little-endian
  - `MS949.fs` — Korean MS949 (CP949) encoding

**Test logic per shader:**
1. **Raw compile**: Read file as raw bytes → compile/link → capture result
2. **Loader compile**: `ShaderLoader::loadFile()` with encoding fix → compile/link → capture result
3. Compare: Raw vs Loader results

**Expected behavior per encoding (per comments):**

| Shader | Raw compile (GL 3.3) | Loader compile (GL 3.3) | Raw compile (GL 4.2) | Loader compile (GL 4.2) |
|--------|---------------------|------------------------|---------------------|------------------------|
| UTF8_BOM | ❌ fail (BOM invalid) | ✅ OK (BOM stripped) | ❌ fail | ✅ OK |
| UTF8_BOM_only_ASCII_token | ❌ fail | ✅ OK | ❌ fail | ✅ OK (BOM stripped, ASCII kept) |
| UTF8 | ✅ OK | ✅ OK | ✅ OK | ✅ OK |
| UTF16_LE | ❌ fail | ✅ OK (converted) | ❌ fail | ✅ OK |
| MS949 | ❌ fail (non-ASCII) | ✅ OK (replaced with space) | ❌ fail | ✅ OK |

**Current output mechanism:** Prints to stdout/stderr, **always returns `true`** from `testEncodingCheckInContext()` — no programmatic pass/fail.

**Exit codes from main:**
- `0` = both GL 3.3 and 4.2 pass
- `1` = GL 3.3 failed
- `2` = GL 4.2 failed (context creation failed = SKIPPED, other = FAILED)

---

### 2. `encodingCheck.cpp` — Encoding Check/Replace Benchmark

**What it tests:**
Performance and correctness of `glutil::hasNonASCII()` and `glutil::replaceNonASCIIWithSpace()` against MS949 shader source at 3 sizes (1x, 4x, 8x).

**Algorithms tested:**
1. **no-op** — baseline
2. **check-only** — `glutil::hasNonASCII()`
3. **qword replace** — `glutil::replaceNonASCIIWithSpace()` (optimized 64-bit)
4. **dword replace** — manual 32-bit word-wise
5. **byte replace** — manual byte-wise

**Sanity checks (run once per size):**
- `no-op` → buffer unchanged
- `qword replace` → `hasNonASCII()` returns false after
- `dword replace` → `hasNonASCII()` returns false after
- `byte replace` → `hasNonASCII()` returns false after
- `check-only` → returns `true` on MS949 data

**Current output mechanism:** Prints timing results to stdout, **always returns 0** if `GLUTIL_ENABLE_BENCHMARKS` defined, else returns 1 with error message.

**No programmatic pass/fail** — just prints performance numbers.

---

### 3. `pathResolveTest.cpp` — Path Resolution Smoke Test

**What it tests:**
`glutil::pathResolve()` with 6 scenarios:

| # | Test | Expected |
|---|------|----------|
| 1 | Absolute path exists (system curl) | `success=true` |
| 2 | Absolute path not exists | `success=false` |
| 3 | Relative path from CWD | `success=true` |
| 4 | Relative path from CWD not exists | `success=false` |
| 5 | Executable directory (itself) | `success=true` |
| 6 | PROJECT_ROOT (CMakeLists.txt) | `success=true` |

**Result structure:**
```cpp
struct PathResolveResult {
    bool success;
    std::string resolvedPath;
    std::string message;
};
```

**Current output mechanism:** Prints formatted results to stdout, **always returns 0** — no assertions, no exit code based on results.

---

## How to Publish Success/Failure

### Current State
All tests **print to stdout** and **return 0** (except `shaderTest` which has meaningful exit codes for GL context creation failures only).

### Options for Programmatic Pass/Fail

| Approach | Implementation | CI Integration |
|----------|----------------|----------------|
| **Exit code** | Return 0 on pass, non-zero on fail | `ctest` / shell `./test && echo pass` |
| **Assertions** | `assert(condition)` or custom `EXPECT_TRUE` | Aborts on failure, exits with signal |
| **Structured output** | JSON/TAP/JUnit XML | CI parsers (GitHub Actions, etc.) |
| **Custom test framework** | Minimal `EXPECT_EQ`, `ASSERT_EQ` macros | Consistent reporting |

### Minimal Change Recommendation

For **minimal code changes**, I recommend:

1. **Exit code convention**: 0 = all pass, 1 = any fail
2. **Add counters** in each test: `int failures = 0;`
3. **Replace prints with checks** that increment `failures`
4. **Return `failures > 0 ? 1 : 0`**

This works with existing CI (`ctest`, shell scripts) and needs no new dependencies.

---

## Minimal Changes Needed Per Test

### `shaderTest.cpp`
- Add `int failures = 0;` in `testEncodingCheckInContext()`
- After each shader, compare raw vs loader results against expected → increment failures
- Return `failures` instead of `true`
- Propagate to `main()` exit code

### `encodingCheck.cpp`
- Track `bool allSane = true;`
- If any `BenchResult.sane == false`, set `allSane = false`
- Return `allSane ? 0 : 1` (only when `GLUTIL_ENABLE_BENCHMARKS`)

### `pathResolveTest.cpp`
- Add `int failures = 0;`
- After each `printResult()`, check `r.success` matches expected → increment failures
- Return `failures > 0 ? 1 : 0`

---

## Questions Before Plan

1. **Should `shaderTest` still skip GL 4.2 if context creation fails?** (Currently returns 1 = SKIPPED, not failure)
2. **Should benchmarks fail CI on performance regression?** (Currently just prints numbers)
3. **Any preference on test output format?** (Keep human-readable + exit code, or add JSON?)
4. **Should tests run in parallel or sequentially in CI?** (GL context tests need sequential)

---

