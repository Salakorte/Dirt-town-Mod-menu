#include <fstream>
#include <array>
#include "native_menu.hpp"
#include "economy.hpp"
#include "input.hpp"
#include "library.hpp"
#include <Windows.h>
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

namespace {
static_assert(sizeof(ImGuiIO)==0xc28 && offsetof(ImGuiStyle,Colors)==0x14c);
template<class F> F api(uintptr_t rva){
    return reinterpret_cast<F>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))+economy::address(rva,rva+0x20000));
}
void label(const std::string &text){
    api<void(*)(const char*,const char*)>(0x17f88f0)(text.c_str(),nullptr);
}
bool button(const char* text){
    const ImVec2 size(220,0);
    return api<bool(*)(const char*,const ImVec2&)>(0x17fb170)(text,size);
}
bool choice(const char* text,bool current){
    const ImVec2 size(0,0);
    return api<bool(*)(const char*,bool,int,const ImVec2&)>(0x180fb10)(text,current,0,size);
}
bool combo(const char* text,const char* value){
    return api<bool(*)(const char*,const char*,int)>(0x1800620)(text,value,0);
}
void endCombo(){api<void(*)()>(0x1800c80)();}
bool slider(const char* text,float &value,float min,float max,const char* format="%.2f",int flags=0){
    return api<bool(*)(const char*,float*,float,float,const char*,int)>(0x18262c0)(text,&value,min,max,format,ImGuiSliderFlags_AlwaysClamp|flags);
}
std::string value(const char* format,double number){
    char buf[64];std::snprintf(buf,sizeof buf,format,number);return buf;
}
enum class Page { home,materials,vehicles,economy,
terrain,
diagnostics,settings,movement };
Page page=Page::home;
constexpr const char* names[]={"DirtMenu","Materiales","Vehiculos","Economia",
"Herramientas de terreno",
"Diagnostico","Ajustes","Velocidad del personaje"};
bool visible=false, pressed=false, backPressed=false, savedCursor=false, savedKeyboardNav=false, capture=false;
bool started=false, supported=false, inputReady=false;
int cargoVehicle=-1, bindingSlot=-1, quickLoad=0;
int hotkeys[2]{};
std::string status;
std::filesystem::path hotkeyConfig;
constexpr const wchar_t* hotkeyFields[]={L"LoadVolume",L"FillHauler"};
std::string keyName(int code){
    if(code>=58 && code<=69) return "F"+std::to_string(code-57);
    if(code>=4 && code<=29) return std::string(1,char('A'+code-4));
    if(code>=30 && code<=38) return std::string(1,char('1'+code-30));
    if(code==39) return "0";
    return "Sin asignar";
}
bool bindable(int code){return (code>=4 && code<=39) || (code>=58 && code<=69);}
void loadHotkeys(){
    const auto *app=_wgetenv(L"APPDATA");
    if(!app) return;
    hotkeyConfig=std::filesystem::path(app)/L"Dirt Town"/L"DirtMenu.ini";
    for(int i=0;i<2;++i){
        auto code=static_cast<int>(GetPrivateProfileIntW(L"Hotkeys",hotkeyFields[i],0,hotkeyConfig.c_str()));
        hotkeys[i]=bindable(code)?code:0;
    }
    if(hotkeys[0]==hotkeys[1]) hotkeys[1]=0;
}
void saveHotkeys(){
    if(hotkeyConfig.empty()) return;
    for(int i=0;i<2;++i){
        auto code=std::to_wstring(hotkeys[i]);
        if(!WritePrivateProfileStringW(L"Hotkeys",hotkeyFields[i],code.c_str(),hotkeyConfig.c_str()))
            status="Tecla asignada para esta sesion. No se pudo guardar.";
    }
}
bool onGameKey(int code,bool down,bool repeated){
    if(!down) return false;
    if(visible && bindingSlot>=0){
        if(repeated) return true;
        if(code==41){bindingSlot=-1;status="Asignacion cancelada";return true;}
        if(!bindable(code)){status="Usa una letra, un numero o F1-F12";return true;}
        if(code==hotkeys[1-bindingSlot]){status="Esta tecla ya se usa para la otra carga";return true;}
        hotkeys[bindingSlot]=code;
        bindingSlot=-1;
        status="Tecla asignada: "+keyName(code);
        saveHotkeys();
        return true;
    }
    if(!visible && supported && economy::available()){
        for(int i=0;i<2;++i){
            if(hotkeys[i] && code==hotkeys[i]){
                if(!repeated) quickLoad=i+1;
                return true;
            }
        }
    }
    return false;
}
float opacity=94, amount=1000, loadVolume=5;
float terrainX=0,terrainZ=0,terrainRadius=2,terrainStrength=.25f,terrainHeight=1;
float waterDepth=.2f,waterRadius=2.f,springRate=.15f;
float runSpeed=1.f,swimSpeed=1.f;
float pipeMassPercent=15,pipeYawDegrees=0;
bool pipeFixed=true;
float vehicleDistance=18,vehicleYaw=0;
int spawnSelection=0;
constexpr const char* spawnTypes[]={"hauler","dozer","large_loader","truck","excavator","dirtbike","compactor","hooklift","wheeled_crusher"};
constexpr const char* spawnLabels[]={"Volquete articulado","Bulldozer","Cargadora grande","Camion","Excavadora","Pitbike","Compactador","Portacontenedores","Trituradora movil"};
int terrainMode=0;
bool terrainAtCursor=false,terrainArmed=false,terrainMouseDown=false,brushStroke=false;
float flattenStrokeHeight=0;
ULONGLONG nextBrush=0;
float brushInterval=.15f;
float brushHardness=.2f;
std::optional<economy::WaterRequest> receivedWater;
constexpr const char* terrainNames[]={"Monton","Elevar","Bajar","Nivelar","Suavizar","Anadir agua","Fuente de agua","Colocar tubo","Pintar material","Ruido","Erosion","Aclarar vegetacion","Limpiar rocas"};
constexpr const char* terrainOperations[]={"pile","raise","lower","flatten","smooth","water_pour","spring","pipe","paint","noise","erode","vegetation_thin","rock_clear"};
std::string material="sand";
dirt::Library library;
std::filesystem::path backedProfile;
std::future<dirt::Library> pending;
std::future<std::filesystem::path> backupPending;
void refresh() {
    if(pending.valid()) return;
    pending=std::async(std::launch::async, [] {
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,32768)) throw std::runtime_error("Ruta del juego no disponible");
        const auto homes=std::filesystem::path(exe).parent_path()/"out"/"home";
        const auto suffix="."+std::to_string(GetCurrentProcessId())+".log";
        if(std::filesystem::is_directory(homes)){
            for(const auto &profile:std::filesystem::directory_iterator(homes)){
                const auto logs=profile.path()/"log";
                if(!std::filesystem::is_directory(logs)) continue;
                for(const auto &f:std::filesystem::directory_iterator(logs)){
                    auto file=f.path().filename().string();
                    if(file.size()>suffix.size() && file.compare(file.size()-suffix.size(),suffix.size(),suffix)==0)
                        return dirt::inspect(profile.path());
                }
            }
        }
        const wchar_t *base=_wgetenv(L"APPDATA");
        if(!base) throw std::runtime_error("APPDATA no disponible");
        auto profile=dirt::current_profile(std::filesystem::path(base)/"Dirt Town"/"dirttown.log");
        return dirt::inspect(profile);
    });
    status="Leyendo perfil...";
}

