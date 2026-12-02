#include "../ConsoleMetrics.hpp"
#include <cassert>
#include <string>

int main() {
    using namespace std::string_literals;
    auto* file = std::tmpfile();
    assert(file);
    auto whole = "CASE metrics {\"frames\":150}"s;
    auto first = "CASE metrics-part 15 1/2 "s + std::string(3400, 'a');
    auto second = "CASE metrics-part 15 2/2 "s + std::string(775, 'b');
    for (const auto& line : {"CASE station loaded"s, whole, first, second, "CASE metrics-partial unrelated"s})
        caseWriteMetrics(file, line.c_str());
    caseWriteMetrics(file, nullptr);
    std::rewind(file);
    std::string captured;
    for (int c; (c = std::fgetc(file)) != EOF;) captured.push_back(static_cast<char>(c));
    std::fclose(file);
    assert(captured == whole + "\n" + first + "\n" + second + "\n");
}
