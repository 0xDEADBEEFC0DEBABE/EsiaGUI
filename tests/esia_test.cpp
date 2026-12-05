// Esia - minimal test runner (see esia_test.hpp)
#include "esia_test.hpp"
#include <cstring>
#include <string>
#include <vector>

namespace esia::test
{
    namespace
    {
        struct Entry
        {
            const char* suite;
            const char* name;
            TestFn fn;
        };
        std::vector<Entry>& Registry()
        {
            static std::vector<Entry> r;
            return r;
        }
        int gFailures = 0;
        int gCurrentFailures = 0;
    }

    Registrar::Registrar(const char* suite, const char* name, TestFn fn) { Registry().push_back({suite, name, fn}); }

    void Fail(const char* file, int line, const char* expr)
    {
        ++gFailures;
        ++gCurrentFailures;
        std::fprintf(stderr, "  %s:%d: check failed: %s\n", file, line, expr);
    }

    int Failures() { return gFailures; }
}

// ThreadSanitizer builds (the linux-clang-tsan preset, docs/THREADING.md): Mesa's software drivers - lavapipe, and
// llvmpipe behind OpenGL - and the LLVM they compile shaders with on their worker threads are not built with it, and
// those threads hand work to each other through futexes it does not see, so it takes the drivers' own memcpy / memset
// and LLVM's compares in those threads for races. Reports with a frame in one of those libraries are dropped
// (TSAN_OPTIONS=suppressions=<file> adds more).
#if defined(__SANITIZE_THREAD__)
#define ESIA_TEST_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define ESIA_TEST_TSAN 1
#endif
#endif
#if defined(ESIA_TEST_TSAN)
extern "C" const char* __tsan_default_suppressions()
{
    return "race:libvulkan_lvp.so\n"
           "race:libgallium\n"
           "race:libLLVM\n";
}
#endif

int main(int argc, char** argv)
{
    using namespace esia::test;
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const Entry& e : Registry())
    {
        const std::string full = std::string(e.suite) + "." + e.name;
        if (filter && full.find(filter) == std::string::npos)
            continue;
        gCurrentFailures = 0;
        e.fn();
        ++run;
        if (gCurrentFailures)
        {
            ++failed;
            std::fprintf(stderr, "[FAIL] %s\n", full.c_str());
        }
        else
            std::printf("[ ok ] %s\n", full.c_str());
    }
    std::printf("%d test(s), %d failed\n", run, failed);
    return failed == 0 && run > 0 ? 0 : 1;
}
