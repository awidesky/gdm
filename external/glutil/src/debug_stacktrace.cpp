#if GDM_DEBUG

#include <glutil/gl.hpp>
#include <glutil/debug_stacktrace.hpp>

#include <cpptrace/cpptrace.hpp>
#include <cpptrace/formatting.hpp>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <regex>

#include <cstdio>    // FILE, stdout, stderr, fileno
#include <cstdlib>   // getenv
#include <cstring>   // strcmp
#ifdef _WIN32
#include <io.h>      // _isatty, _fileno
#else
#include <unistd.h>  // isatty
#endif


namespace glutil::debug {
namespace {

// Environment variable names
constexpr const char* kForce   = "FORCE_COLOR";   // force-color.org informal standard
constexpr const char* kNoColor = "NO_COLOR";      // no-color.org informal standard

// Cross-platform safe getenv wrapper
// _dupenv_s only with MSVC (it silences C4996 there).
const char* safe_getenv(const char* name) {
#ifdef _MSC_VER
    size_t len = 0;
    char* buf = nullptr;
    if (_dupenv_s(&buf, &len, name) == 0 && buf) {
        // Note: buf is allocated by _dupenv_s, caller must free
        // We'll use a static thread_local buffer to avoid leaks
        static thread_local std::string cached;
        cached = buf;
        free(buf);
        return cached.c_str();
    }
    return nullptr;
#else
    return std::getenv(name);
#endif
}

// Present, non-empty, and not literally "0"
bool envSet(const char* name) {
    const char* v = safe_getenv(name);
    return v && *v && std::strcmp(v, "0") != 0;
}

// cout/cerr/clog are the only std streams reliably mappable to an fd:
// libc++ backs them with internal __stdoutbuf, and sync_with_stdio(false)
// swaps the buffer type at runtime, so rdbuf() probing is not dependable.
FILE* fileOf(std::ostream& out) {
    if(&out == &std::cout) return stdout;
    if(&out == &std::cerr || &out == &std::clog) return stderr;
    return nullptr;
}

bool isTerminal(FILE* f) {
#ifdef _WIN32
    return _isatty(_fileno(f)) != 0;
#else
    return isatty(fileno(f)) != 0;
#endif
}

bool resolveColor(ColorMode mode, std::ostream& out) {
    if(mode == ColorMode::Always) return true;
    if(mode == ColorMode::Never)  return false;
    // Auto: use environment + stream detection
    if(envSet(kNoColor)) return false;                            // 1. NO_COLOR (highest priority)
    if(envSet(kForce)) return true;                               // 2. FORCE_COLOR
    if(envSet("XCODE_VERSION_ACTUAL") && !envSet("TERM_PROGRAM")) return false; // 3. Xcode console (but not Terminal.app/iTerm)
    if(const char* t = safe_getenv("TERM"); t && !std::strcmp(t, "dumb")) return false; // 4. TERM=dumb
    const FILE* f = fileOf(out);                                  // 5. Real terminal check
    return f && isTerminal(const_cast<FILE*>(f));
}

// True when path names glutil's src/<file> (separator-insensitive suffix match, so it
// works for "/.../external/glutil/src/x.cpp" as well as "C:\\...\\glutil\\src\\x.cpp").
// A user file that merely has the same name (e.g. their own debug_callback.cpp) does not match.
bool isGlutilSource(std::string_view path, std::string_view file) {
    const std::string_view parts[] = {file, "src", "glutil"};
    std::size_t end = path.size();
    for (std::string_view part : parts) {
        if (end < part.size()) return false;
        const std::size_t begin = end - part.size();
        if (path.substr(begin, part.size()) != part) return false;
        if (part == "glutil") return begin == 0 || path[begin - 1] == '/' || path[begin - 1] == '\\';
        if (begin == 0 || (path[begin - 1] != '/' && path[begin - 1] != '\\')) return false;
        end = begin - 1;
    }
    return false;
}

// A frame belongs to the GL debug-callback machinery when its function is one of
// these. Matching on the symbol name (prefix) instead of counting frames keeps this
// correct under optimization: an inlined callee still gets its own (inline) frame
// from cpptrace, a tail-called wrapper is simply absent, and compiler suffixes such
// as ".constprop.0" / "[clone .cold]" are absorbed by the prefix match.
// glutil's own code that calls GL (shader.cpp, ...) is deliberately NOT listed:
// its GL calls are reported at their own location.
bool isInternalFrame(const cpptrace::stacktrace_frame& frame) {
    static constexpr std::string_view kPrefixes[] = {
        "glutil::debug::callbacks::",
        "glutil::debug::printStackTrace",
        "glutil::debug::stringStackTrace",
        "glutil::debug::getCalledGLfunctionName",
        // glad wrappers come from DWARF ("glad_debug_impl_X") when debug info is reachable,
        // and from the symbol table otherwise, where Mach-O adds
        // a leading underscore ("_glad_debug_impl_X"). Both must match.
        "glad_debug_impl_",
        "_glad_debug_impl_",
    };
    const std::string_view symbol = frame.symbol;
    for (std::string_view prefix : kPrefixes)
        if (symbol.substr(0, prefix.size()) == prefix) return true;
    // The GL-callback functions are static functions of debug_callback.cpp. Clang names
    // them "glutil::debug::callbacks::fullPostCallback(...)", but GCC emits no qualified
    // (linkage) name for internal-linkage functions, so with MinGW cpptrace reports a bare
    // "fullPostCallback". Match those frames by their source file, which every toolchain
    // reports the same way (needs line info, as getCalledGLfunctionName does anyway).
    if (isGlutilSource(frame.filename, "debug_callback.cpp")) return true;
    return false;
}

// How many extra frames are captured so the internal ones at the top can be found.
// cpptrace's max_depth counts physical frames from the top, so the capture must cover
// every physical internal frame (P) on top of skip + depth. P cannot be known before the
// frames are resolved, so these are upper bounds of P. Optimization only removes physical
// frames (inlining, tail calls) and never adds any, so P is bounded by the call graph:
//   getCalledGLfunctionName: only called from callbacks::autoLabelGLObjects,
//     callbacks::autoPostInspcector (both via fullPostCallback) and fullPostCallback itself:
//     max P = 4 (this, autoLabel/autoPost, fullPostCallback, glad wrapper). If exceeded,
//     every captured frame is internal and the result is "unknown source location".
//   printStackTrace / stringStackTrace: max P = 6, from a GL error inside a GL call that a
//     callback makes itself (this, checkGLErrorPostCallback, glad wrapper, autoPost/autoLabel,
//     fullPostCallback, glad wrapper). If exceeded, the trace only gets shorter.
// Every resolved frame costs (tens to 100+ us), so no extra margin is added; a deeper
// call path must raise these. gdm_benchmarks' stacktrace --verify checks P <= K per path.
constexpr std::size_t kInternalScanDepthGetCalled = 4;
constexpr std::size_t kInternalScanDepthPrint = 6;

// Drops the leading run of internal frames, then extraSkip more, and keeps at most
// depth frames. trace must have been captured inside one of the public functions
// below (never inside a helper), so its top frame is always an internal one.
// Returns false when that top frame is not recognized: the binary carries no usable
// symbols, nothing can be classified, and trace is left untouched.
bool keepCallerFrames(cpptrace::stacktrace& trace, int extraSkip, int depth) {
    auto& frames = trace.frames;
    if (frames.empty() || !isInternalFrame(frames.front())) return false;

    auto firstUser = std::find_if_not(frames.begin(), frames.end(), isInternalFrame);
    const auto remaining = static_cast<std::size_t>(frames.end() - firstUser);
    firstUser += static_cast<std::ptrdiff_t>(
        std::min<std::size_t>(remaining, static_cast<std::size_t>(std::max(extraSkip, 0))));
    frames.erase(frames.begin(), firstUser);

    const auto keep = static_cast<std::size_t>(std::max(depth, 0));
    if (frames.size() > keep) frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(keep), frames.end());
    return true;
}

// Frames to capture: the internal ones + what the caller asked to skip + what it wants.
std::size_t captureDepth(std::size_t internalScanDepth, int skip, int depth) {
    return internalScanDepth + static_cast<std::size_t>(std::max(skip, 0))
                             + static_cast<std::size_t>(std::max(depth, 0));
}

// getCalledGLfunctionName() result cache.
// Key: skip + the raw return addresses of the frames getCalledGLfunctionName captures
// (itself, the callbacks, glad's wrapper, the user's GL call site). Same addresses means
// the same call instructions, so they always resolve to the same result. On a hit nothing
// is resolved (no symbol / DWARF / snippet work); only the raw unwind (< 1 us) is paid.
// One entry per distinct call path (bounded by the program's code); never evicted.
using CallSiteKey = std::vector<cpptrace::frame_ptr>;
struct CallSiteKeyHash {
    std::size_t operator()(const CallSiteKey& key) const noexcept {
        std::size_t h = static_cast<std::size_t>(14695981039346656037ull); // FNV-1a
        for (cpptrace::frame_ptr p : key) {
            h ^= static_cast<std::size_t>(p);
            h *= static_cast<std::size_t>(1099511628211ull);
        }
        return h;
    }
};
struct CallSiteCache {
    std::mutex mutex;
    std::unordered_map<CallSiteKey, std::string, CallSiteKeyHash> map;
};
// Intentionally leaked, so GL calls made from static destructors still find it.
CallSiteCache& callSiteCache() {
    static CallSiteCache* cache = new CallSiteCache();
    return *cache;
}

// Resolved trace -> "file:line -> code" (the former body of getCalledGLfunctionName).
std::string describeCallSite(cpptrace::stacktrace& trace, int skip) {
    // No symbols means no file/line either, so there is nothing to report.
    if (!keepCallerFrames(trace, skip, 1) || trace.frames.empty()) return "unknown source location";

    const cpptrace::stacktrace_frame& frame = trace.frames.front();
    if (!frame.line.has_value() || frame.filename.empty()) return "unknown source location";

    // get_snippet returns "       > 39: glBufferData(GL_ARRAY_BUFFER, ...);"
    // or "" when the source file is not available (e.g. artifact run on another machine)
    std::string code;
    std::string snippet = cpptrace::get_snippet(frame.filename, frame.line.value(), 0, false);
    std::size_t marker = snippet.find('>');
    if (marker != std::string::npos) {
        std::size_t colon = snippet.find(':', marker);
        if (colon != std::string::npos) {
            code = snippet.substr(colon + 1);
            const char* ws = " \t\r\n";
            std::size_t begin = code.find_first_not_of(ws);
            std::size_t end = code.find_last_not_of(ws);
            if (begin == std::string::npos) {
                code.clear();
            } else {
                code = code.substr(begin, end - begin + 1);
            }
        }
    }

    std::string location = cpptrace::basename(frame.filename) + ":" + std::to_string(frame.line.value());
    return code.empty() ? location : location + " -> " + code;
}

} // namespace