void backup(){
    if(backupPending.valid()) return;
    if(library.maps.empty()){
        status="Guarda la partida primero.";
        return;
    }
    backupPending=std::async(std::launch::async,[profile=library.profile]{return dirt::backup(profile);});
    status="Respaldando partida...";
}
bool canEdit(){
    if(!supported || !economy::available()){
        label("Disponible en una partida individual.");
        return false;
    }
    if(!library.profile.empty() && backedProfile==library.profile) return true;
    if(button("Respaldar partida")) backup();
    return false;
}
void collect(){
    if(pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try {
            library=pending.get();
            status="Guardados: "+std::to_string(library.maps.size())+" | Clases: "+std::to_string(library.machines.size());
        } catch(const std::exception &error){status=error.what();}
    }
    if(backupPending.valid() && backupPending.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try {
            auto path=backupPending.get();
            backedProfile=path.parent_path().parent_path();
            status="Copia creada: "+path.filename().string();
        } catch(const std::exception &error){status=error.what();}
    }
    switch(economy::result()){
    case 0: break;
    case 1: status="Saldo actualizado";break;
    case 2: status="Recuperacion solicitada";break;
    case 3: status=value("Cargados %.2f m3",economy::loaded());break;
    case 4: status="Edicion de terreno aceptada";break;
    case 5: status="Tubo colocado";break;
    case 6: status="Solicitud lista para copiar";break;
    case 7: status="Vehiculo generado";break;
    case 8: status="Vehiculo trasladado junto al personaje";break;
    case 9: status="Tubos fijados liberados";break;
    case 10: status="Tubos a menos de 20 m fijados";break;
    case -10: status="Este vehiculo no esta disponible en el mapa";break;
    case -4: status="Material ausente en este mapa";break;
    case -5: status="El volquete no admitio mas carga";break;
    case -6: status="El terreno se esta reconstruyendo";break;
    case -7: status="El juego rechazo la edicion";break;
    case -8: status="No se encontro la posicion del personaje";break;
    case -9: status="Apunta al suelo para aplicar la herramienta";break;
    default: status="Accion cancelada";break;
    }
}
bool copyWaterRequest(){
    economy::WaterRequest water;
    if(!economy::readWaterDraft(water)) return false;
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream<<"DirtWater 1 "<<(water.spring?"spring":"pour")<<' '<<std::setprecision(9)
          <<water.x<<' '<<water.z<<' '<<water.radius<<' '<<water.amount;
    const auto text=stream.str();
    auto memory=GlobalAlloc(GMEM_MOVEABLE,text.size()+1);
    if(!memory) return false;
    auto* buffer=static_cast<char*>(GlobalLock(memory));
    if(!buffer){GlobalFree(memory);return false;}
    std::memcpy(buffer,text.c_str(),text.size()+1);
    GlobalUnlock(memory);
    bool copied=false;
    if(OpenClipboard(GetForegroundWindow())){
        copied=EmptyClipboard() && SetClipboardData(CF_TEXT,memory);
        CloseClipboard();
    }
    if(!copied) GlobalFree(memory);
    return copied;
}
std::optional<economy::WaterRequest> readWaterClipboard(){
    if(!OpenClipboard(GetForegroundWindow())) return std::nullopt;
    const auto data=GetClipboardData(CF_TEXT);
    const auto size=data?GlobalSize(data):0;
    std::string text;
    if(size>0 && size<=512){
        if(const auto* raw=static_cast<const char*>(GlobalLock(data))){
            const auto* end=std::find(raw,raw+size,'\0');
            if(end!=raw+size) text.assign(raw,end);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    economy::WaterRequest request;
    std::string format,operation,trailing;
    int version=0;
    if(!(input>>format>>version>>operation>>request.x>>request.z>>request.radius>>request.amount) ||
       format!="DirtWater" || version!=1 || (operation!="pour" && operation!="spring") || input>>trailing)
        return std::nullopt;
    request.spring=operation=="spring";
    return request;
}
bool chooseMaterial(){
    const auto catalog=economy::materials();
    if(catalog.empty()){label("Esperando materiales del mapa");return false;}
    if(std::find(catalog.begin(),catalog.end(),material)==catalog.end()) material=catalog.front();
    if(combo("Material",material.c_str())){
        for(const auto &candidate:catalog){
            if(choice(candidate.c_str(),candidate==material)) material=candidate;
        }
        endCombo();
    }
    return true;
}
void submit(economy::Mode mode,double n=0,const char* mat=nullptr,int vehicle=-1){
    status=economy::request(mode,n,mat,vehicle)?"Aplicando...":"Accion no disponible";
}
void drawLoadKeys(){
    label("Atajos con el menu cerrado");
    const char* actions[]={"Cargar volumen","Llenar volquete"};
    for(int i=0;i<2;++i){
        label(std::string(actions[i])+"  |  "+keyName(hotkeys[i]));
        const auto change=std::string("Asignar tecla##")+std::to_string(i);
        const auto clear=std::string("Quitar tecla##")+std::to_string(i);
        if(button(change.c_str())){
            bindingSlot=i;
            status="Pulsa una letra, un numero o F1-F12. Esc cancela.";
        }
        if(hotkeys[i] && button(clear.c_str())){
            hotkeys[i]=0;bindingSlot=-1;status="Atajo eliminado";saveHotkeys();
        }
    }
}
void runQuickLoad(){
    const int action=quickLoad;
    quickLoad=0;
    if(!action) return;
    if(library.profile.empty() || backedProfile!=library.profile){
        status="Respalda la partida en Materiales antes de usar atajos.";
        return;
    }
    int vehicle=cargoVehicle;
    if(vehicle<0) vehicle=economy::target(true);
    const auto catalog=economy::materials();
    if(vehicle<0 || std::find(catalog.begin(),catalog.end(),material)==catalog.end()){
        status="Selecciona volquete y material en DirtMenu.";
        return;
    }
    submit(economy::Mode::fill,action==1?loadVolume:1e6,material.c_str(),vehicle);
}
void settings(ImGuiIO &io){
    slider("Opacidad",opacity,55,100,"%.0f%%");
    label("Insert abre y cierra DirtMenu.");
    if(inputReady && economy::available()) drawLoadKeys();
    label(value("%.0f FPS",io.Framerate));
}
void drawPage(ImGuiIO &io){
    using Mode=economy::Mode;
    if(page!=Page::home && button("Volver")) page=Page::home;
    switch(page){
    case Page::home:
        for(size_t i=1;i<std::size(names);++i){
            if(button(names[i])) page=static_cast<Page>(i);
        }
        break;
    case Page::materials: {
        if(!canEdit()) break;
        if(button("Monton de arena aqui")){
            economy::TerrainEdit edit{"pile","sand",0,0,2,.25f,1};
            status=economy::editTerrain(edit)?"Creando monton...":"La partida no esta lista";
        }
        const int id=economy::target(true);
        if(id<0){label("Buscando un volquete articulado.");break;}
        cargoVehicle=id;
        label("Volquete #"+std::to_string(id));
        if(button("Cambiar volquete")) economy::target(true,1);
        if(!chooseMaterial()) break;
        slider("Volumen (m3)",loadVolume,.1f,20);
        if(button("Cargar 1 m3")) submit(Mode::fill,1,material.c_str(),id);
        if(button("Cargar volumen")) submit(Mode::fill,loadVolume,material.c_str(),id);
        if(button("Llenar volquete")) submit(Mode::fill,1e6,material.c_str(),id);
        if(inputReady && button("Teclas de carga")) page=Page::settings;
        break;
    }
    case Page::vehicles: {
        if(!canEdit()) break;
        if(combo("Generar",spawnLabels[spawnSelection])){
            for(int i=0;i<static_cast<int>(std::size(spawnTypes));++i)
                if(choice(spawnLabels[i],i==spawnSelection)) spawnSelection=i;
            endCombo();
        }
        slider("Distancia al personaje (m)",vehicleDistance,6,40,"%.0f");
        slider("Giro del vehiculo",vehicleYaw,-180,180,"%.0f");
        if(button("Generar delante de mi")) status=economy::spawnVehicle(spawnTypes[spawnSelection],vehicleDistance,vehicleYaw)?"Generando vehiculo...":"La partida no esta lista";
        const int id=economy::target(false);
        const auto catalog=economy::vehicles();
        if(id<0){label("No hay vehiculos propios disponibles.");break;}
        const std::string current=std::string(economy::targetName())+" #"+std::to_string(id);
        if(combo("Vehiculo actual",current.c_str())){
            for(const auto& v:catalog){
                const std::string text=v.name+" #"+std::to_string(v.id)+" | "+value("%.0f m",v.distance);
                if(choice(text.c_str(),v.id==id)) economy::selectVehicle(v.id);
            }
            endCombo();
        }
        if(button("Vehiculo anterior")) economy::target(false,-1);
        if(button("Vehiculo siguiente")) economy::target(false,1);
        if(button("Traer delante de mi")) status=economy::bringVehicle(id,vehicleDistance,vehicleYaw)?"Trasladando vehiculo...":"La partida no esta lista";
        if(button("Recuperar vehiculo")) submit(Mode::recover,0,nullptr,id);
        if(button("Recuperar y devolver el coste")) submit(Mode::recoverFree,0,nullptr,id);
        break;
    }
    case Page::economy:
        if(!canEdit()) break;
        label(value("Saldo: %.2f",economy::balance()));
        if(button("+1.000")) submit(Mode::add,1000);
        if(button("+10.000")) submit(Mode::add,10000);
        if(button("+100.000")) submit(Mode::add,100000);
        if(button("+1.000.000")) submit(Mode::add,1000000);
        slider("Cantidad",amount,0,1000000,"%.0f");
        if(button("Sumar")) submit(Mode::add,amount);
        if(button("Restar")) submit(Mode::add,-amount);
        if(button("Fijar saldo")) submit(Mode::set,amount);
        if(economy::minimumActive()){
            if(button("Desactivar saldo minimo")) submit(Mode::stopMinimum);
        } else if(button("Mantener saldo minimo")) submit(Mode::minimum,amount);
        break;
    case Page::terrain:{
        using Role=economy::WaterRole;
        const auto role=economy::waterRole();
        const bool shared=role==Role::guest || role==Role::host;
        if(!shared && !canEdit()) break;
        if(role==Role::host && (library.profile.empty() || backedProfile!=library.profile)){
            if(button("Respaldar partida")) backup();
            break;
        }
        if(shared && terrainMode!=5 && terrainMode!=6) terrainMode=5;
        if(role==Role::guest){
            label("Envia la solicitud al anfitrion.");
            economy::WaterRequest water;
            if(economy::readWaterDraft(water) && button("Copiar solicitud")){
                status=copyWaterRequest()?"Solicitud copiada":"No se pudo copiar";
            }
        }else if(role==Role::host){
            if(button("Leer solicitud de agua")){
                receivedWater=readWaterClipboard();
                if(!receivedWater) status="El portapapeles no tiene una solicitud valida";
            }
            if(receivedWater){
                label(std::string(receivedWater->spring?"Fuente":"Vertido")+" en X "+value("%.1f",receivedWater->x)+
                    " Z "+value("%.1f",receivedWater->z)+" | "+value("%.2f",receivedWater->amount)+
                    (receivedWater->spring?" m3/s":" m de profundidad"));
                if(button("Aplicar solicitud")){
                    status=economy::acceptWater(*receivedWater)?"Aplicando en el anfitrion...":"Solicitud fuera de los limites";
                    receivedWater.reset();
                }else if(button("Descartar solicitud")) receivedWater.reset();
            }
        }
        if(combo("Operacion",terrainNames[terrainMode])){
            for(int i=0;i<static_cast<int>(std::size(terrainNames));++i){
                if(shared && i!=5 && i!=6) continue;
                if(choice(terrainNames[i],i==terrainMode)){terrainMode=i;terrainArmed=false;}
            }
            endCombo();
        }
        if(terrainAtCursor && terrainMode!=6 && terrainMode!=7) slider("Intervalo del pincel (s)",brushInterval,.08f,.5f);
        if(terrainMode!=5 && terrainMode!=6 && terrainMode!=7)
            slider("Dureza del borde",brushHardness,0.f,1.f);
        const bool pipe=terrainMode==7;
        const bool water=terrainMode==5 || terrainMode==6 || terrainMode==7;
        const bool spring=terrainMode==6;
        if(!water && !chooseMaterial()) break;
        if(!pipe && combo("Objetivo",terrainAtCursor?"Cursor":"Personaje")){
            if(choice("Personaje",!terrainAtCursor)){terrainAtCursor=false;terrainArmed=false;}
            if(choice("Cursor",terrainAtCursor)) terrainAtCursor=true;
            endCombo();
        }
        if(!pipe && !terrainAtCursor){
            slider("Desplazamiento X (m)",terrainX,-20,20);
            slider("Desplazamiento Z (m)",terrainZ,-20,20);
        }
        if(terrainMode==5) slider("Radio del vertido (m)",waterRadius,.5f,economy::maxWaterRadius);
        else if(!pipe && !spring) slider("Radio (m)",terrainRadius,.5f,5);
        if(terrainMode==0) slider("Altura del monton",terrainHeight,.1f,3);
        if(terrainMode==3) slider("Altura relativa (m)",terrainHeight,-5,5);
        if(terrainMode>0 && terrainMode!=3 && terrainMode!=5 && terrainMode!=6 && terrainMode!=7) slider("Intensidad",terrainStrength,.01f,1);
        if(terrainMode==5) slider("Profundidad de agua (m)",waterDepth,.01f,economy::maxWaterDepth,"%.2f",ImGuiSliderFlags_Logarithmic);
        if(spring) slider("Caudal (m3/s)",springRate,.01f,economy::maxSpringRate,"%.2f",ImGuiSliderFlags_Logarithmic);
        if(pipe){
            slider("Masa del tubo",pipeMassPercent,10,100,"%.0f%%");
            slider("Giro (grados)",pipeYawDegrees,-180,180,"%.0f");
            if(button(pipeFixed?"Fijar al colocar: SI":"Fijar al colocar: NO")) pipeFixed=!pipeFixed;
            if(button("Soltar tubos fijados")) submit(Mode::releasePipes);
            if(button("Fijar tubos cercanos (20 m)")) submit(Mode::fixNearbyPipes);
            label("La fijacion dura esta sesion.");
        }
        if((pipe || terrainAtCursor) && terrainArmed){
            label(pipe || spring?"Haz clic en el suelo.":"Manten pulsado y arrastra sobre el suelo.");
            if(button("Cancelar")) terrainArmed=false;
        }else if(button(pipe || terrainAtCursor?"Elegir punto":role==Role::guest?"Preparar solicitud":spring?"Colocar fuente":water?"Verter agua":"Aplicar pincel")){
            if(pipe || terrainAtCursor){
                terrainArmed=true;
                break;
            }
            const float amount=spring?springRate:water?waterDepth:terrainStrength;
            const float radius=terrainMode==5?waterRadius:terrainRadius;
            economy::TerrainEdit edit{terrainOperations[terrainMode],water?nullptr:material.c_str(),terrainX,terrainZ,radius,amount,terrainHeight};
            edit.hardness=brushHardness;
            status=economy::editTerrain(edit)?"Procesando edicion...":"Coordenadas o medidas invalidas";
        }
        break;
    }
    case Page::diagnostics:
        label(value("%.0f FPS",io.Framerate));
        for(const auto &map:library.maps) label(std::filesystem::path(map.site).stem().string()+" / tick "+std::to_string(map.tick));
        for(const auto &notice:library.notices) label(notice);
        if(button("Actualizar perfil")) refresh();
        if(button("Crear copia de las partidas")) backup();
        break;
    case Page::settings: settings(io);break;
    case Page::movement:
        if(economy::waterRole()!=economy::WaterRole::solo){
            label("Disponible en una partida individual.");
            break;
        }
        slider("Correr",runSpeed,1.f,4.f,"%.2fx");
        slider("Nadar",swimSpeed,1.f,4.f,"%.2fx");
        if(button("Aplicar velocidad") && economy::setMovementSpeed(runSpeed,swimSpeed))
            status="Velocidad ajustada para esta partida";
        if(button("Restablecer velocidad") && economy::setMovementSpeed(1.f,1.f)){
            runSpeed=swimSpeed=1.f;
            status="Velocidad original";
        }
        break;
    }
}
}
void drawTerrainPreview(const ImGuiIO& io){
    if(page!=Page::terrain || !terrainArmed) return;
    economy::PreviewPoint hit;
    if(!economy::previewTarget(io.MousePos.x,io.MousePos.y,io.DisplaySize.x,io.DisplaySize.y,hit)) return;
    constexpr int flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|
        ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoSavedSettings;
    const auto pos=api<void(*)(const ImVec2&,int,const ImVec2&)>(0x1769450);
    const auto begin=api<bool(*)(const char*,bool*,int)>(0x1790410);
    const auto end=api<void(*)()>(0x179cd30);
    const ImVec2 pivot(.5f,.5f);
    const bool pipe=terrainMode==7;
    const float radius=terrainMode==5?waterRadius:terrainRadius;
    economy::PreviewPoint pipePoints[128];
    if(pipe && !economy::pipePreview(hit,pipeYawDegrees,pipeFixed,pipePoints)) return;
    const int count=pipe?128:40;
    for(int i=0;i<count;++i){
        economy::PreviewPoint p=hit;
        const float angle=i<64?6.28318530718f*(i%32)/32.f:
            1.57079632679f*((i-64)/16);
        if(pipe){
            p=pipePoints[i];
        }else{
            const float circle=6.28318530718f*i/count;
            p.x+=std::cos(circle)*radius;
            p.z+=std::sin(circle)*radius;
            p.y+=.08f;
        }
        float x,y;
        if(!economy::projectPreview(p,io.DisplaySize.x,io.DisplaySize.y,x,y) ||
           x<0 || y<0 || x>=io.DisplaySize.x || y>=io.DisplaySize.y) continue;
        char id[40];
        std::snprintf(id,sizeof id,"##DirtPreview%d",i);
        pos(ImVec2(x,y),ImGuiCond_Always,pivot);
        if(begin(id,nullptr,flags)) label(pipe?"o":"+");
        end();
    }
}
void drawNativeMenu(){
    auto &io=*api<ImGuiIO*(*)()>(0x17659e0)();

    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const bool focused=pid==GetCurrentProcessId();
    bool down=focused && (GetAsyncKeyState(VK_INSERT)&0x8000);
#ifdef DIRTMENU_TEST_AUTOOPEN
    if(!started) down=true;
#endif
    if(down && !pressed){
        visible=!visible;
        if(visible){
            if(!started){started=true;supported=economy::install();inputReady=input::install(onGameKey);loadHotkeys();}
            refresh();
        }
    }
    pressed=down;
    const bool back=focused && (GetAsyncKeyState(VK_BACK)&0x8000);
    if(visible && back && !backPressed && !io.WantTextInput && bindingSlot<0) page=Page::home;
    backPressed=back;
    auto *sdlWindow=io.BackendPlatformUserData?*static_cast<void**>(io.BackendPlatformUserData):nullptr;
    if(inputReady) input::capture(visible,sdlWindow);
    collect();
    if(!visible){
        bindingSlot=-1;
        terrainArmed=false;
        terrainMouseDown=false;
        runQuickLoad();
        if(capture){io.MouseDrawCursor=savedCursor;if(!savedKeyboardNav) io.ConfigFlags&=~ImGuiConfigFlags_NavEnableKeyboard;capture=false;}
        return;
    }
    if(!capture){
        savedCursor=io.MouseDrawCursor;
        savedKeyboardNav=(io.ConfigFlags&ImGuiConfigFlags_NavEnableKeyboard)!=0;
        capture=true;
        api<void(*)()>(0x17717d0)();
    }
    if(page!=Page::terrain) terrainArmed=false;
    if(terrainArmed && io.MouseDown[1]){
        terrainArmed=false;
        brushStroke=false;
        status="Herramienta desactivada";
    }
    const auto waterRole=economy::waterRole();
    if(waterRole!=economy::WaterRole::host) receivedWater.reset();
    const bool waterTool=terrainMode==5 || terrainMode==6;
    const bool backed=!library.profile.empty() && backedProfile==library.profile;
    const bool canPlace=(economy::available() && backed) ||
        (waterTool && (waterRole==economy::WaterRole::guest || (waterRole==economy::WaterRole::host && backed)));
    const bool continuous=terrainMode!=6 && terrainMode!=7 && waterRole!=economy::WaterRole::guest;
    const bool overGround=!io.WantCaptureMouse;
    if(!io.MouseDown[0]) brushStroke=false;
    const bool initialPress=io.MouseDown[0] && !terrainMouseDown;
    if(terrainArmed && initialPress && overGround){
        brushStroke=true;
        nextBrush=0;
        if(terrainMode==3){
            economy::PreviewPoint hit;
            brushStroke=economy::previewTarget(io.MousePos.x,io.MousePos.y,io.DisplaySize.x,io.DisplaySize.y,hit);
            if(brushStroke) flattenStrokeHeight=hit.y+terrainHeight;
        }
    }
    const bool terrainClick=io.MouseDown[0] && overGround &&
        (continuous?brushStroke && GetTickCount64()>=nextBrush:initialPress);
    terrainMouseDown=io.MouseDown[0];
    if(terrainArmed && terrainClick && inputReady && canPlace){
        const bool water=terrainMode==5 || terrainMode==6 || terrainMode==7;
        const float amount=terrainMode==6?springRate:terrainMode==5?waterDepth:terrainStrength;
        economy::TerrainEdit edit{terrainOperations[terrainMode],water?nullptr:material.c_str(),
            io.MousePos.x,io.MousePos.y,terrainMode==5?waterRadius:terrainRadius,terrainMode==7?pipeMassPercent/100.f:amount,
            terrainMode==7?pipeYawDegrees:terrainHeight,io.DisplaySize.x,io.DisplaySize.y,brushHardness};
        edit.fixedPipe=pipeFixed;
        if(terrainMode==3){ edit.height=flattenStrokeHeight; edit.absoluteHeight=true; }
        if(economy::editTerrain(edit)){
            if(!continuous) terrainArmed=false;
            nextBrush=GetTickCount64()+static_cast<ULONGLONG>(brushInterval*1000);
            status="Aplicando edicion...";
        }
    }
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    io.MouseDrawCursor=true;
    io.WantCaptureMouse=true;
    io.WantCaptureKeyboard=true;
    if(!terrainArmed) api<void(*)(bool)>(0x176d9d0)(true);
    api<void(*)(bool)>(0x176d9b0)(true);
    auto &style=*api<ImGuiStyle*(*)()>(0x1759f10)();
    const auto previous=style;
    style.Colors[ImGuiCol_WindowBg]=ImVec4(.065f,.07f,.06f,opacity/100.f);
    style.Colors[ImGuiCol_TitleBgActive]=ImVec4(.29f,.22f,.07f,1);
    style.Colors[ImGuiCol_Button]=ImVec4(.23f,.23f,.18f,1);
    style.Colors[ImGuiCol_ButtonHovered]=ImVec4(.42f,.34f,.13f,1);
    style.WindowRounding=7;
    style.FramePadding=ImVec2(9,5);
    style.ItemSpacing=ImVec2(8,7);
    const ImVec2 size(std::min(430.f,io.DisplaySize.x-16),std::min(640.f,io.DisplaySize.y-32));
    api<void(*)(const ImVec2&,int)>(0x1769490)(size,ImGuiCond_FirstUseEver);
    if(api<bool(*)(const char*,bool*,int)>(0x1790410)("DirtMenu 0.7.1###DirtMenu",&visible,ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysAutoResize)){
        label(names[static_cast<int>(page)]);
        drawPage(io);
        if(!status.empty()) label(status);
    }
    api<void(*)()>(0x179cd30)();
    style=previous;
    drawTerrainPreview(io);
}















