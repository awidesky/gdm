/*
 * OBJ loading regression test: glutil::ModelLoader::loadOBJ() needs no GL context.
 *
 * Every case writes its OBJ/MTL files into a fresh temporary directory and checks
 * what loadOBJ() makes of them. They pin down what the pinned tiny_obj_loader and
 * glutil's loader must keep doing, so a change of either shows up here:
 *   - UTF-8 BOM and CRLF line endings
 *   - a comment after the indices of an 'f' line
 *   - out-of-range indices: loaded, with a warning
 *   - non-ASCII directory and file names
 */

#include <glutil/logging.hpp>
#include <glutil/model.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

static int failures = 0;
static int skipped = 0;

static void check(bool ok, const std::string& title, const std::string& detail = {}) {
    if (ok) {
        std::cout << "[OK]   " << title << '\n';
    } else {
        ++failures;
        std::cerr << "[FAIL] " << title << (detail.empty() ? "" : ": " + detail) << '\n';
    }
}

static fs::path fromUtf8(const std::string& utf8) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return fs::u8path(utf8);
#endif
}

static void write(const fs::path& file, const std::string& content) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << content;
}

static const char* kTriangle = "v 0 0 0\nv 1 0 0\nv 1 1 0\n";

int main() {
    glutil::Logger::outLogger().enable(false);   // loadOBJ's own progress lines are noise here

    const fs::path root = fs::temp_directory_path() / "glutil_modelLoaderTest";
    std::error_code ec;
    fs::remove_all(root, ec);

    {   // BOM + CRLF: the BOM must not swallow the first 'v' line
        write(root / "bom" / "m.obj", "\xEF\xBB\xBFv 0 0 0\r\nv 1 0 0\r\nv 1 1 0\r\nf 1 2 3\r\n");
        const auto m = glutil::ModelLoader::loadOBJ(root / "bom" / "m.obj");
        const bool ok = m.ok && m.meshes.size() == 1 && m.meshes[0].vertexCount() == 3 &&
                        m.meshes[0].vertices[1].x == 1.0f && m.meshes[0].vertices[2].y == 1.0f;
        check(ok && m.warn.empty(), "UTF-8 BOM and CRLF", m.error + m.warn);
    }
    {   // "f ... # comment" (rc13 and older fail the whole file on it)
        write(root / "comment" / "m.obj", std::string(kTriangle) + "v 0 1 0\nf 1 2 3 4 # a quad\n");
        const auto m = glutil::ModelLoader::loadOBJ(root / "comment" / "m.obj");
        check(m.ok && m.meshes.size() == 1 && m.meshes[0].indexCount() == 6, "comment after face indices", m.error);
    }
    {   // an index past the end is reported, and its vertex reads as zero
        write(root / "range" / "m.obj", std::string(kTriangle) + "f 1 2 9\n");
        const auto m = glutil::ModelLoader::loadOBJ(root / "range" / "m.obj");
        check(m.ok && m.warn.find("out of bounds") != std::string::npos, "out-of-range index warns", m.error + m.warn);
    }
    {   // non-ASCII names, through pathResolve, the OBJ, the MTL and the texture path.
        // Latin-1 letters, in UTF-8 here (escaped, so no source charset matters): the
        // files name each other in UTF-8, while Windows hands glutil the ANSI code
        // page, so this also covers the conversions between the two. The names are
        // "modele e", "cube.obj", "materiau.mtl" and "texture.png", accented.
        const std::string dirName = "mod\xC3\xA8le \xC3\xA9";
        const std::string objName = "cub\xC3\xA9.obj";
        const std::string mtlName = "mat\xC3\xA9riau.mtl";
        const std::string texName = "textur\xC3\xA9.png";
        const fs::path dir = root / fromUtf8(dirName);
        write(dir / fromUtf8(objName), "mtllib " + mtlName + "\n" + kTriangle + "usemtl m\nf 1 2 3\n");
        write(dir / fromUtf8(mtlName), "newmtl m\nmap_Kd " + texName + "\n");
        // glutil's paths are std::string, which on Windows means the ANSI code page;
        // where that cannot hold these names, loading them is expected to fail.
        bool representable = true;
        try {
            (void)(dir / fromUtf8(objName)).string();
            (void)(dir / fromUtf8(texName)).string();
        } catch (const std::system_error&) {
            representable = false;
        }
        if (!representable) {
            ++skipped;
            std::cout << "[SKIP] non-ASCII names: not representable in this system's code page\n";
        } else {
            const auto m = glutil::ModelLoader::loadOBJ(dir / fromUtf8(objName));
            // resolved paths are canonical (on macOS the temp dir is under /private)
            const bool ok = m.ok && m.meshes.size() == 1 && !m.meshes[0].diffuseTexturePath.empty() &&
                            fs::weakly_canonical(fs::path(m.meshes[0].diffuseTexturePath)) ==
                              fs::weakly_canonical(dir / fromUtf8(texName));
            check(ok, "non-ASCII names",
                  m.error + m.warn + " texture=" + (m.meshes.empty() ? "" : m.meshes[0].diffuseTexturePath));
        }
    }

    fs::remove_all(root, ec);

    if (failures > 0) {
        std::cerr << "\n[SUMMARY] " << failures << " test(s) FAILED\n";
    } else {
        std::cout << "\n[SUMMARY] All tests PASSED" << (skipped ? " (" + std::to_string(skipped) + " skipped)" : "") << '\n';
    }
    return failures > 0 ? 1 : 0;
}
