#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace economy {
enum class Mode { add=1, set=2, fill, recover, recoverFree, minimum, stopMinimum, terrain, waterDraft, waterHosted, spawnVehicle, bringVehicle, releasePipes, fixNearbyPipes };
struct VehicleInfo {int id;std::string name;float distance;};
std::vector<VehicleInfo> vehicles();
void selectVehicle(int id);
bool spawnVehicle(const char* type,float distance,float yaw);
bool bringVehicle(int id,float distance,float yaw);
enum class WaterRole { unavailable, solo, guest, host };
struct WaterRequest {
    bool spring=false;
    float x=0,z=0,radius=2,amount=.2f;
};
WaterRole waterRole();
bool readWaterDraft(WaterRequest& out);
bool acceptWater(const WaterRequest& edit);
bool setMovementSpeed(float running,float swimming);
bool compatibleBuild();
bool updatedBuild();
bool latestBuild();
uintptr_t address(uintptr_t original,uintptr_t legacy=0);
bool install();
void uninstall();
bool available();
double balance();
bool request(Mode mode, double amount, const char* material=nullptr,int vehicle=-1);
int target(bool haulerOnly,int direction=0);
const char* targetName();
bool minimumActive();
double loaded();
int result();
std::vector<std::string> materials();
struct TerrainEdit {
    const char* operation;
    const char* material;
    float x,z,radius,amount,height;
    float width=0,depth=0;
    float hardness=.2f;
    bool absoluteHeight=false;
    bool fixedPipe=true;
};
inline constexpr float maxWaterDepth=100.f;
inline constexpr float maxWaterRadius=50.f;
inline constexpr float maxSpringRate=1000.f;
bool editTerrain(const TerrainEdit &edit);
struct PreviewPoint {float x,y,z;};
bool previewTarget(float x,float y,float width,float height,PreviewPoint& point);
bool pipePreview(const PreviewPoint& hit,float yaw,bool fixed,PreviewPoint* points);
bool projectPreview(const PreviewPoint& point,float width,float height,float& x,float& y);
}








