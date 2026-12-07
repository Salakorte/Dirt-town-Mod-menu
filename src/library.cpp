#include "library.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <regex>
#include <stdexcept>
namespace dirt {
namespace fs = std::filesystem;
static std::string bytes(std::istream &in, unsigned n) {
    std::string s(n, 0);
    if (!in.read(s.data(), n)) throw std::runtime_error("Cabecera incompleta");
    return s;
}
static unsigned number(std::istream &in) {
    auto s = bytes(in, 4);
    unsigned result = 0;
    for (unsigned i=0; i<4; ++i) result |= unsigned(static_cast<unsigned char>(s[i])) << (8*i);
    return result;
}
Map read_header(std::istream &in) {
    if (bytes(in, 8) != "DIGSAVEG" || number(in) != 38) throw std::runtime_error("Formato de partida desconocido");
    bytes(in, 8);
    auto n = number(in);
    if (!n || n > 1024) throw std::runtime_error("Ruta de mapa invalida");
    Map m{bytes(in, n), number(in), {}};
    n = number(in);
    if (n > 256) throw std::runtime_error("Tabla de materiales invalida");
    while (n--) {
        auto len = static_cast<unsigned char>(bytes(in, 1)[0]);
        if (!len) throw std::runtime_error("Material sin nombre");
        auto name = bytes(in, len);
        if (!std::all_of(name.begin(),name.end(),[](unsigned char c){return c>=32 && c<127;}))
            throw std::runtime_error("Nombre de material invalido");
        m.materials.push_back(name);
    }
    return m;
}
fs::path current_profile(const fs::path &log) {
    std::ifstream in(log);
    std::string line;
    for (int i=0; i<80 && std::getline(in,line); ++i)
        if (line.rfind("data home: ",0)==0) {
            auto path = line.substr(11);
            if (!path.empty() && path.back()=='\r') path.pop_back();
            return fs::u8path(path);
        }
    return {};
}
Library inspect(const fs::path &home) {
    Library data;
    if (home.empty() || !fs::is_directory(home)) throw std::runtime_error("Perfil local no disponible");
    data.profile = home;
    if (fs::is_directory(home/"saves"))
        for (const auto &f : fs::directory_iterator(home/"saves")) {
            if (f.path().extension() != ".save" || !f.is_regular_file()) continue;
            try { std::ifstream in(f.path(),std::ios::binary); data.maps.push_back(read_header(in)); }
            catch(const std::exception &e) {data.notices.push_back(f.path().filename().u8string()+" - "+e.what());}
        }
    std::sort(data.maps.begin(), data.maps.end(), [](const Map &a,const Map &b){return a.site<b.site;});
    std::ifstream owned(home/"player"/"owned.toml");
    std::string line;
    const std::regex item("\"([a-zA-Z0-9_]+)\"");
    while (std::getline(owned,line)) {
        if (line.rfind("classes =",0)!=0) continue;
        for(std::sregex_iterator it(line.begin(),line.end(),item),end; it!=end; ++it)
            data.machines.push_back((*it)[1].str());
    }
    return data;
}
fs::path backup(const fs::path &profile) {
    if (!fs::is_directory(profile/"saves")) throw std::runtime_error("Guarda la partida primero");
    const auto root = profile/"DirtMenu-backups";
    fs::create_directories(root);
    const auto stamp = std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    const auto staging = root/(stamp+".partial");
    const auto destination = root/stamp;
    if (!fs::create_directory(staging)) throw std::runtime_error("No se pudo reservar la copia");
    try {
        fs::copy(profile/"saves", staging/"saves", fs::copy_options::recursive | fs::copy_options::skip_symlinks);
        if (fs::is_directory(profile/"player"))
            fs::copy(profile/"player", staging/"player", fs::copy_options::recursive | fs::copy_options::skip_symlinks);
        fs::rename(staging, destination);
    } catch (...) {
        std::error_code cleanup;
        fs::remove_all(staging, cleanup);
        throw;
    }
    return destination;
}
}

