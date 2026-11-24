# Design Document: Sharing GDM's `external/` Directory Across Projects

- **Status:** Draft / for discussion
- **Date:** 2026-09-08
- **Scope:** `GDM_EXTERNAL_DIR`, `cmake/Dependencies.cmake`, `cmake/FetchGlad.cmake`
- **Goal:** Evaluate whether GDM should store dependency sources in a shared,
  user-local location (e.g. `~/.local/share/gdm` or `/usr/local`) so that
  multiple projects using the same dependency version can reuse the same
  downloaded source code.

---

## 1. TL;DR

| Question | Short answer |
|----------|--------------|
| Is it beneficial? | **Yes** — disk, network, and configure-time savings, plus offline builds. |
| Is it good design? | **Yes, with caveats.** Same model as cargo/npm/vcpkg/Conan; GDM already has ~80% of the machinery (lock, atomic extract, out-of-tree binary dirs, GLAD `CONFIG` keys). |
| What problems can we get? | **Lock held across downloads (60s timeout = spurious failures)**, permissions, supply-chain risk, staleness/GC, shadowing installed packages. |
| Recommended default | A **user-local cache** (`~/.cache/gdm`), **not** `/usr/local`. |
| Biggest missing pieces | Content integrity (checksums), splitting the global lock, cache GC, moving the *download* cache into the shared dir, documentation. |

The core idea is sound and already partially implemented. Verified against the
code: tarball extraction is already atomic, and the build-tree isolation needed
for out-of-tree sources is already in place. The main work is closing the gaps
that make a *shared, writable, long-lived* directory safe.

---

## 2. Background: how GDM resolves dependencies today

GDM resolves each provider in a fixed order (see `gdm_use_or_fetch_package()` in
`cmake/Dependencies.cmake`):

1. **External sources** — if `${GDM_EXTERNAL_DIR}/<name>-<version>/CMakeLists.txt`
   exists, it is consumed via `add_subdirectory()` and nothing is downloaded.
2. **Installed package** — otherwise `find_package(<name> CONFIG EXACT <version>)`.
3. **Download from GitHub** — otherwise the release tarball is fetched, extracted
   into `${GDM_EXTERNAL_DIR}/<name>-<version>/`, and added as a subdirectory.

Key facts that matter for this design:

- `GDM_EXTERNAL_DIR` defaults to `${CMAKE_SOURCE_DIR}/external` — i.e. **per-project**.
- Directory names encode name + version: `glfw-3.4.0/`, `glm-1.0.3/`, `glew-cmake-2.2.0/`.
  Multiple versions can coexist side by side.
- GLAD is generated on demand (curl → `gen.glad.sh`) into `glad-<config>/` dirs,
  each carrying a `CONFIG` file that records the exact generation parameters.
  A matching `CONFIG` means the directory is reused; a mismatch tries `_2`, `_3`, …
- There is already a **cross-process lock**: `gdm_lock_guard()` uses
  `file(LOCK "${GDM_EXTERNAL_DIR}/.gdm.lock" ...)` with `GDM_LOCK_TIMEOUT = 60`.
  Its error message explicitly anticipates "another CMake configure working on
  the same directory".
- `gdm_use_or_fetch_package()` already isolates build artifacts per dependency in
  `${CMAKE_BINARY_DIR}/_gdm_deps/<name>-<version>/`, which is exactly what is
  required when a source directory lives **outside** the current build tree.
- `FETCHCONTENT_UPDATES_DISCONNECTED` is set to `ON`.

**Conclusion from the code:** the architecture was written with a shared
directory in mind. The lock, the out-of-tree binary dir, and the `CONFIG`
cache-key mechanism are all prerequisites for sharing that already exist.

---

## 3. Problem statement / motivation

Today, every project that consumes GDM downloads and stores its own copy of
GLFW, GLM, GLEW, cpptrace, and generated GLAD sources. For a developer with
N OpenGL projects, this means:

- **N× disk usage** for identical sources.
- **N× network traffic** and **N× configure time** for the same downloads.
- **No offline reuse** — a fresh project cannot build without re-fetching.
- **Inconsistent snapshots** — two projects configured on different days may
  resolve "latest" to different versions.

The proposal is to point `GDM_EXTERNAL_DIR` at a shared location so the
`<name>-<version>` directories are downloaded once and reused by every project.

---

## 4. Proposed design

### 4.1 Location

| Candidate | Verdict |
|-----------|---------|
| `/usr/local` (or `/usr/local/share/gdm`) | **Not recommended as a default.** It is a *system prefix* for installed packages, usually root-owned, and writing to it requires `sudo`. A source cache is not an "installed package". |
| `~/.local/share/gdm` | Acceptable, but mixes cache with user data. |
| `~/.cache/gdm` (Linux/macOS) / `%LOCALAPPDATA%\gdm` (Windows) | **Recommended.** Writable, user-scoped, and semantically a cache. |
| Per-project `external/` (current) | Keep as an opt-in "vendored" mode for hermetic builds. |

