#pragma once
#include <filesystem>
#include <istream>
#include <string>
#include <vector>
namespace dirt {
struct Map { std::string site; unsigned tick; std::vector<std::string> materials; };
struct Library { std::filesystem::path profile; std::vector<Map> maps; std::vector<std::string> machines, notices; };
Map read_header(std::istream &input);
std::filesystem::path backup(const std::filesystem::path &profile);
Library inspect(const std::filesystem::path &profile);
std::filesystem::path current_profile(const std::filesystem::path &log);
}

