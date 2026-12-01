#include "../Module/OutputCapture.h"
#include <cstdlib>
#include <cwchar>

int main() {
    std::setlocale(LC_CTYPE, "C");
    const std::string OriginalCtype = std::setlocale(LC_CTYPE, nullptr);
    const std::string OriginalNumeric = std::setlocale(LC_NUMERIC, nullptr);
    const int OriginalThreadMode = _configthreadlocale(0);
    std::string Chunks;
    int Narrow = 0, Error = 0, Wide = 0;
    const auto Output = Module::CaptureOutputStreaming([&] {
        Narrow = std::printf("printf-output\n");
        Error = std::fprintf(stderr, "stderr-output\n");
        std::cout << "cout-output" << std::endl;
        std::cerr << "cerr-output" << std::endl;
        Wide = std::wprintf(L"wide-output 中文\n");
    }, [&](const std::string &Chunk) { Chunks += Chunk; });
    const bool Passed = Narrow > 0 && Error > 0 && Wide > 0 &&
        Output.find("printf-output\n") != std::string::npos &&
        Output.find("stderr-output\n") != std::string::npos &&
        Output.find("cout-output\n") != std::string::npos &&
        Output.find("cerr-output\n") != std::string::npos &&
        Output.find("wide-output 中文\n") != std::string::npos &&
        Output.find('\0') == std::string::npos && Chunks == Output &&
        OriginalCtype == std::setlocale(LC_CTYPE, nullptr) &&
        OriginalNumeric == std::setlocale(LC_NUMERIC, nullptr) &&
        OriginalThreadMode == _configthreadlocale(0);
    std::puts(Passed ? "PASS: module printf/cout/stderr/wprintf Unicode capture and locale restoration"
                     : "FAIL: module mixed output capture");
    return Passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
