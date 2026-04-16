// xsearch.cpp - 跨平台目录树及搜索工具 (修复符号链接循环问题)
// 编译: g++ -std=c++17 -O2 -o xsearch xsearch.cpp   (Linux)
//       g++ -std=c++17 -O2 -static -o xsearch.exe xsearch.cpp   (Windows MinGW)

#include <iostream>
#include <fstream>
#include <filesystem>
#include <string>
#include <vector>
#include <algorithm>
#include <iomanip>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <clocale>
#endif

namespace fs = std::filesystem;

// 全局配置
struct Config {
    int max_depth = -1;
    bool only_dirs = false;
    bool show_all = false;
    bool human_readable = false;
    std::string charset = "utf-8";
    std::string find_pattern;
    std::string output_file;
    std::string output_encoding = "utf-8";
};

#ifdef _WIN32
std::string convert_encoding(const std::string& input, UINT from_cp, UINT to_cp) {
    if (input.empty()) return "";
    int wlen = MultiByteToWideChar(from_cp, 0, input.c_str(), (int)input.size(), nullptr, 0);
    if (wlen == 0) return input;
    std::wstring wstr(wlen, L'\0');
    MultiByteToWideChar(from_cp, 0, input.c_str(), (int)input.size(), &wstr[0], wlen);
    int len = WideCharToMultiByte(to_cp, 0, wstr.c_str(), wlen, nullptr, 0, nullptr, nullptr);
    if (len == 0) return input;
    std::string result(len, '\0');
    WideCharToMultiByte(to_cp, 0, wstr.c_str(), wlen, &result[0], len, nullptr, nullptr);
    return result;
}

std::string to_output_encoding(const std::string& utf8_str, const std::string& target_enc) {
    if (target_enc == "gbk") {
        return convert_encoding(utf8_str, CP_UTF8, CP_ACP);
    }
    return utf8_str;
}
#else
std::string to_output_encoding(const std::string& utf8_str, const std::string& target_enc) {
    if (target_enc == "gbk") {
        static bool warned = false;
        if (!warned) {
            std::cerr << "Warning: 'gbk' encoding not fully supported on Linux, output may be garbled. Using UTF-8." << std::endl;
            warned = true;
        }
    }
    return utf8_str;
}
#endif

