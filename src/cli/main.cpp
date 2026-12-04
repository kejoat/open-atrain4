// openA4-cli entry point. Subcommands (import, identify, ...) are added by the M0 work packages.
#include <cstdio>
#include <string_view>

#include "oa4/core/version.hpp"

namespace {

void print_usage() {
    std::puts("usage: openA4-cli [--version | --help]");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view arg{argv[1]};
    if (arg == "--version") {
        std::printf("%.*s\n", static_cast<int>(oa4::version_string().size()), oa4::version_string().data());
        return 0;
    }
    if (arg == "--help" || arg == "-h") {
        print_usage();
        return 0;
    }
    std::fprintf(stderr, "openA4-cli: unknown argument '%.*s'\n", static_cast<int>(arg.size()), arg.data());
    print_usage();
    return 1;
}
