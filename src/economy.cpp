#include <fstream>
#include "economy.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iterator>
#include <mutex>
#include <cstdint>
#include <cstring>

extern "C" void DirtEconomyHud();
extern "C" void *DirtOriginalHud=nullptr;
extern "C" unsigned char DirtHudWorldInRbx=0;
extern "C" uintptr_t DirtHudNetOffset=0x4f6a0;

namespace {
constexpr double maxBalance=1000000000;
constexpr unsigned char oldHud[]={0xc4,0xc1,0x7b,0x10,0x86,0xe8,0x11,0x01,0x00,0xe8,0x85,0xf5,0xa5,0x00};
constexpr unsigned char newHud[]={0xc5,0xfb,0x10,0x83,0x48,0x12,0x01,0x00,0xe8,0x2d,0x05,0xa7,0x00};
struct Layout {
    uintptr_t hudCall,hud,balance,editor,network,networkState,take,selected,mode,
              machines,materials,lookup,fill,recover,ownerList,player;
    const unsigned char* expected;
    size_t loadLength;
};
constexpr Layout originalLayout={0x79d186,0x11fc710,0x111e8,0x10490,0x15790,0x15791,0x157ea,
    0x1506c,0x15070,0x14c60,0x3090,0x4b0c90,0x11304f0,0xe830e0,0x15138,0x15134,oldHud,9};
constexpr unsigned char latestHud[]={0xc5,0xfb,0x10,0x83,0xa8,0x13,0x01,0x00,0xe8,0xc6,0xae,0xa9,0x00};
constexpr Layout latestLayout={0x7cf845,0x126a710,0x113a8,0x10648,0x15a10,0x15a11,0x15a8a,0x152ec,0x152f0,0x14ee0,0x3090,0x4dab50,0x118ef70,0xee0ea0,0x153b8,0x153b4,latestHud,8};
constexpr Layout updatedLayout={0x7aa8de,0x121ae10,0x11248,0x104d8,0x157f0,0x157f1,0x1584a,
    0x150dc,0x150e0,0x14cd0,0x3070,0x4bba50,0x114e4f0,0xe9f0a0,0x15198,0x15194,newHud,8};
const Layout *layout=&originalLayout;
unsigned char *callSite=nullptr;
struct FixedPipe {unsigned char* world;unsigned char* pipe;size_t index;};
std::vector<FixedPipe> fixedPipes;
std::mutex fixedPipeMutex;
using NativeLay=void(*)(void*,size_t,bool);
NativeLay originalLay=nullptr;
unsigned char* laySite=nullptr;
unsigned char* layRelay=nullptr;
unsigned char layOriginal[16]{};
bool installPipeHook();
void layPipe(void* world,size_t index,bool laid){
    if(!laid){
        std::lock_guard lock(fixedPipeMutex);
        const auto offset=economy::address(0x11a68,0x11ac8);
        auto* pool=*reinterpret_cast<unsigned char**>(static_cast<unsigned char*>(world)+offset);
        const auto begin=*reinterpret_cast<unsigned char***>(pool);
        const auto end=*reinterpret_cast<unsigned char***>(pool+8);
        if(index<static_cast<size_t>(end-begin))
            for(const auto& fixed:fixedPipes)
                if(fixed.world==world && fixed.index==index && fixed.pipe==begin[index]) return;
    }
    originalLay(world,index,laid);
}

std::atomic<bool> activeMinimum{false};
std::atomic<double> addedVolume{0};
std::atomic<unsigned char*> minimumWorld{nullptr};
double minimumValue=0;
char requestedMaterial[32]{};
std::mutex catalogMutex;
std::vector<std::string> activeMaterials;
std::vector<economy::VehicleInfo> activeVehicles;
char spawnType[32]{};
float vehicleDistance=18,vehicleYaw=0;
constexpr const char* spawnTypes[]={"hauler","dozer","large_loader","truck","excavator","dirtbike","compactor","hooklift","wheeled_crusher"};

economy::TerrainEdit pendingEdit{};
economy::WaterRequest draft{}, hostedWater{};
bool draftReady=false;
bool importWater=false;
economy::WaterRole activeWaterRole=economy::WaterRole::unavailable;
ULONGLONG waterSeen=0;
const void* activeNet=nullptr;
const void* requestedNet=nullptr;
const void* activeWaterWorld=nullptr;
const void* requestedWaterWorld=nullptr;
float runMultiplier=1.f,swimMultiplier=1.f;
struct MovementField {
    float original=0;
    float applied=0;
    bool modified=false;
};
std::array<MovementField,4> movementFields{};
const void* movementWorld=nullptr;
std::atomic<int> targetIndex{-1}, targetStep{0}, requestedVehicle{-1};
std::atomic<bool> targetHauler{false};
char targetLabel[64]{};
template<typename T> T read(const unsigned char *ptr, uintptr_t offset){
    T value;
    std::memcpy(&value,ptr+offset,sizeof value);
    return value;
}
struct NativeString { const char *text; size_t length; char inlineBuffer[16]; };
template<typename T> void write(unsigned char *ptr, uintptr_t offset,T value){
    std::memcpy(ptr+offset,&value,sizeof value);
}
const char* vehicleClass(unsigned char* world,size_t index){
    using Class=const NativeString*(*)(void*,size_t);
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* name=reinterpret_cast<Class>(base+(economy::address(0xc7fcd0,0xc94f50)))(world,index);
    return name && name->text?name->text:"";
}
void updateMovement(unsigned char* world,bool solo){
    if(movementWorld!=world){
        movementWorld=world;
        movementFields={};
        runMultiplier=swimMultiplier=1.f;
    }
    const bool newer=economy::updatedBuild();
    auto* config=world+(newer?0x13180:0x13120);
    if(economy::latestBuild()){
        const auto first=read<unsigned char**>(world,layout->machines);
        const auto walker=read<size_t>(world,0x14e10)+read<int>(world,layout->player);
        const auto count=(read<uintptr_t>(world,layout->machines+8)-reinterpret_cast<uintptr_t>(first))/sizeof(void*);
        if(!first || walker>=count || !first[walker]) return;
        config=read<unsigned char*>(first[walker],0x1500);
        if(!config) return;
    }
    const uintptr_t fields[]={0x14,0x18,economy::latestBuild()?0x4cu:newer?0xb58u:0xb48u,newer?0xb5cu:0xb4cu};
    const float factors[]={runMultiplier,runMultiplier,swimMultiplier,swimMultiplier};
    for(size_t i=0;i<(economy::latestBuild()?3:movementFields.size());++i){
        auto& field=movementFields[i];
        const auto factor=solo?factors[i]:1.f;
        if(factor==1.f && !field.modified) continue;
        const auto value=read<float>(config,fields[i]);
        if(!std::isfinite(value) || value<=0.f || value>100.f) continue;
        if(!field.modified || value!=field.applied) field.original=value;
        field.applied=field.original*factor;
        field.modified=factor!=1.f;
        if(field.applied!=value){
            write(config,fields[i],field.applied);


        }
    }
}
void scanMaterials(unsigned char* world){
    const auto first=read<uintptr_t>(world,layout->materials);
    const auto last=read<uintptr_t>(world,layout->materials+8);
    constexpr size_t stride=0x170;
    std::vector<std::string> catalog;
    if(first && last>=first && (last-first)%stride==0 && (last-first)/stride<=256){
        for(auto entry=first;entry<last;entry+=stride){
            const auto name=read<NativeString>(reinterpret_cast<const unsigned char*>(entry),0);
            if(name.text && name.length && name.length<sizeof requestedMaterial)
                catalog.emplace_back(name.text,name.length);
        }
    }
    std::lock_guard lock(catalogMutex);
    activeMaterials.swap(catalog);
}
struct TerrainLayout {uintptr_t init,copy,type,apply,destroy,rebuild,operations,tick,camera,ray,buildMachine,free,pipeConfig;};
constexpr TerrainLayout oldTerrain{0x1970730,0x1a856d0,0x58ed40,0xe1c050,0x1970fd0,0x22208,0x2938,0x164d8,0x343a0,0x7b61d0,0xfd1ff0,0x1acc560,0xe65cc0};
constexpr TerrainLayout latestTerrain{0x19e5b30,0x1afccd0,0x5bebc0,0xe6fbd0,0x19e63d0,0x22860,0x2938,0x16a58,0x34a80,0x7eb700,0x102ddd0,0x1b43be0,0xebeb80};
constexpr TerrainLayout newTerrain{0x1990ba0,0x1aa6110,0x59bdc0,0xe38110,0x1991440,0x222e0,0x2918,0x16558,0x344a0,0x7c3190,0xfeeff0,0x1aecfa0,0xe81d80};
bool playerPosition(unsigned char* world,double* position){
    const auto first=read<unsigned char**>(world,layout->machines);
    const auto end=read<uintptr_t>(world,layout->machines+8);
    const auto begin=reinterpret_cast<uintptr_t>(first);
    if(!first || end<=begin || (end-begin)%sizeof(void*)) return false;
    const auto count=(end-begin)/sizeof(void*);
    if(count>8192) return false;
    const auto owners=read<const int*>(world,layout->ownerList);
    const auto player=read<int>(world,layout->player);
    if(!owners) return false;
    for(size_t n=0;n<count;++n){
        auto* entity=first[n];
        if(!entity || owners[n]!=player) continue;
        const auto name=read<const char*>(entity,8);
        if(!name || std::strcmp(name,"walker")) continue;
        auto* methods=read<void**>(entity,0);
        using Position=void*(*)(double*,void*);
        reinterpret_cast<Position>(methods[0xb0/sizeof(void*)])(position,entity);
        return std::isfinite(position[0]) && std::isfinite(position[1]) &&
            std::isfinite(position[2]) && std::abs(position[0])<10000 &&
            std::abs(position[1])<1000 && std::abs(position[2])<10000;
    }
    return false;
}
bool pipePose(unsigned char* world,uintptr_t base,float x,float z,float yaw,bool fixed,
              unsigned char* pose,double* ground,float& halfLength,float& radius){
    const bool updated=economy::updatedBuild();
    const auto& native=economy::latestBuild()?latestTerrain:updated?newTerrain:oldTerrain;
    using Config=float*(*)(void*);
    const auto* config=reinterpret_cast<Config>(base+native.pipeConfig)(world);
    if(!config || !std::isfinite(config[0]) || !std::isfinite(config[1]) ||
       config[0]<=0 || config[0]>100 || config[1]<=0 || config[1]>20) return false;
    using Height=float(*)(void*,float,float);
    const auto height=reinterpret_cast<Height>(base+(economy::address(0xc4fb90,0xc64f30)));
    using Pose=void*(*)(void*,const void*,const double*,float);
    const auto makePose=reinterpret_cast<Pose>(base+(economy::address(0x3002c0,0x303bc0)));
    ground[0]=x;ground[1]=height(world,x,z);ground[2]=z;ground[3]=0;
    makePose(pose,config,ground,yaw*.01745329252f);
    halfLength=config[0]*.5f;
    radius=static_cast<float>(read<double>(pose,0x48)-ground[1]-.01);
    if(!std::isfinite(radius) || radius<=0 || radius>20) return false;
    if(fixed){
        // Keep the chosen horizontal orientation clear of the entire footprint.
        double support=ground[1];
        for(int i=0;i<=32;++i) for(int j=-1;j<=1;++j){
            const float along=halfLength*(i/16.f-1.f),across=j*radius;
            const float px=x+read<float>(pose,0x20)*along+read<float>(pose,0)*across;
            const float pz=z+read<float>(pose,0x28)*along+read<float>(pose,8)*across;
            const float y=height(world,px,pz);
            if(!std::isfinite(y)) return false;
            support=std::max(support,static_cast<double>(y));
        }
        ground[1]=support;
        makePose(pose,config,ground,yaw*.01745329252f);
    }
    return std::isfinite(ground[1]);
}
int applyTerrain(unsigned char* world,uintptr_t base,const economy::TerrainEdit& edit,
                 economy::WaterRequest* exported=nullptr,const economy::WaterRequest* imported=nullptr){
    const auto &native=economy::latestBuild()?latestTerrain:economy::updatedBuild()?newTerrain:oldTerrain;
    if(read<uintptr_t>(world,native.rebuild) || world[native.rebuild+9]) return -6;
    alignas(32) double position[4]{};
    float x,z;
    if(imported){
        x=imported->x;
        z=imported->z;
    }else if(edit.width>0){
        using Ray=bool(*)(void*,const void*,float,float,float,float,double*,void*);
        auto ray=reinterpret_cast<Ray>(base+native.ray);
        if(!ray(world,world+native.camera,edit.x,edit.z,edit.width,edit.depth,position,nullptr) ||
           !std::isfinite(position[0]) || !std::isfinite(position[1]) || !std::isfinite(position[2])) return -9;
        x=static_cast<float>(position[0]);
        z=static_cast<float>(position[2]);
    }else{
        if(!playerPosition(world,position)) return -8;
        x=static_cast<float>(position[0])+edit.x;
        z=static_cast<float>(position[2])+edit.z;
    }
    if(exported){
        *exported={std::strcmp(edit.operation,"spring")==0,x,z,edit.radius,edit.amount};
        return 6;
    }
    if(std::strcmp(edit.operation,"pipe")==0){
        if(edit.fixedPipe && !installPipeHook()) return -7;
        alignas(32) unsigned char previewPose[0x60]{};
        alignas(32) double pipeGround[4]{};
        float halfLength,radius;
        if(!pipePose(world,base,x,z,edit.height,edit.fixedPipe,previewPose,pipeGround,halfLength,radius)) return -7;
        using PipeConfig=float*(*)(void*);
        auto* pipeConfig=reinterpret_cast<PipeConfig>(base+native.pipeConfig)(world);
        if(!pipeConfig || !std::isfinite(pipeConfig[2]) || pipeConfig[2]<=0) return -7;
        struct RestoreMass {
            float &mass;
            float original;
            ~RestoreMass(){mass=original;}
        } restore{pipeConfig[2],pipeConfig[2]};
        pipeConfig[2]*=edit.amount;
        alignas(32) unsigned char order[0x90]{};
        const char pipe[]="pipe";
        NativeString name{reinterpret_cast<const char*>(order+0x18),4,{}};
        std::memcpy(name.inlineBuffer,pipe,sizeof pipe);
        write(order,8,name);
        write(order,0x28,x);
        write(order,0x2c,z);
        write(order,0x30,edit.height);
        write(order,0x48,reinterpret_cast<const char*>(order+0x58));
        order[0x70]=2;
        // The game owns the build definition. The returned indices are temporary.
        uintptr_t indices[3]{};
        using Build=void*(*)(uintptr_t*,void*,void*);
        const auto poolOffset=economy::address(0x11a68,0x11ac8);
        auto* pool=read<unsigned char*>(world,poolOffset);
        reinterpret_cast<Build>(base+native.buildMachine)(indices,world,order);
        const bool built=indices[1]>indices[0];
        if(built && edit.fixedPipe){
            pool=read<unsigned char*>(world,poolOffset);
            const auto count=(read<uintptr_t>(pool,8)-read<uintptr_t>(pool,0))/sizeof(void*);
            const auto machineIndex=*reinterpret_cast<size_t*>(indices[0]);
            for(size_t pipeIndex=0;pipeIndex<count && count<8192;++pipeIndex){
                auto* pipe=read<unsigned char**>(pool,0)[pipeIndex];
                if(!pipe || read<int>(pipe,economy::latestBuild()?0xdc4:0xd84)!=machineIndex) continue;
                using Move=void(*)(void*,void*,const double*,float);
                reinterpret_cast<Move>(base+(economy::address(0x3004d0,0x303dd0)))(
                    pipe,world+(economy::address(0x4890,0x4870)),pipeGround,edit.height*.01745329252f);
                using Lay=void(*)(void*,size_t,bool);
                {std::lock_guard lock(fixedPipeMutex);fixedPipes.push_back({world,pipe,pipeIndex});}
                reinterpret_cast<Lay>(base+(economy::address(0xc6edf0,0xc84070)))(world,pipeIndex,true);
                break;
            }
        }
        if(indices[0]){
            using Free=void(*)(void*,size_t);
            reinterpret_cast<Free>(base+native.free)(reinterpret_cast<void*>(indices[0]), indices[2]-indices[0]);
        }
        return built?5:-7;
    }
    using Lookup=int(*)(void*,const NativeString*);
    NativeString material{requestedMaterial,std::strlen(requestedMaterial),{}};
    if(edit.material && reinterpret_cast<Lookup>(base+layout->lookup)(world+layout->materials,&material)<0) return -4;
    alignas(32) unsigned char event[0x1000]{};
    using Init=void(*)(void*);
    using Copy=void(*)(void*,const void*);
    using Apply=void(*)(void*,void*);
    using EventType=unsigned char(*)(void*);
    reinterpret_cast<Init>(base+native.init)(event);
    NativeString operation{edit.operation,std::strlen(edit.operation),{}};
    reinterpret_cast<Copy>(base+native.copy)(event+8,&operation);
    if(edit.material) reinterpret_cast<Copy>(base+native.copy)(event+0x30,&material);
    const auto type=reinterpret_cast<EventType>(base+native.type)(event+8);
    const auto before=read<uintptr_t>(world,native.operations+8)-read<uintptr_t>(world,native.operations);
    if(type){
        write(event,0,read<unsigned>(world,native.tick));
        event[0x28]=type;
        write(event,0x50,x);
        write(event,0x54,z);
        write(event,0x58,edit.radius);
        write(event,0x5c,edit.hardness);
        write(event,0x60,edit.amount);
        write(event,0x64,type==7 && !edit.absoluteHeight?static_cast<float>(position[1])+edit.height:edit.height);
        if(type==9) write(event,0x5c,1.f);
        if(type==46){
            // A point spring has no rectangular extent. The last field is its discharge.
            write(event,0x64,0.f);
            write(event,0x438,0.f);
            write(event,0x43c,0.f);
            write(event,0x690,edit.amount);
            write(event,0x698,edit.amount);
        }
        reinterpret_cast<Apply>(base+native.apply)(world,event);
    }
    reinterpret_cast<Init>(base+native.destroy)(event);
    const auto after=read<uintptr_t>(world,native.operations+8)-read<uintptr_t>(world,native.operations);
    return after>before?4:-7;
}
void *relay=nullptr;
std::atomic<int> command{0}, response{0};
std::atomic<double> amount{0}, lastBalance{0};
std::atomic<ULONGLONG> lastSeen{0}, expires{0};
std::atomic<unsigned char*> currentWorld{nullptr}, requestedWorld{nullptr};
int exactBuild(){
    static constexpr unsigned char expectedHash[]={
        0x2c,0x00,0xbc,0xf7,0x4f,0x0c,0x00,0xba,0x3a,0xfa,0x26,0xfb,0x52,0x90,0xcf,0x8f,
        0xfe,0x9e,0x77,0xe6,0x4d,0x12,0x88,0x5a,0xd0,0xe3,0xb2,0xd5,0xcf,0xf7,0x31,0xee
    };
    static constexpr unsigned char latestHash[]={0x7D,0xE2,0xC8,0x57,0x58,0x98,0x32,0x2A,0xB3,0x37,0x14,0x7C,0xBA,0x25,0xDF,0xFF,0x37,0x2B,0x83,0x29,0x58,0x62,0x12,0x3B,0x93,0xFE,0x94,0x5A,0x0C,0x8C,0xA1,0x40};
    static constexpr unsigned char updatedHash[]={
        0xdd,0x86,0x3e,0xdd,0x4a,0xc4,0x61,0xe6,0x87,0x48,0xa2,0xc0,0x60,0xd4,0x8d,0x53,
        0x69,0xeb,0x7d,0x78,0x76,0x3e,0xde,0x1e,0x40,0x35,0x02,0xc4,0x53,0x5d,0x21,0x89
    };
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(nullptr,path,32768)) return false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    unsigned char digest[32]{}, block[64*1024];
    DWORD read=0;
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0 &&
        BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)==0;
    while(ok) {
        if(!ReadFile(file,block,sizeof block,&read,nullptr)){ok=false;break;}
        if(!read) break;
        ok=BCryptHashData(hash,block,read,0)==0;
    }
    ok=ok && BCryptFinishHash(hash,digest,sizeof digest,0)==0;
    if(hash) BCryptDestroyHash(hash);
    if(alg) BCryptCloseAlgorithmProvider(alg,0);
    CloseHandle(file);
    if(!ok) return 0;
    if(!std::memcmp(digest,latestHash,sizeof digest)) return 3;
    if(!std::memcmp(digest,expectedHash,sizeof digest)) return 1;
    if(!std::memcmp(digest,updatedHash,sizeof digest)) return 2;
    return 0;
}
int detectedBuild(){static const int detected=exactBuild();return detected;}
void *allocateRelay(uintptr_t origin){
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const uintptr_t step=system.dwAllocationGranularity;
    const auto base=origin & ~(step-1);
    for(uintptr_t delta=step;delta<0x70000000;delta+=step){
        if(auto *p=VirtualAlloc(reinterpret_cast<void*>(base+delta),step,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)) return p;
    }
    return nullptr;
}
bool changeCall(unsigned char *site,const unsigned char *code){
    DWORD protection;
    if(!VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&protection)) return false;
    std::memcpy(site,code,5);
    FlushInstructionCache(GetCurrentProcess(),site,5);
    DWORD ignored;
    VirtualProtect(site,5,protection,&ignored);
    return true;
}
bool installPipeHook(){
    if(originalLay) return true;
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* site=reinterpret_cast<unsigned char*>(base+(economy::address(0xc6edf0,0xc84070)));
    const unsigned char expected[]={0x56,0x53,0x48,0x83,0xec,0x48,0x48,0x8b,0x81};
    const unsigned char tail[]={0x49,0x89,0xd2};
    if(std::memcmp(site,expected,sizeof expected) || std::memcmp(site+13,tail,sizeof tail)) return false;
    auto* stub=static_cast<unsigned char*>(allocateRelay(reinterpret_cast<uintptr_t>(site)));
    if(!stub) return false;
    std::memcpy(layOriginal,site,16);
    std::memcpy(stub,site,16);
    const unsigned char jump[]={0xff,0x25,0,0,0,0};
    std::memcpy(stub+16,jump,6);
    auto* back=site+16;std::memcpy(stub+22,&back,8);
    std::memcpy(stub+32,jump,6);
    auto callback=&layPipe;std::memcpy(stub+38,&callback,8);
    DWORD protection;
    if(!VirtualProtect(stub,46,PAGE_EXECUTE_READ,&protection)){VirtualFree(stub,0,MEM_RELEASE);return false;}
    originalLay=reinterpret_cast<NativeLay>(stub);
    unsigned char patch[]={0xe9,0,0,0,0};
    const auto delta=static_cast<int32_t>((stub+32)-(site+5));std::memcpy(patch+1,&delta,4);
    if(!changeCall(site,patch)){originalLay=nullptr;VirtualFree(stub,0,MEM_RELEASE);return false;}
    FlushInstructionCache(GetCurrentProcess(),stub,46);
    laySite=site;layRelay=stub;
    return true;
}
}

