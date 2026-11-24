GDM - OpenGL Dependency Manager

**TL;DR:** For my university capstone team project, we made GDM(OpenGL Dependency Manager) - a small CMake project that resolves your OpenGL libraries (`glfw`/`freeglut` + `glad`/`glew` + `glm` + a debug utility called `glutil`) automatically.


## The problem we wanted to solve in OpenGL project setup

most

Every OpenGL project starts the same way:

- You need a **window backend** (GLFW or FreeGLUT), an **OpenGL loader** (GLAD or GLEW), and usually **GLM**.
- Each one has its **own build system**, its **own versioning**, and its **own quirks**.
- On **Windows** you reach for vcpkg. On **macOS** you use Homebrew. On **Linux** you pray to apt.
- The versions each package manager ships are **different** — sometimes they're old, sometimes the package isn't there at all.
- So you end up **vendoring sources** into your repo (ugly, bloats history), or maintaining a pile of **platform-specific CMake** with `if(WIN32)` / `if(APPLE)` spaghetti.
- And if a teammate's machine doesn't have the exact package version you pinned? **Build breaks.** Welcome to "works on my machine."

Even "just use GLAD" is a hassle — you go to the website, pick API/profile/extensions, download a zip, extract it, and pray it matches what everyone else on the team downloaded.

### How GDM solves it

**You declare your dependencies once**, with the version and options you actually want:

```cmake
# Minimal — defaults are glfw + glad(GL 4.6 core) + glm
add_subdirectory(external/gdm)

add_executable(my_app src/main.cpp)
target_link_libraries(my_app PRIVATE gdm::deps)
```

Or with full control:

```cmake
set(GDM_WINDOW_BACKEND  "glfw"    CACHE STRING "" FORCE)
set(GDM_GLFW_VERSION    "3.4.0"   CACHE STRING "" FORCE)
set(GDM_GL_LOADER       "glad"    CACHE STRING "" FORCE)
set(GDM_GLAD_API        "4.6"     CACHE STRING "" FORCE)
set(GDM_GLAD_PROFILE    "core"    CACHE STRING "" FORCE)
set(GDM_USE_GLM         ON        CACHE BOOL   "" FORCE)

add_subdirectory(external/gdm)

add_executable(my_app src/main.cpp)
target_link_libraries(my_app PRIVATE gdm::deps)
```

Then GDM, **at configure time**, does the resolution for you:

1. **Prefer installed packages** — it tries `find_package` first.
2. **Fall back to downloading** — if the package isn't installed (or the version is wrong), it pulls the exact source tarball into `external/` and builds it for you.
3. **Expose clean targets** — you always link `gdm::deps` (or `gdm::window`, `gdm::loader`, `gdm::math`, …), no matter *which* provider ended up being used.

The result: the **same `CMakeLists.txt`** works on Windows, macOS, and Linux — with a system-installed lib, a brew/apt/vcpkg install, or a totally clean machine with nothing installed. Your project code just gets feature macros (`GDM_HAS_GLFW`, `GDM_HAS_GLAD`, `GDM_HAS_GLM`, …) to gate includes.

---

### Things I'm most proud of

- **No external tools.** It's just CMake + `curl`. No Python scripts, no conan, no vcpkg manifest to keep in sync.
- **Bring your own backend.** It's not opinionated — pick GLFW *or* FreeGLUT, GLAD *or* GLEW, or skip them entirely (`none`).
- **`glew-glad` hybrid mode.** Get the GLEW API you already wrote against, but backed by GLAD's function loading — so you get `GL_KHR_debug` support and all the debugging features for free, without changing a line of your GLEW-style code. (At CMake time it generates a fake `glew.h` that strips GLEW's function pointers and injects GLAD's headers. This was the hardest part to get right.)
- **It ships with GLUtil** — a small utility library that gives you RAII shader/program wrappers, OBJ/texture loaders, and a genuinely nice GL debug system: auto GL object labeling, leak detection, and error logs with **C++ stack traces** (it even aggregates repeated identical errors so your log doesn't get spammed).

```cpp
#include <glutil/gl.hpp>   // pulls in glfw + glad headers, auto-inits debug in debug builds

glfwInit();
GLFWwindow* window = glfwCreateWindow(800, 600, "hello", nullptr, nullptr);
glfwMakeContextCurrent(window);
if (!gladLoadGL((GLADloadfunc)glfwGetProcAddress)) return -1;

// Buggy call → debug callback prints the error WITH a stack trace automatically.
glBindTexture(GL_TEXTURE_2D, 99999);
```

---

### Links

- Repo: **https://github.com/awidesky/gdm** (MIT)
- Requires CMake ≥ 3.24, C++17

---

## Comment section (post as a comment)

**Why not just use vcpkg/conan?**

Those are great package managers, but they're a *separate tool* you have to install, set up, and keep in sync across every dev machine and CI runner. GDM lives *inside* CMake — one less moving part. It also tries `find_package` first, so if you *do* have vcpkg/brew/apt in the picture, GDM happily uses what's already there and only downloads when needed.

**Does it vendor the code into my repo?**

No. It downloads into `${GDM_EXTERNAL_DIR}` (defaults to your `external/` folder), which you can gitignore. Your repo stays clean.

**Is it only for OpenGL?**

Currently yes — GLFW/FreeGLUT/GLAD/GLEW/GLM + the bundled GLUtil. The `gdm_use_or_fetch_package()` resolution pattern is generic though, so adding more providers is mostly "write a small CMake recipe."

**Does it work on CI?**

That's exactly what it's for — a clean container with nothing installed will just download and build everything, pinning the exact versions you asked for. No more "installs GLEW 2.2 on this runner but 2.3 on my laptop."

---

## Checklist before posting

- [ ] Replace GitHub link with the real URL if different
- [ ] Pick one title (option 1 is punchiest)
- [ ] Trim the body — Reddit readers skim. Consider cutting the "things I'm proud of" list down to 3 items if posting to r/opengl
- [ ] Add a screenshot/gif of the debug stack-trace output in action — visual posts do much better on r/opengl and r/cpp
- [ ] Cross-post consideration: r/opengl (most relevant), r/cmake (smaller but very on-topic), r/cpp (biggest reach)
