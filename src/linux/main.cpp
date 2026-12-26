#include "Window.h"

#include <filesystem>
#include <iostream>
#include <map>

namespace {

int report(const std::string& path) {
    std::map<std::string, dsa::Item> rows;
    std::atomic<bool> cancel{false};
    auto result = dsa::scan(path, cancel, [&](std::vector<dsa::Item> batch) {
        for (auto& item : batch) rows.insert_or_assign(item.name, std::move(item));
    });
    if (!result.error.empty()) {
        std::cerr << dsa::display(path) << ": " << result.error << '\n';
        return 1;
    }
    dsa::Totals total;
    std::cout << "allocated\tapparent\terrors\tmounts\ttype\tname\n";
    for (const auto& [name, item] : rows) {
        total.add(item);
        std::cout << item.allocated << '\t' << item.apparent << '\t' << item.errors << '\t'
                  << item.mounts << '\t' << dsa::typeText(item) << '\t' << dsa::display(name) << '\n';
    }
    std::cout << total.allocated << '\t' << total.apparent << '\t' << total.errors << '\t'
              << total.mounts << "\tTotal\t" << dsa::display(path) << '\n';
    return total.errors ? 2 : 0;
}

} // namespace

int main(int argc, char** argv) {
    int index = 1;
    const bool scan = argc > 1 && std::string(argv[1]) == "--scan";
    if (scan) ++index;
    if (argc > index && std::string(argv[index]) == "--") ++index;
    else if (argc > index && argv[index][0] == '-') {
        std::cout << "Usage: disk-space-analyzer [--scan] [--] [DIRECTORY]\n"
                     "  --scan  Print tab-separated byte counts without opening a window.\n";
        return std::string(argv[index]) == "--help" ? 0 : 1;
    }
    if (argc > index + 1) {
        std::cerr << "Expected one directory.\n";
        return 1;
    }
    std::error_code ec;
    auto path = std::filesystem::absolute(argc > index ? argv[index] : g_get_home_dir(), ec);
    if (ec) {
        std::cerr << ec.message() << '\n';
        return 1;
    }
    if (scan) return report(path.native());

    g_set_prgname("io.github.FrankeyLing.DiskSpaceAnalyzer");
    g_set_application_name("Disk Space Analyzer");
    if (!gtk_init_check(nullptr, nullptr)) {
        std::cerr << "Cannot open a display. Use --scan for a text report.\n";
        return 1;
    }
    dsa::Window window(path.native());
    gtk_main();
    return 0;
}