extern "C" double DirtEconomyTick(unsigned char *world,double displayed,const unsigned char* net){
    using Mode=economy::Mode;
    using Role=economy::WaterRole;
    const bool localWorld=!world[layout->editor] && !world[layout->take] && std::isfinite(displayed);
    auto role=Role::unavailable;
    if(localWorld){
        const bool connected=!economy::latestBuild() && net && read<uintptr_t>(net,0x1400)!=read<uintptr_t>(net,0x1408);
        if(connected && economy::latestBuild()) role=Role::unavailable;
        else if(connected) role=net[economy::address(0x1b24,0x1b3c)]?Role::host:Role::guest;
        else if(!world[layout->network] && !world[layout->networkState]) role=Role::solo;
    }
    if(role!=activeWaterRole || activeNet!=net || activeWaterWorld!=world) draftReady=false;
    activeNet=net;
    activeWaterWorld=world;
    activeWaterRole=role;
    waterSeen=GetTickCount64();
    updateMovement(world,role==Role::solo);
    const int pending=command.load();
    if(pending==static_cast<int>(Mode::waterDraft) || pending==static_cast<int>(Mode::waterHosted)){
        command=0;
        if(waterSeen>expires.load() || requestedNet!=net || requestedWaterWorld!=world) response=-1;
        else{
            const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            if(pending==static_cast<int>(Mode::waterDraft) && role==Role::guest){
                response=applyTerrain(world,base,pendingEdit,&draft);
                draftReady=response.load()==6;
            }else if(pending==static_cast<int>(Mode::waterHosted) && role==Role::host){
                response=applyTerrain(world,base,pendingEdit,nullptr,importWater?&hostedWater:nullptr);
            }else response=-1;
        }
        return displayed;
    }
    // Native recovery consults these same fields before modifying the local account.
    if(world[layout->editor] || world[layout->network] || world[layout->networkState] ||
       world[layout->take] || !std::isfinite(displayed)){
        {std::lock_guard lock(fixedPipeMutex);fixedPipes.clear();}
        lastSeen=0;
        currentWorld=nullptr;
        activeMinimum=false; targetIndex=-1;
        if(command.exchange(0)) response=-1;
        return displayed;
    }
    if(activeMinimum && minimumWorld!=world) activeMinimum=false;
    static unsigned char* lastPipeWorld=nullptr;
    static unsigned lastPipeTick=0;
    const unsigned pipeTick=read<unsigned>(world,economy::latestBuild()?latestTerrain.tick:economy::updatedBuild()?newTerrain.tick:oldTerrain.tick);
    if(lastPipeWorld!=world || pipeTick<lastPipeTick){
        std::lock_guard lock(fixedPipeMutex);fixedPipes.clear();
    }
    lastPipeWorld=world;lastPipeTick=pipeTick;
    if(currentWorld.exchange(world)!=world){
        scanMaterials(world);
        std::lock_guard lock(fixedPipeMutex);fixedPipes.clear();
    }
    int index=read<int>(world,layout->mode)==2 ? read<int>(world,layout->selected) : -1;
    auto first=read<unsigned char**>(world,layout->machines);
    auto last=read<unsigned char**>(world,layout->machines+8);
    auto count=(reinterpret_cast<uintptr_t>(last)-reinterpret_cast<uintptr_t>(first))/sizeof(void*);
    // The target selector publishes one machine at a time, using the same native array
    // and ownership vector checked by the game's recovery and cargo routines.
    const bool requireHauler=targetHauler.load();
    const auto eligible=[&](size_t i){
        if(!first || count>=8192 || i>=count || !first[i]) return false;
        const auto owners=read<const int*>(world,layout->ownerList);
        if(!owners || owners[i]!=read<int>(world,layout->player)) return false;
        const auto machineName=vehicleClass(world,i);
        if(!machineName) return false;
        if(!std::strcmp(machineName,"hauler")) return true;
        if(requireHauler) return false;
        constexpr const char *machineClasses[]={"dozer","large_loader","medium_loader","excavator","truck",
            "bandvagn","tractor","dirtbike","snowmobile","compactor","hooklift","wheeled_crusher"};
        return std::any_of(std::begin(machineClasses),std::end(machineClasses),
            [&](const char *entry){return !std::strcmp(machineName,entry);});
    };
    int chosen=targetIndex.load();
    const int step=targetStep.exchange(0);
    if(step || chosen<0 || !eligible(static_cast<size_t>(chosen))){
        const int from=chosen;
        chosen=-1;
        if(first && count<8192 && count>0){
            if(!step && index>=0 && eligible(static_cast<size_t>(index))) chosen=index;
            else for(size_t n=1;n<=count;++n){
                int size=static_cast<int>(count);
                int candidate=(from+size+(step<0?-static_cast<int>(n):static_cast<int>(n)))%size;
                if(candidate<0) candidate+=size;
                if(eligible(static_cast<size_t>(candidate))){chosen=candidate;break;}
            }
        }
        targetIndex=chosen;
        if(chosen>=0) strncpy_s(targetLabel,read<const char*>(first[chosen],8),_TRUNCATE);
        else targetLabel[0]='\0';
    }
    if(chosen>=0) strncpy_s(targetLabel,read<const char*>(first[chosen],8),_TRUNCATE);
    static ULONGLONG nextVehicleScan=0;
    if(GetTickCount64()>=nextVehicleScan){
        nextVehicleScan=GetTickCount64()+500;
        alignas(32) double player[4]{};
        std::vector<economy::VehicleInfo> catalog;
        const bool hasPlayer=playerPosition(world,player);
        for(size_t i=0;i<count && i<8192;++i) if(eligible(i)){
            alignas(32) double p[4]{};
            auto* methods=read<void**>(first[i],0);
            using Position=void*(*)(double*,void*);
            reinterpret_cast<Position>(methods[0xb0/sizeof(void*)])(p,first[i]);
            const float distance=hasPlayer?static_cast<float>(std::hypot(p[0]-player[0],p[2]-player[2])):0;
            catalog.push_back({static_cast<int>(i),read<const char*>(first[i],8),distance});
        }
        std::lock_guard lock(catalogMutex);activeVehicles.swap(catalog);
    }
    const auto now=GetTickCount64();
    lastSeen=now;
    const int action=command.exchange(0);
    if(action && (now>expires.load() || world!=requestedWorld.load())) response=-1;
    else if(action){
        const auto value=amount.load();
        const auto mode=static_cast<economy::Mode>(action);
        const auto module=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const int requestIndex=requestedVehicle.load();
        auto *targetVehicle=requestIndex>=0 && eligible(static_cast<size_t>(requestIndex))?first[requestIndex]:nullptr;
        switch(mode){
        case economy::Mode::fixNearbyPipes: {
            alignas(32) double player[4]{};
            if(!playerPosition(world,player)){response=-8;break;}
            if(!installPipeHook()){response=-7;break;}
            const auto* pool=read<unsigned char*>(world,economy::address(0x11a68,0x11ac8));
            const auto begin=read<unsigned char**>(pool,0),end=read<unsigned char**>(pool,8);
            if(end<begin || end-begin>8192){response=-7;break;}
            for(size_t i=0;i<static_cast<size_t>(end-begin);++i){
                auto* pipe=begin[i];
                if(!pipe || std::hypot(read<double>(pipe,economy::latestBuild()?0x1140:0x1100)-player[0],read<double>(pipe,economy::latestBuild()?0x1150:0x1110)-player[2])>20) continue;
                {std::lock_guard lock(fixedPipeMutex);
                    if(std::none_of(fixedPipes.begin(),fixedPipes.end(),[&](const FixedPipe& p){return p.world==world && p.pipe==pipe;})) fixedPipes.push_back({world,pipe,i});}
                originalLay(world,i,true);
            }
            response=10;
            break;
        }
        case economy::Mode::releasePipes: {
            std::vector<FixedPipe> release;
            {std::lock_guard lock(fixedPipeMutex);release.swap(fixedPipes);}
            for(const auto& fixed:release) if(fixed.world==world && originalLay){
                const auto* pool=read<unsigned char*>(world,economy::address(0x11a68,0x11ac8));
                const auto begin=read<unsigned char**>(pool,0),end=read<unsigned char**>(pool,8);
                if(fixed.index<static_cast<size_t>(end-begin) && begin[fixed.index]==fixed.pipe) originalLay(world,fixed.index,false);
            }
            response=9;
            break;
        }
        case economy::Mode::spawnVehicle:
        case economy::Mode::bringVehicle: {
            if(mode==economy::Mode::bringVehicle && !targetVehicle){response=-2;break;}
            alignas(32) double destination[4]{};
            if(!playerPosition(world,destination)){response=-8;break;}
            const auto& terrain=economy::latestBuild()?latestTerrain:economy::updatedBuild()?newTerrain:oldTerrain;
            const float heading=read<float>(world,terrain.camera+0x20);
            destination[0]+=std::sin(heading)*vehicleDistance;
            destination[2]-=std::cos(heading)*vehicleDistance;
            using Height=float(*)(void*,float,float);
            const auto height=reinterpret_cast<Height>(module+(economy::address(0xc4fb90,0xc64f30)));
            double support=height(world,static_cast<float>(destination[0]),static_cast<float>(destination[2]));
            for(int x=-1;x<=1;++x) for(int z=-1;z<=1;++z)
                support=std::max(support,static_cast<double>(height(world,static_cast<float>(destination[0]+x*4),static_cast<float>(destination[2]+z*4))));
            destination[1]=support+.2;
            if(!std::isfinite(destination[1])){response=-9;break;}
            if(mode==economy::Mode::bringVehicle){
                using Move=void(*)(void*,size_t,const double*,float,void*);
                reinterpret_cast<Move>(module+(economy::address(0xe81e90,0xe9de50)))(
                    world,requestIndex,destination,vehicleYaw*.01745329252f,nullptr);
                response=8;
            }else{
                alignas(32) unsigned char order[0x90]{};
                NativeString name{reinterpret_cast<const char*>(order+0x18),std::strlen(spawnType),{}};
                if(name.length>=sizeof name.inlineBuffer){response=-10;break;}
                std::memcpy(name.inlineBuffer,spawnType,name.length+1);
                write(order,8,name);write(order,0x28,static_cast<float>(destination[0]));
                write(order,0x2c,static_cast<float>(destination[2]));write(order,0x30,vehicleYaw);
                write(order,0x48,reinterpret_cast<const char*>(order+0x58));order[0x70]=2;
                uintptr_t indices[3]{};
                using Build=void*(*)(uintptr_t*,void*,void*);
                reinterpret_cast<Build>(module+terrain.buildMachine)(indices,world,order);
                response=indices[1]>indices[0]?7:-10;
                if(response==7) targetIndex=static_cast<int>(*reinterpret_cast<size_t*>(indices[0]));
                if(indices[0]){
                    using Free=void(*)(void*,size_t);
                    reinterpret_cast<Free>(module+terrain.free)(reinterpret_cast<void*>(indices[0]),indices[2]-indices[0]);
                }
                displayed=read<double>(world,layout->balance);
            }
            nextVehicleScan=0;
            break;
        }
        case economy::Mode::add:
        case economy::Mode::set:
            displayed=std::clamp(mode==economy::Mode::set?value:displayed+value,-maxBalance,maxBalance);
            std::memcpy(world+layout->balance,&displayed,sizeof displayed);
            response=1;
            break;
        case economy::Mode::minimum:
            minimumWorld=world; minimumValue=value; activeMinimum=true; response=1;
            break;
        case economy::Mode::terrain:
            response=applyTerrain(world,module,pendingEdit);
            break;
        case economy::Mode::stopMinimum:
            activeMinimum=false; response=1;
            break;
        case economy::Mode::recover:
        case economy::Mode::recoverFree: {
            using Recover=int(*)(void*,size_t,int,bool);
            if(!targetVehicle) response=-2;
            else{
                reinterpret_cast<Recover>(module+layout->recover)(world,requestIndex,0,false);
                const double afterRecovery=read<double>(world,layout->balance);
                if(mode==economy::Mode::recoverFree && afterRecovery<displayed) write(world,layout->balance,displayed);
                else displayed=afterRecovery;
                response=2;
            }
            break;
        }
        case economy::Mode::fill: {
            if(!targetVehicle || std::strcmp(vehicleClass(world,requestIndex),"hauler")){response=-3;break;}
            using Lookup=int(*)(void*,const NativeString*);
            using Fill=double(*)(void*,void*,int,double);
            NativeString material{requestedMaterial,std::strlen(requestedMaterial),{}};
            const int id=reinterpret_cast<Lookup>(module+layout->lookup)(world+layout->materials,&material);
            if(id<0){response=-4;break;}
            addedVolume=reinterpret_cast<Fill>(module+layout->fill)(world,targetVehicle,id,value);
            response=addedVolume>0?3:-5;
            break;
        }
        }
    }
    if(activeMinimum && displayed<minimumValue){
        displayed=minimumValue;
        std::memcpy(world+layout->balance,&displayed,sizeof displayed);
    }
    lastBalance=displayed;
    return displayed;
}
namespace economy {
bool compatibleBuild(){return detectedBuild()!=0;}
bool updatedBuild(){return detectedBuild()==2;}
bool latestBuild(){return detectedBuild()==3;}
uintptr_t address(uintptr_t old,uintptr_t legacy){
    if(updatedBuild()) return legacy?legacy:old;
    if(!latestBuild()) return old;
    if(old>=0x1750000 && old<0x1830000) return old+0x73340;
    if(old>=0x1350000 && old<0x1460000) return old+0x73200;
    switch(old){
    case 0x3002c0: return 0x31de70;
    case 0x3004d0: return 0x31e080;
    case 0x4b0c90: return 0x4dab50;
    case 0x58ed40: return 0x5bebc0;
    case 0x7b61d0: return 0x7eb700;
    case 0xc6edf0: return 0xcb81e0;
    case 0xc7fcd0: return 0xcc9e10;
    case 0xe1c050: return 0xe6fbd0;
    case 0xe65cc0: return 0xebeb80;
    case 0xe81e90: return 0xed7e50;
    case 0xe830e0: return 0xee0ea0;
    case 0xfd1ff0: return 0x102ddd0;
    case 0x11304f0: return 0x118ef70;
    case 0x11fc710: return 0x126a710;
    case 0x143d680: return 0x14b0880;
    case 0x1970730: return 0x19e5b30;
    case 0x1970fd0: return 0x19e63d0;
    case 0x1a856d0: return 0x1afccd0;
    case 0xc4fb90: return 0xc97bb0;
    case 0x1acc560: return 0x1b43be0;
    case 0x135e690: return 0x13d1890;
    case 0x135dea0: return 0x13d10a0;
    case 0x135d750: return 0x13d0950;
    case 0x11a68: return 0x11c70;
    case 0x4890: return 0x48c0;
    default:return old;
    }
}
bool install(){
    if(callSite) return true;
    if(!compatibleBuild()) return false;
    layout=latestBuild()?&latestLayout:updatedBuild()?&updatedLayout:&originalLayout;
    DirtHudWorldInRbx=(updatedBuild() || latestBuild())?1:0;
    DirtHudNetOffset=latestBuild()?0x4f910:updatedBuild()?0x4f1e0:0x4f6a0;
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto *site=reinterpret_cast<unsigned char*>(base+layout->hudCall);
    if(std::memcmp(site-layout->loadLength,layout->expected,layout->loadLength+5)) return false;
    auto *stub=static_cast<unsigned char*>(allocateRelay(reinterpret_cast<uintptr_t>(site)));
    if(!stub) return false;
    const unsigned char jump[]={0xff,0x25,0,0,0,0};
    std::memcpy(stub,jump,sizeof jump);
    auto target=&DirtEconomyHud;
    std::memcpy(stub+sizeof jump,&target,sizeof target);
    DWORD protection;
    if(!VirtualProtect(stub,14,PAGE_EXECUTE_READ,&protection)){
        VirtualFree(stub,0,MEM_RELEASE);return false;
    }
    FlushInstructionCache(GetCurrentProcess(),stub,14);
    DirtOriginalHud=reinterpret_cast<void*>(base+layout->hud);
    unsigned char patch[]={0xe8,0,0,0,0};
    auto delta=static_cast<int32_t>(reinterpret_cast<intptr_t>(stub)-reinterpret_cast<intptr_t>(site+5));
    std::memcpy(patch+1,&delta,sizeof delta);
    if(!changeCall(site,patch)){VirtualFree(stub,0,MEM_RELEASE);return false;}
    relay=stub;
    callSite=site;
    return true;
}
void uninstall(){
    if(laySite && changeCall(laySite,layOriginal)){originalLay=nullptr;VirtualFree(layRelay,0,MEM_RELEASE);laySite=nullptr;}
    if(callSite && changeCall(callSite,layout->expected+layout->loadLength)) VirtualFree(relay,0,MEM_RELEASE);
}
bool available(){
    const auto seen=lastSeen.load();
    return seen && GetTickCount64()-seen<500;
}
double balance(){return lastBalance.load();}
bool minimumActive(){return available() && activeMinimum;}
double loaded(){return addedVolume;}
int target(bool haulerOnly,int direction){
    if(targetHauler.exchange(haulerOnly)!=haulerOnly) targetIndex=-1;
    if(direction) targetStep=direction;
    return available()?targetIndex.load():-1;
}
const char* targetName(){return targetLabel;}
std::vector<VehicleInfo> vehicles(){std::lock_guard lock(catalogMutex);return activeVehicles;}
void selectVehicle(int id){targetHauler=false;targetIndex=id;}
bool spawnVehicle(const char* type,float distance,float yaw){
    if(!available() || command.load() || !type || !std::isfinite(distance) || distance<6 || distance>40 ||
       !std::isfinite(yaw) || std::abs(yaw)>180 ||
       !std::any_of(std::begin(spawnTypes),std::end(spawnTypes),[&](const char* s){return !std::strcmp(s,type);})) return false;
    if(strcpy_s(spawnType,type)) return false;
    vehicleDistance=distance;vehicleYaw=yaw;
    return request(Mode::spawnVehicle,0);
}
bool bringVehicle(int id,float distance,float yaw){
    if(!available() || command.load() || !std::isfinite(distance) || distance<6 || distance>40 ||
       !std::isfinite(yaw) || std::abs(yaw)>180) return false;
    vehicleDistance=distance;vehicleYaw=yaw;
    return request(Mode::bringVehicle,0,nullptr,id);
}
bool request(Mode mode,double value,const char* material,int vehicle){
    if(!available() || command.load() || !std::isfinite(value) || std::abs(value)>maxBalance) return false;
    if(material && strcpy_s(requestedMaterial,material)!=0) return false;
    requestedVehicle=vehicle;
    requestedWorld=currentWorld.load();
    expires=GetTickCount64()+500;
    amount=value;response=0;command=static_cast<int>(mode);
    return true;
}
int result(){return response.exchange(0);}
std::vector<std::string> materials(){
    if(!available()) return {};
    std::lock_guard lock(catalogMutex);
    return activeMaterials;
}
WaterRole waterRole(){
    return waterSeen && GetTickCount64()-waterSeen<500?activeWaterRole:WaterRole::unavailable;
}
bool setMovementSpeed(float running,float swimming){
    if(waterRole()!=WaterRole::solo || !std::isfinite(running) || !std::isfinite(swimming) ||
       running<1.f || running>4.f || swimming<1.f || swimming>4.f) return false;
    runMultiplier=running;
    swimMultiplier=swimming;
    return true;
}
bool readWaterDraft(WaterRequest& out){
    if(!draftReady || waterRole()!=WaterRole::guest) return false;
    out=draft;
    return true;
}
bool acceptWater(const WaterRequest& edit){
    if(waterRole()!=WaterRole::host || command.load() ||
       !std::isfinite(edit.x) || !std::isfinite(edit.z) ||
       std::abs(edit.x)>10000.f || std::abs(edit.z)>10000.f ||
       !std::isfinite(edit.radius) || edit.radius<.5f || edit.radius>maxWaterRadius ||
       !std::isfinite(edit.amount) || edit.amount<.01f ||
       edit.amount>(edit.spring?maxSpringRate:maxWaterDepth)) return false;
    hostedWater=edit;
    pendingEdit={edit.spring?"spring":"water_pour",nullptr,0,0,edit.radius,edit.amount,0};
    importWater=true;
    requestedNet=activeNet;
    requestedWaterWorld=activeWaterWorld;
    expires=GetTickCount64()+500;
    response=0;
    command=static_cast<int>(Mode::waterHosted);
    return true;
}
bool editTerrain(const TerrainEdit &edit){
    if(command.load() || !edit.operation) return false;
    if(edit.absoluteHeight && std::strcmp(edit.operation,"flatten")!=0) return false;
    const bool pour=std::strcmp(edit.operation,"water_pour")==0;
    const bool spring=std::strcmp(edit.operation,"spring")==0;
    const auto role=waterRole();
    const bool shared=(pour || spring) && (role==WaterRole::guest || role==WaterRole::host);
    if(!shared && !available()) return false;
    const float maxAmount=pour?maxWaterDepth:spring?maxSpringRate:1.f;
    const float maxRadius=pour?maxWaterRadius:5.f;
    if(!std::isfinite(edit.x) || !std::isfinite(edit.z) || !std::isfinite(edit.radius) ||
       !std::isfinite(edit.amount) || !std::isfinite(edit.height) ||
       edit.radius<0.5f || edit.radius>maxRadius || edit.amount<0.01f || edit.amount>maxAmount ||
       std::abs(edit.height)>(edit.absoluteHeight?100000.f:std::strcmp(edit.operation,"pipe")==0?180.f:5.f) || !std::isfinite(edit.hardness) ||
       edit.hardness<0.f || edit.hardness>1.f) return false;
    if(edit.width!=0 || edit.depth!=0){
        if(!std::isfinite(edit.width) || !std::isfinite(edit.depth) ||
           edit.width<=0 || edit.depth<=0 || edit.x<0 || edit.z<0 ||
           edit.x>=edit.width || edit.z>=edit.depth) return false;
    }else if(std::abs(edit.x)>20 || std::abs(edit.z)>20) return false;
    pendingEdit=edit;
    if(shared){
        importWater=false;
        draftReady=false;
        requestedNet=activeNet;
        requestedWaterWorld=activeWaterWorld;
        expires=GetTickCount64()+500;
        response=0;
        command=static_cast<int>(role==WaterRole::guest?Mode::waterDraft:Mode::waterHosted);
        return true;
    }
    return request(Mode::terrain,0,edit.material);
}
bool previewTarget(float x,float y,float width,float height,PreviewPoint& point){
    if(!available() || width<=0 || height<=0) return false;
    auto* world=currentWorld.load();
    const auto& native=latestBuild()?latestTerrain:updatedBuild()?newTerrain:oldTerrain;
    alignas(32) double hit[4]{};
    using Ray=bool(*)(void*,const void*,float,float,float,float,double*,void*);
    if(!reinterpret_cast<Ray>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))+native.ray)(
        world,world+native.camera,x,y,width,height,hit,nullptr)) return false;
    point={static_cast<float>(hit[0]),static_cast<float>(hit[1]),static_cast<float>(hit[2])};
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}
bool pipePreview(const PreviewPoint& hit,float yaw,bool fixed,PreviewPoint* points){
    if(!points || !available() || !std::isfinite(yaw)) return false;
    alignas(32) unsigned char pose[0x60]{};
    alignas(32) double ground[4]{};
    float halfLength,radius;
    if(!pipePose(currentWorld.load(),reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),
        hit.x,hit.z,yaw,fixed,pose,ground,halfLength,radius)) return false;
    for(int i=0;i<128;++i){
        const float angle=i<64?6.28318530718f*(i%32)/32.f:1.57079632679f*((i-64)/16);
        const float along=i<64?(i<32?-halfLength:halfLength):-halfLength+2*halfLength*((i-64)%16)/15.f;
        const float u=std::cos(angle)*radius,v=std::sin(angle)*radius;
        points[i]={
            static_cast<float>(read<double>(pose,0x40))+read<float>(pose,0)*u+read<float>(pose,0x10)*v+read<float>(pose,0x20)*along,
            static_cast<float>(read<double>(pose,0x48))+read<float>(pose,4)*u+read<float>(pose,0x14)*v+read<float>(pose,0x24)*along,
            static_cast<float>(read<double>(pose,0x50))+read<float>(pose,8)*u+read<float>(pose,0x18)*v+read<float>(pose,0x28)*along};
    }
    return true;
}
bool projectPreview(const PreviewPoint& point,float width,float height,float& screenX,float& screenY){
    if(!available()) return false;
    const auto& native=latestBuild()?latestTerrain:updatedBuild()?newTerrain:oldTerrain;
    const auto* camera=currentWorld.load()+native.camera;
    const double cy=std::cos(read<float>(camera,0x20)),sy=std::sin(read<float>(camera,0x20));
    const double cp=std::cos(read<float>(camera,0x24)),sp=std::sin(read<float>(camera,0x24));
    double fov=read<float>(camera,0x28);
    if(fov>3.14 && fov<179) fov*=.01745329252;
    if(!std::isfinite(fov) || fov<=0 || fov>=3.14) return false;
    const double x=point.x-read<double>(camera,0),y=point.y-read<double>(camera,8),z=point.z-read<double>(camera,16);
    const double forward=sy*cp*x+sp*y-cy*cp*z;
    if(forward<.15) return false;
    const double scale=height/(2*std::tan(fov*.5));
    screenX=static_cast<float>(width*.5+(cy*x+sy*z)*scale/forward);
    screenY=static_cast<float>(height*.5-(-sy*sp*x+cp*y+cy*sp*z)*scale/forward);
    return std::isfinite(screenX) && std::isfinite(screenY);
}
}


















