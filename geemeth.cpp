#include "frontend_stmt.hpp"
#include "frontend_expr.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace Geemeth;

int main(int argc, char** argv) {
    if (argc < 2) {
        writer().write_str("Usage: geemeth <script.gsl>\n");
        writer().flush();
        return 1;
    }

    std::ifstream file(argv[1]);
    if (!file.is_open()) {
        writer().write_str("Error: cannot open file\n");
        writer().flush();
        return 1;
    }
    std::stringstream ss;
    ss << file.rdbuf();

    std::string base_dir = std::filesystem::path(argv[1]).parent_path().string();
    if (base_dir.empty()) base_dir = ".";

    Lexer lexer(ss.str());
    auto tokens = lexer.tokenize();

    ExecutionEngine engine;
    Compiler compiler(std::move(tokens), base_dir);
    compiler.compile(engine);

    alignas(64) static int64_t stack[65536] = {0};
    engine.compile_and_run(compiler.funcs, stack);
    return 0;
}