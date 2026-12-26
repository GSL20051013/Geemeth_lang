#include "frontend/compiler.hpp"

using namespace Geemeth;

int main(int argc, char** argv) {
    if (argc < 2) { writer().write_str("Usage: geemeth <script.gsl>\n"); writer().flush(); return 1; }
    g_cli_argc = argc;
    g_cli_argv = argv;

    std::string source;
    if (!FileReader::read_all(argv[1], source)) { writer().write_str("Error: cannot open file\n"); writer().flush(); return 1; }

    ExecutionEngine engine;
    GeemethCompiler compiler(source, FileReader::extract_dir(argv[1]));
    compiler.compile(engine);

    alignas(64) static int64_t stack[65536] = {0};
    engine.compile_and_run(compiler.funcs(), stack);
    return 0;
}
