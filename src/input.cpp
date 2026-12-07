#include "input.hpp"
#include "economy.hpp"
#include <Windows.h>
#include <CommCtrl.h>
#include <windowsx.h>
#include <imgui.h>
#include <array>
#include <cstdint>
#include <cstring>

namespace {
uintptr_t pollRva=0x135e690;
uintptr_t processImGuiRva=0x18287c0;
uintptr_t relativeModeRva=0x143d680;
uintptr_t imguiContextRva=0x2723ce8;
uintptr_t pollCall=0x794188;
constexpr uint32_t keyDown=0x300,keyUp=0x301,mouseDown=0x401,mouseUp=0x402;
constexpr size_t eventSize=128;
using Event=std::array<unsigned char,eventSize>;
struct Held {Event event{};bool release=false;};
std::array<Held,512> heldKeys{};
std::array<Held,8> heldButtons{};
std::array<bool,512> swallowedKeys{};
std::array<bool,8> swallowedButtons{};
bool capturing=false;
void* mouseWindow=nullptr;
bool restoreRelative=false;
HWND mouseHookWindow=nullptr;
unsigned mouseButtons=0;
constexpr UINT_PTR mouseSubclass=0x44a9;
input::KeyHandler keyHandler=nullptr;

uintptr_t base(){return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));}
template<class F> F native(uintptr_t rva){return reinterpret_cast<F>(base()+rva);}
template<class T> T get(const unsigned char* event,size_t offset){
    T value;
    std::memcpy(&value,event+offset,sizeof value);
    return value;
}
template<class T> void put(unsigned char* event,size_t offset,T value){
    std::memcpy(event+offset,&value,sizeof value);
}
void setRelative(void* window,bool enabled){
    native<bool(*)(void*,bool)>(relativeModeRva)(window,enabled);
}
bool relative(void* window){
    return (get<uint64_t>(static_cast<const unsigned char*>(window),0x48)&0x8000)!=0;
}
uintptr_t imguiAddress(uintptr_t original){
    return economy::address(original,original+0x20000);
}
ImGuiIO* gameIo(){
    if(!*native<void**>(imguiContextRva)) return nullptr;
    return native<ImGuiIO*(*)()>(imguiAddress(0x17659e0))();
}
void mousePosition(ImGuiIO* io,HWND window,int x,int y){
    RECT bounds{};
    if(!GetClientRect(window,&bounds) || bounds.right<=0 || bounds.bottom<=0) return;
    native<void(*)(ImGuiIO*,float,float)>(imguiAddress(0x17634c0))(io,
        static_cast<float>(x)*io->DisplaySize.x/static_cast<float>(bounds.right),
        static_cast<float>(y)*io->DisplaySize.y/static_cast<float>(bounds.bottom));
}
void mouseButton(ImGuiIO* io,int button,bool down){
    const unsigned bit=1u<<button;
    if(((mouseButtons&bit)!=0)==down) return;
    native<void(*)(ImGuiIO*,int,bool)>(imguiAddress(0x177a260))(io,button,down);
    if(down) mouseButtons|=bit;
    else mouseButtons&=~bit;
}
void releaseMouseButtons(ImGuiIO* io){
    if(io){
        for(int i=0;i<5;++i){
            if(mouseButtons&(1u<<i)) mouseButton(io,i,false);
        }
    }
    mouseButtons=0;
}
LRESULT CALLBACK mouseInput(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(message==WM_NCDESTROY){
        releaseMouseButtons(gameIo());
        mouseHookWindow=nullptr;
        RemoveWindowSubclass(window,mouseInput,mouseSubclass);
        return DefSubclassProc(window,message,wp,lp);
    }
    if(!capturing) return DefSubclassProc(window,message,wp,lp);
    auto* io=gameIo();
    if(!io) return DefSubclassProc(window,message,wp,lp);
    if(message==WM_KILLFOCUS){
        releaseMouseButtons(io);
        return DefSubclassProc(window,message,wp,lp);
    }
    if(message==WM_SETCURSOR && LOWORD(lp)==HTCLIENT){SetCursor(nullptr);return TRUE;}
    if(message==WM_MOUSEMOVE){
        mousePosition(io,window,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
        return DefSubclassProc(window,message,wp,lp);
    }
    if(message==WM_MOUSEWHEEL || message==WM_MOUSEHWHEEL){
        POINT position{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(ScreenToClient(window,&position)) mousePosition(io,window,position.x,position.y);
        const float delta=static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp))/WHEEL_DELTA;
        native<void(*)(ImGuiIO*,float,float)>(imguiAddress(0x1763290))(io,
            message==WM_MOUSEHWHEEL?delta:0, message==WM_MOUSEWHEEL?delta:0);
        return 0;
    }
    int index;
    switch(message){
    case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_LBUTTONDBLCLK:index=0;break;
    case WM_RBUTTONDOWN:case WM_RBUTTONUP:case WM_RBUTTONDBLCLK:index=1;break;
    case WM_MBUTTONDOWN:case WM_MBUTTONUP:case WM_MBUTTONDBLCLK:index=2;break;
    case WM_XBUTTONDOWN:case WM_XBUTTONUP:case WM_XBUTTONDBLCLK:index=GET_XBUTTON_WPARAM(wp)==XBUTTON1?3:4;break;
    default:return DefSubclassProc(window,message,wp,lp);
    }
    mousePosition(io,window,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
    const bool down=message!=WM_LBUTTONUP && message!=WM_RBUTTONUP && message!=WM_MBUTTONUP && message!=WM_XBUTTONUP;
    mouseButton(io,index,down);
    return DefSubclassProc(window,message,wp,lp);
}
void activateWindowMouse(void* sdlWindow){
    const bool newer=economy::updatedBuild();
    const auto properties=native<unsigned(*)(void*)>(economy::address(0x135dea0,0x137dd60))(sdlWindow);
    auto handle=native<HWND(*)(unsigned,const char*,void*)>(economy::address(0x135d750,0x137d610))(
        properties,"SDL.window.win32.hwnd",nullptr);
    if(handle && (!mouseHookWindow || handle!=mouseHookWindow) &&
       GetWindowThreadProcessId(handle,nullptr)==GetCurrentThreadId()){
        if(mouseHookWindow) RemoveWindowSubclass(mouseHookWindow,mouseInput,mouseSubclass);
        mouseHookWindow=SetWindowSubclass(handle,mouseInput,mouseSubclass,0)?handle:nullptr;
    }
    if(mouseHookWindow && GetForegroundWindow()==mouseHookWindow){
        POINT position{};
        if(auto* io=gameIo();io && GetCursorPos(&position) && ScreenToClient(mouseHookWindow,&position))
            mousePosition(io,mouseHookWindow,position.x,position.y);
    }
}
bool emitRelease(unsigned char* destination){
    for(auto &key:heldKeys){
        if(!key.release) continue;

        std::memcpy(destination,key.event.data(),eventSize);
        put(destination,0,keyUp);
        destination[36]=0;
        destination[37]=0;
        put(key.event.data(),0,uint32_t(0));
        key.release=false;
        return true;
    }
    for(auto &button:heldButtons){
        if(!button.release) continue;
        std::memcpy(destination,button.event.data(),eventSize);
        put(destination,0,mouseUp);
        destination[25]=0;
        put(button.event.data(),0,uint32_t(0));
        button.release=false;
        return true;
    }
    return false;
}
bool poll(unsigned char* event){
    if(capturing && mouseWindow && relative(mouseWindow)){
        restoreRelative=true;
        setRelative(mouseWindow,false);
    }
    if(capturing && emitRelease(event)) return true;
    auto next=native<bool(*)(void*)>(pollRva);
    while(next(event)){
        const auto type=get<uint32_t>(event,0);
        const bool keyboard=type==keyDown || type==keyUp;
        const bool mouseButton=type==mouseDown || type==mouseUp;
        if(keyboard){
            const auto code=get<int>(event,24);
            if(code>=0 && code<static_cast<int>(heldKeys.size())){
                const bool down=type==keyDown;
                const bool consumed=keyHandler && keyHandler(code,down,event[37]!=0);
                if(capturing || consumed || swallowedKeys[code]){
                    swallowedKeys[code]=down;
                    if(capturing && !consumed && *native<void**>(imguiContextRva))
                        native<bool(*)(const void*)>(processImGuiRva)(event);
                    continue;
                }
                auto &held=heldKeys[code];
                if(down) std::memcpy(held.event.data(),event,eventSize);
                else put(held.event.data(),0,uint32_t(0));

                return true;
            }
        }
        if(mouseButton){
            const auto button=event[24];
            if(button<heldButtons.size()){
                const bool down=type==mouseDown;
                if(!capturing && swallowedButtons[button]){swallowedButtons[button]=down;continue;}
                if(capturing) swallowedButtons[button]=down;
                else{
                    auto &held=heldButtons[button];
                    if(down) std::memcpy(held.event.data(),event,eventSize);
                    else put(held.event.data(),0,uint32_t(0));
                }
            }
        }
        if(capturing && ((type>=0x300 && type<=0x307) || (type>=0x400 && type<=0x403))){
            if((type<0x400 || type==mouseDown || type==mouseUp || !mouseHookWindow) &&
               *native<void**>(imguiContextRva))
                native<bool(*)(const void*)>(processImGuiRva)(event);
            continue;
        }
        return true;
    }
    return false;
}
void beginFrame(){
    const auto window=GetForegroundWindow();
    DWORD pid=0;
    GetWindowThreadProcessId(window,&pid);
    auto* io=capturing?gameIo():nullptr;
    const bool mouseDisabled=io && (io->ConfigFlags&ImGuiConfigFlags_NoMouse)!=0;
    if(mouseDisabled) io->ConfigFlags&=~ImGuiConfigFlags_NoMouse;
    if(capturing && pid==GetCurrentProcessId()){
        const auto client=mouseHookWindow?mouseHookWindow:window;
        POINT position{};
        if(io && GetCursorPos(&position) && ScreenToClient(client,&position)){
            // Set the final mouse position after the SDL backend's frame setup.
            mousePosition(io,client,position.x,position.y);
            constexpr int buttons[]={VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2};
            for(int i=0;i<5;++i)
                mouseButton(io,i,(GetAsyncKeyState(buttons[i])&0x8000)!=0);
        }
    }
    native<void(*)()>(imguiAddress(0x17aa4d0))();
    if(mouseDisabled) io->ConfigFlags|=ImGuiConfigFlags_NoMouse;
}
template<class Hook>
bool patch(uintptr_t rva,uintptr_t target,Hook hook){
    auto site=native<unsigned char*>(rva);
    int32_t old;
    std::memcpy(&old,site+1,4);
    if(site[0]!=0xe8 || static_cast<int64_t>(rva)+5+old!=target) return false;
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const uintptr_t step=info.dwAllocationGranularity;
    const auto origin=reinterpret_cast<uintptr_t>(site)&~(step-1);
    unsigned char* relay=nullptr;
    for(uintptr_t delta=step;delta<0x70000000 && !relay;delta+=step)
        relay=static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(origin+delta),step,
            MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if(!relay) return false;
    constexpr unsigned char jump[]={0xff,0x25,0,0,0,0};
    std::memcpy(relay,jump,sizeof jump);
    std::memcpy(relay+sizeof jump,&hook,sizeof hook);
    DWORD previous;
    if(!VirtualProtect(relay,14,PAGE_EXECUTE_READ,&previous)){
        VirtualFree(relay,0,MEM_RELEASE);return false;
    }
    FlushInstructionCache(GetCurrentProcess(),relay,14);
    if(!VirtualProtect(site,5,PAGE_EXECUTE_READWRITE,&previous)){
        VirtualFree(relay,0,MEM_RELEASE);return false;
    }
    const auto displacement=static_cast<int32_t>(reinterpret_cast<intptr_t>(relay)-reinterpret_cast<intptr_t>(site+5));
    std::memcpy(site+1,&displacement,4);
    FlushInstructionCache(GetCurrentProcess(),site,5);
    DWORD ignored;
    VirtualProtect(site,5,previous,&ignored);
    return true;
}
}
namespace input {
bool install(KeyHandler handler){
    if(economy::latestBuild()){pollRva=0x13d1890;processImGuiRva=0x189bb00;relativeModeRva=0x14b0880;imguiContextRva=0x27af508;pollCall=0x7c56a3;}
    if(economy::updatedBuild()){
        pollRva=0x137e550;processImGuiRva=0x18487c0;relativeModeRva=0x145d540;
        imguiContextRva=0x2747ca8;pollCall=0x7a1e48;
    }
    if(!patch((economy::latestBuild()?0x7c9813:economy::address(0x79818e,0x7a5c58)),imguiAddress(0x17aa4d0),&beginFrame)) return false;
    if(!patch(pollCall,pollRva,&poll)) return false;
    keyHandler=handler;
    return true;
}
void capture(bool active,void* window){
    if(active && window && (!capturing || !mouseHookWindow)) activateWindowMouse(window);
    if(!active && capturing && mouseHookWindow){
        releaseMouseButtons(gameIo());
    }
    if(active && !capturing){
        for(size_t i=0;i<heldKeys.size();++i){
            auto &held=heldKeys[i];
            held.release=get<uint32_t>(held.event.data(),0)==keyDown;
            swallowedKeys[i]=held.release;
        }
        for(size_t i=0;i<heldButtons.size();++i){
            auto &held=heldButtons[i];
            held.release=get<uint32_t>(held.event.data(),0)==mouseDown;
            swallowedButtons[i]=held.release;
        }
    }
    if(active && window){
        if(mouseWindow!=window){mouseWindow=window;restoreRelative=relative(window);}
        if(relative(window)){restoreRelative=true;setRelative(window,false);}
    } else if(!active && mouseWindow && mouseWindow==window){
        if(restoreRelative) setRelative(mouseWindow,true);
        mouseWindow=nullptr;
        restoreRelative=false;
    }
    capturing=active;
}
}