Recommendation: introduce a **cache directory** concept that is distinct from
the **vendored source directory**:

- `GDM_CACHE_DIR` — shared, writable, user-local, safe to share and to GC.
  Default: `~/.cache/gdm` (or `$XDG_CACHE_HOME/gdm`).
- `GDM_EXTERNAL_DIR` — project-local vendored sources. Default unchanged
  (`${CMAKE_SOURCE_DIR}/external`), used when a project wants hermetic,
  self-contained, or patched dependencies.

The two can be unified under one variable for backward compatibility, but the
semantic split is what makes the design safe (see §6).

### 4.2 Directory layout (unchanged, already share-friendly)

```
<GDM_CACHE_DIR>/
  glfw-3.4.0/
  glm-1.0.3/
  glew-cmake-2.2.0/
  cpptrace-0.7.0/
  glad-gl4.6core/            # + CONFIG file
  glad-gl4.6core_DEBUG/      # + CONFIG file
  .gdm.lock
```

The existing `<name>-<version>` scheme is already a reasonable cache key for
GitHub tarballs. GLAD's `CONFIG` file is a stronger, content-describing key.

### 4.3 Resolution order (proposed)

1. **Vendored source** (`GDM_EXTERNAL_DIR/<name>-<version>`) — highest priority,
   preserves today's behavior for projects that vendor.
2. **Shared cache** (`GDM_CACHE_DIR/<name>-<version>`) — new.
3. **Installed package** (`find_package CONFIG EXACT`).
4. **Download** into the shared cache (or vendored dir, per configuration).

> ⚠️ Ordering matters. Putting the shared cache *before* `find_package` means a
> stale cached copy can shadow a newer, properly installed system package. This
> is a deliberate trade-off and must be documented (see §6.5).

### 4.4 Concurrency model

The existing `.gdm.lock` serializes configure processes that share a directory.
For a shared cache this needs refinement. Verified against the implementation:

1. **The lock is held across the entire download.** In `gdm_use_or_fetch_package()`
   the guard is acquired **before** the existence check and **not released**
   until the function returns — the `file(DOWNLOAD)` and `file(ARCHIVE_EXTRACT)`
   of a full tarball (e.g. GLFW, cpptrace) happen *while holding the lock*.
   With `GDM_LOCK_TIMEOUT = 60`, any download slower than 60s makes every
   *other* project configuring against the same directory fail with
   `FATAL_ERROR`. This is the single most urgent problem for a shared cache.
2. **Lock scope split.** Prefer:
   - a short-lived **registry lock** for the existence check + slot claim, and
   - a **per-package lock** (`<name>-<version>.lock`) held during download/extract.
3. **Read-only cache.** If the cache is read-only (e.g. a system-wide location),
   `file(LOCK)` on the cache dir fails. The lock file must live in a writable
   location (e.g. `${CMAKE_BINARY_DIR}` or a per-user lock dir), or the cache
   must be treated as read-only and only *read* from, never written to.

> ✅ **Good news (verified):** tarball extraction is *already atomic* in the
> same way GLAD's is — `gdm_use_or_fetch_package()` extracts to a staging dir in
> `${CMAKE_BINARY_DIR}/_gdm_extract/`, then `file(RENAME)`s the extracted root
> into the final slot. A crashed configure cannot leave a half-written
> `<name>-<version>` directory. The doc previously flagged this as work to do;
> it is already done for both tarballs and GLAD.

### 4.5 Content integrity

Today a downloaded tarball is trusted by filename alone; there is no checksum.
For a shared, long-lived cache this is the single most important gap:

- Record a **SHA-256** of each downloaded archive (and/or of the extracted tree)
  in a sidecar file (e.g. `glfw-3.4.0/.gdm.sha256`).
- On reuse, verify the sidecar matches the content; on mismatch, re-download.
- This also protects against partial/corrupted downloads and accidental edits.

> **Note on the doc's earlier wording:** GDM does use `MD5` in `FetchGlad.cmake`,
> but only to *truncate an over-long folder name*, not for integrity. There is
> no content verification anywhere in the pipeline today.

### 4.6 Where downloads actually land (verified detail that changes the design)

Two things are stored **per build directory**, not in the shared dir:

- `_pkg_archive` → `${CMAKE_BINARY_DIR}/_gdm_downloads/<name>-<tag>.tar.gz`
- `gl.xml` (for `gdm_fetch_glad_allEXT`) → `${CMAKE_BINARY_DIR}/_gdm_downloads/gl.xml`