bool colorForced() {
    return envSet(kForce);
}

bool colorEnabled(std::ostream& out) {
    return resolveColor(ColorMode::Auto, out);
}

void printStackTrace(std::ostream& out, std::string header, int skip, int depth, bool snippets,
                     int snippet_context, ColorMode color) {
    const bool useColor = resolveColor(color, out);
    cpptrace::stacktrace trace = cpptrace::stacktrace::current(0, captureDepth(kInternalScanDepthPrint, skip, depth));
    if (!keepCallerFrames(trace, skip, depth)) {
        out << "[glutil] no symbols available: internal frames cannot be skipped, raw trace follows\n";
    }
    cpptrace::formatter{}
      .header(header)                                     // header
      .colors(useColor ? cpptrace::formatter::color_mode::always
                       : cpptrace::formatter::color_mode::none) // policy decided here, never 'automatic'
      .addresses(cpptrace::formatter::address_mode::raw)  // Adress: raw / object / none
      .paths(cpptrace::formatter::path_mode::basename)    // Path: full / basename
      .snippets(snippets)                                 // source snippet
      .snippet_context(snippet_context)                   // How many lines of source context to show in a snippet
      .columns(true)                                      // column number enable
      .print(out, trace);
}

std::string stringStackTrace(std::string header, int skip, int depth, bool snippets,
                             int snippet_context, ColorMode color) {
    const bool useColor = (color == ColorMode::Always) || (color == ColorMode::Auto && colorForced());
    std::ostringstream ss;
    cpptrace::stacktrace trace = cpptrace::stacktrace::current(0, captureDepth(kInternalScanDepthPrint, skip, depth));
    if (!keepCallerFrames(trace, skip, depth)) {
        ss << "[glutil] no symbols available: internal frames cannot be skipped, raw trace follows\n";
    }
    cpptrace::formatter{}
      .header(header)                                     // header
      .colors(useColor ? cpptrace::formatter::color_mode::always
                       : cpptrace::formatter::color_mode::none)
      .addresses(cpptrace::formatter::address_mode::raw)  // Adress: raw / object / none
      .paths(cpptrace::formatter::path_mode::basename)    // Path: full / basename
      .snippets(snippets)                                 // source snippet
      .snippet_context(snippet_context)                   // How many lines of source context to show in a snippet
      .columns(true)                                      // column number enable
      .print(ss, trace);
    return ss.str();
}

std::string getCalledGLfunctionName(int skip) {
    // Unwind only: return addresses, no symbol resolution. Must stay in this function's
    // body so that frame 0 is getCalledGLfunctionName itself (the same frames as before).
    cpptrace::raw_trace raw = cpptrace::generate_raw_trace(0, captureDepth(kInternalScanDepthGetCalled, skip, 1));
    CallSiteKey key;
    key.reserve(raw.frames.size() + 1);
    key.push_back(static_cast<cpptrace::frame_ptr>(skip));
    key.insert(key.end(), raw.frames.begin(), raw.frames.end());

    CallSiteCache& cache = callSiteCache();
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (auto it = cache.map.find(key); it != cache.map.end()) return it->second; // hit
    }
    // Miss: resolve exactly the captured frames (the same work as without the cache),
    // outside the lock. Two threads missing at once both resolve; emplace keeps one.
    cpptrace::stacktrace trace = raw.resolve();
    std::string result = describeCallSite(trace, skip);
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        cache.map.emplace(std::move(key), result);
    }
    return result;
}
} // namespace glutil::debug
#endif