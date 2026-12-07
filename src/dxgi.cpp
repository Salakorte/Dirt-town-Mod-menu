#include "native_menu.hpp"
#include "economy.hpp"
#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace {
uintptr_t renderCall=0x17a1fda;
uintptr_t endFrame=0x17a0d10;
uintptr_t imguiContext=0x2723ce8;
using EndFrame=void(*)();
EndFrame original;
void drawAndFinish(){
    auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto context=*reinterpret_cast<const unsigned char**>(base+imguiContext);
    if(context && context[1] && std::memcmp(context+4,context+8,sizeof(int))){
        try{drawNativeMenu();}
        catch(...){OutputDebugStringA("DirtMenu: error drawing menu\n");}
    }
    original();
}
BOOL CALLBACK initialize(PINIT_ONCE,void*,void**){
    if(!economy::compatibleBuild()) return TRUE;
    if(economy::latestBuild()){renderCall=0x181531a;endFrame=0x1814050;imguiContext=0x27af508;}
    if(economy::updatedBuild()){renderCall=0x17c1fda;endFrame=0x17c0d10;imguiContext=0x2747ca8;}
    auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto site=reinterpret_cast<unsigned char*>(base+renderCall);
    const int32_t expected=static_cast<int32_t>(endFrame-renderCall-5);
    int32_t actual;
    std::memcpy(&actual,site+1,4);
    if(site[0]!=0xe8 || actual!=expected) return TRUE;
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    uintptr_t step=info.dwAllocationGranularity;
    uintptr_t nearby=reinterpret_cast<uintptr_t>(site)&~(step-1);
    unsigned char* relay=nullptr;
    for(uintptr_t delta=step;delta<0x70000000 && !relay;delta+=step)
        relay=static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(nearby+delta),step,
            MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if(!relay) return TRUE;
    const unsigned char jump[]={0xff,0x25,0,0,0,0};
    std::memcpy(relay,jump,sizeof jump);
    auto hook=&drawAndFinish;
    std::memcpy(relay+sizeof jump,&hook,sizeof hook);
    DWORD previous;
    if(!VirtualProtect(relay,14,PAGE_EXECUTE_READ,&previous)){
        VirtualFree(relay,0,MEM_RELEASE);return TRUE;
    }
    original=reinterpret_cast<EndFrame>(base+endFrame);
    int32_t relative=static_cast<int32_t>(relay-(site+5));
    FlushInstructionCache(GetCurrentProcess(),relay,14);
    if(!VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&previous)){
        VirtualFree(relay,0,MEM_RELEASE);return TRUE;
    }
    std::memcpy(site+1,&relative,4);
    FlushInstructionCache(GetCurrentProcess(),site,5);
    DWORD ignored;
    VirtualProtect(site,5,previous,&ignored);
    return TRUE;
}

HMODULE systemDxgi(){
    static const HMODULE module=[]{
        wchar_t path[MAX_PATH]{};
        const auto n=GetSystemDirectoryW(path,MAX_PATH);
        if(!n || n>=MAX_PATH-10) return static_cast<HMODULE>(nullptr);
        wcscat_s(path,L"\\dxgi.dll");
        return LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return module;
}
template<class T> T entry(const char* name){
    auto module=systemDxgi();
    if(!module) return nullptr;
    static INIT_ONCE once=INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once,initialize,nullptr,nullptr);
    return reinterpret_cast<T>(GetProcAddress(module,name));
}
using Factory=HRESULT(WINAPI*)(REFIID,void**);
using FactoryFlags=HRESULT(WINAPI*)(UINT,REFIID,void**);
}
extern "C" HRESULT WINAPI DirtCreateFactory(REFIID id,void** pp){
    const auto call=entry<Factory>("CreateDXGIFactory");
    return call?call(id,pp):E_NOINTERFACE;
}
extern "C" HRESULT WINAPI DirtCreateFactory1(REFIID id,void** pp){
    const auto call=entry<Factory>("CreateDXGIFactory1");
    return call?call(id,pp):E_NOINTERFACE;
}
extern "C" HRESULT WINAPI DirtCreateFactory2(UINT flags,REFIID id,void** pp){
    const auto call=entry<FactoryFlags>("CreateDXGIFactory2");
    return call?call(flags,id,pp):E_NOINTERFACE;
}
extern "C" HRESULT WINAPI DirtGetDebugInterface1(UINT flags,REFIID id,void** pp){
    const auto call=entry<FactoryFlags>("DXGIGetDebugInterface1");
    return call?call(flags,id,pp):E_NOINTERFACE;
}