So even with a shared `GDM_EXTERNAL_DIR`, the **archives themselves are still
downloaded per build dir** and are never shared. This is fine for disk (the
extracted source is shared), but means the shared dir alone does **not** give
offline builds of the *archive* — only of the extracted tree. If offline reuse
of archives matters, the download cache must also move into the shared
location.

---

## 5. Benefits (deep)

1. **Disk savings.** GLFW + GLM + GLEW + cpptrace + two GLAD trees are on the
   order of tens of MB per project. With N projects, savings are ~(N−1)× that.
2. **Network savings.** Each unique `<name>-<version>` is downloaded once.
3. **Configure-time savings.** The download + extract step (which GDM already
   times and reports) is skipped on cache hits. GLAD generation (a curl POST +
   zip download) is also skipped when `CONFIG` matches.
4. **Offline builds.** Once the cache is warm, new projects configure and build
   without network access — valuable for CI, air-gapped machines, and flaky
   networks.
5. **Consistency.** All projects sharing the cache use byte-identical sources
   for a given version, reducing "works on my machine" drift.
6. **Alignment with ecosystem norms.** cargo, npm, vcpkg, Conan, Bazel, and Nix
   all use shared, content-keyed caches. This is a proven pattern, not a novelty.

---

## 6. Problems & risks (deep)

### 6.1 Concurrency races — **High**

Multiple CMake configures writing to the same directory simultaneously.

- *Current state:* partially mitigated by `.gdm.lock`, but the lock is held
  across the entire download+extract (verified in `gdm_use_or_fetch_package()`), and
  the 60s timeout is shorter than many downloads. Two projects configuring at
  once can produce a spurious `FATAL_ERROR`. **This is the single highest-impact
  bug for a shared cache** and would need fixing regardless.
- *Mitigation:* per-package locks + short registry lock (§4.4). Atomic
  extract-then-rename is **already done** for both tarballs and GLAD, so partial
  directories are not a concern.

### 6.2 Permissions — **High** (if `/usr/local` is chosen)

`/usr/local` is root-owned. A non-root configure cannot create the lock file or
write new versions, and `file(MAKE_DIRECTORY)`/`file(LOCK)` will fail.

- *Mitigation:* default to a user-local cache. Treat `/usr/local` as a
  *read-only* source of pre-installed packages (via `find_package`), not a
  writable cache.

### 6.3 Supply-chain / tampering risk — **High**

A shared writable directory is an attractive target: if an attacker (or a
misbehaving script) can write to `~/.cache/gdm/glfw-3.4.0/`, every project that
reuses it compiles the injected code. The current existence check trusts the
directory contents unconditionally.

- *Mitigation:* content hashing (§4.5), and treating the cache as
  append-only/immutable once written. Document that the cache is trusted input.
  (GLAD already does a weaker form of integrity via its `CONFIG` file.)

### 6.4 Cache staleness & unbounded growth — **Medium**

"Latest version" resolution means each new upstream release adds a new
`<name>-<version>` directory; old ones are never removed. Over time the cache
grows without bound and may contain vulnerable versions.

- *Mitigation:* a `gdm cache clean` / age-based GC, and a documented policy that
  the cache is disposable (safe to delete; it will be re-populated).

### 6.5 Shadowing installed packages — **Medium**

If the shared cache is checked before `find_package`, a cached copy shadows a
system-installed package even when the system package is newer or patched.

- *Mitigation:* make the priority explicit and configurable
  (e.g. `GDM_PREFER_INSTALLED`), and log clearly which source won.

### 6.6 Cross-project contamination — **Medium**

If one project patches a dependency in place (or a dependency's own build writes
generated files into its source tree), all projects sharing that directory see
the change. GDM's model assumes pristine upstream sources.

- *Mitigation:* keep the cache read-only after population; direct users who need
  patches to the *vendored* `GDM_EXTERNAL_DIR` instead.

### 6.7 Build-tree isolation — **Low** (already handled)

`add_subdirectory()` of an out-of-tree source requires an explicit binary dir.
GDM already uses `${CMAKE_BINARY_DIR}/_gdm_deps/<name>-<version>/`, so two
projects compiling the same source do not collide. This must be preserved.

### 6.8 Toolchain/ABI — **Low** (source sharing only)

Because GDM shares *source*, not *binaries*, each project compiles with its own
compiler and flags. ABI mismatches are not an issue. (Sharing *build artifacts*
would be a different, much riskier design and is out of scope.)

### 6.9 Per-build download cache (verified limitation)

Two artifacts are currently stored **per build directory**, not in the shared
dir:

- `_pkg_archive` → `${CMAKE_BINARY_DIR}/_gdm_downloads/<name>-<tag>.tar.gz`
- `gl.xml` (for `gdm_fetch_glad_allEXT`) → `${CMAKE_BINARY_DIR}/_gdm_downloads/gl.xml`