std::string human_size(uintmax_t bytes) {
    const char* suffixes[] = {"B", "K", "M", "G", "T"};
    int i = 0;
    double size = static_cast<double>(bytes);
    while (size >= 1024.0 && i < 4) {
        size /= 1024.0;
        i++;
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << size << suffixes[i];
    return oss.str();
}

// 递归遍历目录，跳过符号链接以避免循环
void walk(const fs::path& dir, const std::string& prefix, int depth,
          const Config& cfg, std::vector<fs::path>& matches, std::ostream& out) {
    if (cfg.max_depth != -1 && depth > cfg.max_depth) return;

    std::vector<fs::directory_entry> entries;
    try {
        for (const auto& entry : fs::directory_iterator(dir)) {
            bool is_hidden = false;
            std::string filename = entry.path().filename().string();
            if (!filename.empty() && filename[0] == '.') {
                is_hidden = true;
            }
            if (!cfg.show_all && is_hidden) continue;
            if (cfg.only_dirs && !entry.is_directory()) continue;
            entries.push_back(entry);
        }
    } catch (const fs::filesystem_error& e) {
        std::string err_msg = prefix + "[error: " + e.what() + "]";
        out << to_output_encoding(err_msg, cfg.output_encoding) << std::endl;
        return;
    }

    std::sort(entries.begin(), entries.end(),
        [](const fs::directory_entry& a, const fs::directory_entry& b) {
            if (a.is_directory() != b.is_directory())
                return a.is_directory() > b.is_directory();
            std::string aname = a.path().filename().string();
            std::string bname = b.path().filename().string();
            std::transform(aname.begin(), aname.end(), aname.begin(), ::tolower);
            std::transform(bname.begin(), bname.end(), bname.begin(), ::tolower);
            return aname < bname;
        });

    for (size_t i = 0; i < entries.size(); ++i) {
        bool is_last = (i == entries.size() - 1);
        std::string connector;
        if (cfg.charset == "ascii") {
            connector = is_last ? "`-- " : "|-- ";
        } else {
            connector = is_last ? "└── " : "├── ";
        }

        const auto& entry = entries[i];
        std::string name = entry.path().filename().string();
        if (entry.is_directory()) name += "/";

        std::string size_str;
        if (cfg.human_readable && entry.is_regular_file()) {
            try {
                size_str = " [" + human_size(entry.file_size()) + "]";
            } catch (...) {
                size_str = " [?]";
            }
        }

        std::string line = prefix + connector + name + size_str;
        out << to_output_encoding(line, cfg.output_encoding) << std::endl;

        // 查找匹配
        if (!cfg.find_pattern.empty()) {
            std::string fname = entry.path().filename().string();
            if (fname.find(cfg.find_pattern) != std::string::npos) {
                matches.push_back(entry.path());
            }
        }

        // 关键修改：仅递归真正的目录，跳过符号链接，避免循环
        if (entry.is_directory() && !entry.is_symlink()) {
            std::string new_prefix;
            if (cfg.charset == "ascii") {
                new_prefix = prefix + (is_last ? "    " : "|   ");
            } else {
                new_prefix = prefix + (is_last ? "    " : "│   ");
            }
            walk(entry.path(), new_prefix, depth + 1, cfg, matches, out);
        }
    }
}

void print_usage(const char* prog) {
    std::string prog_name = fs::path(prog).filename().string();
    if (prog_name.empty()) prog_name = prog;

    std::cout << "Usage: " << prog_name << " [options] [directory]\n"
              << "Cross-platform tree + search tool (like 'tree' command with find feature).\n\n"
              << "Options:\n"
              << "  -L <depth>       Max display depth\n"
              << "  -d               List only directories\n"
              << "  -a               Show all files (including hidden)\n"
              << "  -h               Show human-readable file sizes\n"
              << "  --charset <name> Tree line style: 'utf-8' (default) or 'ascii'\n"
              << "  -f <pattern>     Find files/dirs containing pattern (substring match)\n"
              << "  -o <file>        Output to file\n"
              << "  --encoding <enc> Output encoding: 'utf-8' (default) or 'gbk' (Windows)\n"
              << "  --help, -?       Show this help\n\n"
              << "Examples:\n"
              << "  " << prog_name << "                    # Show tree of current directory\n"
              << "  " << prog_name << " /path/to/dir -L 2\n"
              << "  " << prog_name << " -d -a\n"
              << "  " << prog_name << " -f \"config\"\n"
              << "  " << prog_name << " -f test -o out.txt\n"
              << "  " << prog_name << " --encoding gbk\n"
              << "  " << prog_name << " --help\n";
}

int main(int argc, char* argv[]) {
    Config cfg;
    std::string start_path = ".";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-L" && i+1 < argc) {
            cfg.max_depth = std::stoi(argv[++i]);
        } else if (arg == "-d") {
            cfg.only_dirs = true;
        } else if (arg == "-a") {
            cfg.show_all = true;
        } else if (arg == "-h") {
            cfg.human_readable = true;
        } else if (arg == "--charset" && i+1 < argc) {
            cfg.charset = argv[++i];
            if (cfg.charset != "utf-8" && cfg.charset != "ascii") {
                std::cerr << "Invalid charset. Use 'utf-8' or 'ascii'.\n";
                return 1;
            }
        } else if (arg == "-f" && i+1 < argc) {
            cfg.find_pattern = argv[++i];
        } else if (arg == "-o" && i+1 < argc) {
            cfg.output_file = argv[++i];
        } else if (arg == "--encoding" && i+1 < argc) {
            cfg.output_encoding = argv[++i];
            if (cfg.output_encoding != "utf-8" && cfg.output_encoding != "gbk") {
                std::cerr << "Invalid encoding. Use 'utf-8' or 'gbk'.\n";
                return 1;
            }
        } else if (arg == "--help" || arg == "-?") {
            print_usage(argv[0]);
            return 0;
        } else if (arg[0] != '-') {
            start_path = arg;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

#ifdef _WIN32
    if (cfg.output_file.empty() && cfg.output_encoding == "utf-8") {
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
        std::ios::sync_with_stdio(false);
    }
#endif

    fs::path root;
    try {
        root = fs::canonical(start_path);
        if (!fs::exists(root)) {
            std::cerr << "Path does not exist: " << start_path << std::endl;
            return 1;
        }
    } catch (const fs::filesystem_error& e) {
        std::cerr << "Error accessing path: " << e.what() << std::endl;
        return 1;
    }

    std::ofstream file_out;
    std::ostream* out_ptr = &std::cout;
    if (!cfg.output_file.empty()) {
        file_out.open(cfg.output_file, std::ios::binary);
        if (!file_out.is_open()) {
            std::cerr << "Cannot open output file: " << cfg.output_file << std::endl;
            return 1;
        }
        out_ptr = &file_out;
    }
    std::ostream& out = *out_ptr;

    std::string root_name = root.filename().string();
    if (root_name.empty()) root_name = root.string();
    out << to_output_encoding(root_name, cfg.output_encoding) << std::endl;

    std::vector<fs::path> matches;
    walk(root, "", 0, cfg, matches, out);

    if (!cfg.find_pattern.empty()) {
        std::string header = "\n=== Search results for pattern: " + cfg.find_pattern + " ===";
        out << to_output_encoding(header, cfg.output_encoding) << std::endl;
        if (matches.empty()) {
            out << to_output_encoding("No matches found.", cfg.output_encoding) << std::endl;
        } else {
            for (const auto& p : matches) {
                std::string fullpath = fs::absolute(p).string();
                out << to_output_encoding(fullpath, cfg.output_encoding) << std::endl;
            }
        }
    }

    return 0;
}