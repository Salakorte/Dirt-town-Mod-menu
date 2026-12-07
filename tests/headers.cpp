#include "../src/library.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
int main(int argc,char **argv){
    if(argc==2){
        auto lib=dirt::inspect(std::filesystem::u8path(argv[1]));
        for(const auto &m:lib.maps) std::cout<<m.site<<" "<<m.tick<<" "<<m.materials.size()<<"\n";
        std::cout<<lib.machines.size()<<" recorded machine classes\n";
        return lib.maps.empty()||!lib.notices.empty();
    }
    std::string fixture("DIGSAVEG",8);
    auto u32=[&](unsigned n){for(int i=0;i<4;i++) fixture+=char(n>>(i*8));};
    u32(38);u32(0);u32(0);u32(3);fixture+="map";u32(301);u32(1);fixture+=char(4);fixture+="sand";
    std::istringstream input(fixture); auto m=dirt::read_header(input);
    assert(m.site=="map" && m.tick==301 && m.materials.at(0)=="sand");
    for(size_t n=0;n<fixture.size();n++){
        std::istringstream shortInput(fixture.substr(0,n));
        try{dirt::read_header(shortInput);return 1;}catch(const std::runtime_error&){}
    }
    fixture[8]=39;std::istringstream unknown(fixture);
    try{dirt::read_header(unknown);return 1;}catch(const std::runtime_error&){}
    std::cout<<"Header, truncation and version checks passed\n";
}