So even with a shared `GDM_EXTERNAL_DIR`, the **archives themselves are still
downloaded per build dir** and are never shared. This is fine for disk (the
extracted source is shared), but means the shared dir alone does **not** give
offline builds of the *archive* — only of the extracted tree. If offline reuse
of archives matters, the download cache must also move into the shared
location. (This pushes the shared location's disk/IO requirements up somewhat,
but is still a win vs. the per-project status quo.)

---

## 7. Is it good design?

**Yes — with the caveats above.** The evaluation against alternatives:

| Approach | Reproducibility | Disk/network | Complexity | Verdict |
|----------|-----------------|--------------|------------|---------|
| Per-project vendoring (current) | Excellent | Poor | Low | Good for hermetic builds; wasteful at scale |
| Shared source cache (proposed) | Good (with hashing) | Excellent | Medium | **Best default for multi-project developers** |
| Shared *binary* cache | Poor (ABI) | Excellent | High | Rejected — ABI/toolchain hazards |
| Delegate to vcpkg/Conan | Good | Good | High (new dep) | Out of scope; GDM's value is zero-extra-tooling |

The proposed design is essentially a **content-keyed source cache**, which is the
industry-standard answer. GDM is unusually well-positioned for it because the
lock, out-of-tree binary dirs, and `CONFIG` keys already exist.

The honest caveat: the current implementation is a *name+version* cache, not a
true *content-addressed* cache. Name+version is sufficient for immutable release
tarballs, but it is weaker than Nix/Bazel-style content addressing. GLAD's
`CONFIG` file is the closest thing to content addressing in the codebase today.

---

## 8. Alternatives considered

1. **Do nothing (keep per-project `external/`).** Simplest, most hermetic, but
   duplicates disk/network and does not enable offline reuse.
2. **Symlink farm.** Point `GDM_EXTERNAL_DIR` at a shared dir via symlinks.
   Works today with zero code change, but inherits all §6 risks without the
   mitigations (no hashing, weak locking).
3. **Full content-addressed store (Nix/Bazel style).** Strongest guarantees,
   but a large rewrite and overkill for GDM's scope.
4. **Use an existing package manager.** Adds a heavy external dependency and
   contradicts GDM's "works without any package manager" value proposition.

---

## 9. Recommendations (phased)

**Phase 0 — Document & validate (no code).**
Confirm the shared-dir use case and agree on the cache location and priority.

**Phase 1 — Safe sharing with minimal change.**
- Add `GDM_CACHE_DIR` (default `~/.cache/gdm`), keep `GDM_EXTERNAL_DIR` for vendoring.
- Insert the cache into the resolution order (vendored → cache → installed → download).
- Move the lock file to a writable location and add per-package locks.

**Phase 2 — Integrity & robustness.**
- Add SHA-256 sidecars and verify on reuse.
- Split the lock: short registry lock + per-package lock during downloads;
  move the lock file off the cache so a read-only cache still works.
  (Atomic extract-then-rename is already implemented for both tarballs and GLAD.)
- Move the download cache (`_gdm_downloads`, `gl.xml`) into the shared dir so
  archives are reused too, not just extracted sources.

**Phase 3 — Hygiene.**
- Add cache GC (`gdm cache clean`, age-based pruning).
- Add a `GDM_PREFER_INSTALLED` option to control shadowing.
- Document the security model (cache is trusted, disposable input).

---

## 10. Open questions

1. Should the shared cache be **opt-in** or the **default**? (Recommend opt-in
   first, default later once hardened.)
2. Should `GDM_CACHE_DIR` and `GDM_EXTERNAL_DIR` be unified into one variable
   for backward compatibility, or kept separate?
3. Is name+version a sufficient cache key, or do we need content hashing for
   tarballs too (not just GLAD)?
4. How should CI handle the cache — per-runner persistent volume, or always
   cold? (Affects whether offline reuse is a real requirement.)
5. What is the GC policy — keep last N versions, keep versions younger than T,
   or manual only?

---

## 11. Appendix: code touchpoints

| File | Relevant code | Role in this design |
|------|---------------|---------------------|
| `CMakeLists.txt` | `GDM_EXTERNAL_DIR` default, `include(cmake/Dependencies.cmake)` | Entry point; where `GDM_CACHE_DIR` would be introduced |
| `cmake/Dependencies.cmake` | `gdm_use_or_fetch_package()`, `gdm_lock_guard()`, `GDM_LOCK_TIMEOUT` | Resolution order, locking, download/extract |
| `cmake/FetchGlad.cmake` | `gdm_fetch_glad()`, `gdm_fetch_glad_allEXT()`, `CONFIG` handling, `normalizeCheckStr()` | GLAD cache-key and reuse logic |
| `README.md` | "Dependency Resolution", "Configuration Options" | User-facing documentation to update |