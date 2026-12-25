#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/input.h>
#include <cmath>
#include <cstring>
#include <vector>

#include "dobby.h"
#include "imgui.h"
#include "imgui_impl_android.h"
#include "imgui_impl_opengl3.h"
#include "AutoDodgeEngine.hpp"

// =========================================================================
// РЕАЛЬНЫЕ АДРЕСА И СМЕЩЕНИЯ ПРОЕКТА «БАНАН» (из libg.so.c)
// =========================================================================
namespace BananaOffsets {
    // Функции движка (относительно базы libg.so)
    constexpr uintptr_t GetBattleClient          = 0x00c6d968; // FUN_00c6d968
    constexpr uintptr_t GetGameObjectList        = 0x00a57350; // FUN_00a57350
    constexpr uintptr_t IsTilePassable           = 0x007fdd24; // FUN_007fdd24
    constexpr uintptr_t ClientInputManagerUpdate = 0x0067cb50; // FUN_0067cb50

    // Смещения структур боя
    constexpr uintptr_t Battle_LogicMode         = 0x30; // LogicBattleModeClient*
    constexpr uintptr_t Logic_TileMap            = 0x78; // LogicTileMap* (из FUN_00aead8c)
    constexpr uintptr_t Logic_ObjectManager      = 0x18; // Менеджер объектов
    constexpr uintptr_t Logic_LocalPlayer        = 0x50; // Локальный персонаж

    // Смещения LogicGameObjectClient (бойцы и снаряды)
    constexpr uintptr_t VTable_GetObjectType     = 0x40; // 1 = Боец, 2 = Снаряд, 3 = Область
    constexpr uintptr_t Obj_X                    = 0x30; // int32 X (из FUN_0090663c)
    constexpr uintptr_t Obj_Y                    = 0x34; // int32 Y
    constexpr uintptr_t Obj_TeamIndex            = 0x40; // int32 Команда (0 или 1)

    // Смещения LogicProjectileClient (снаряды)
    constexpr uintptr_t Proj_TargetX             = 0x68; // Конечная точка X
    constexpr uintptr_t Proj_TargetY             = 0x6C; // Конечная точка Y
    constexpr uintptr_t Proj_Damage              = 0x194; // Урон снаряда

    // Смещения ClientInput (элемент очереди ввода 0x24 байта из FUN_006e4000)
    constexpr uintptr_t Input_X                  = 0x08; // int32 X
    constexpr uintptr_t Input_Y                  = 0x0C; // int32 Y
    constexpr uintptr_t Input_Type               = 0x10; // 0 = Движение, 1 = Атака, 2 = Ульта
}

// =========================================================================
// НАСТРОЙКИ МЕНЮ И ГЛОБАЛЬНЫЕ ПЕРЕМЕННЫЕ
// =========================================================================
static uintptr_t g_LibGBase = 0;
static bool g_ImGuiInitialized = false;
static bool g_MenuOpen = true;

struct ModConfig {
    bool enabled = true;
    bool dodgeProjectiles = true;
    bool dodgeAreaEffects = true;
    float safetyMargin = 45.0f;
    float reactionRadius = 900.0f;
} g_Cfg;

static AutoDodgeEngine g_DodgeEngine;

// Типы игровых функций
using GetBattleClient_t   = uintptr_t (*)();
using GetGameObjectList_t = uintptr_t (*)(uintptr_t objMgr);
using IsTilePassable_t    = bool (*)(uintptr_t tileMap, int zero1, int tileX, int tileY, int zero2, int zero3);
using GetObjectType_t     = int (*)(uintptr_t obj);

// =========================================================================
// АДАПТЕР КАРТЫ ТАЙЛОВ (LogicTileMap)
// =========================================================================
class BananaTileMapAdapter : public ITileMap {
public:
    uintptr_t tileMapPtr = 0;
    IsTilePassable_t fnPassable = nullptr;

    bool IsWalkable(float worldX, float worldY) const override {
        if (!tileMapPtr || !fnPassable) return true;
        int tileX = static_cast<int>(worldX) / 300;
        int tileY = static_cast<int>(worldY) / 300;
        return fnPassable(tileMapPtr, 0, tileX, tileY, 0, 0);
    }
};

// =========================================================================
// ХУК УПРАВЛЕНИЯ ДЖОЙСТИКОМ (ClientInputManager::update)
// =========================================================================
using ClientInputUpdate_t = void (*)(void* retBuf, float dt, uintptr_t inputMgr);
ClientInputUpdate_t Orig_ClientInputUpdate = nullptr;

void Hook_ClientInputUpdate(void* retBuf, float dt, uintptr_t inputMgr) {
    if (g_Cfg.enabled && g_LibGBase != 0 && inputMgr != 0) {
        auto fnGetBattle = reinterpret_cast<GetBattleClient_t>(g_LibGBase + BananaOffsets::GetBattleClient);
        auto fnGetObjList = reinterpret_cast<GetGameObjectList_t>(g_LibGBase + BananaOffsets::GetGameObjectList);
        auto fnPassable = reinterpret_cast<IsTilePassable_t>(g_LibGBase + BananaOffsets::IsTilePassable);

        uintptr_t battleClient = fnGetBattle();
        if (battleClient != 0) {
            uintptr_t logicBattle = *reinterpret_cast<uintptr_t*>(battleClient + BananaOffsets::Battle_LogicMode);
            if (logicBattle != 0) {
                uintptr_t localPlayer = *reinterpret_cast<uintptr_t*>(logicBattle + BananaOffsets::Logic_LocalPlayer);
                uintptr_t objMgr = *reinterpret_cast<uintptr_t*>(logicBattle + BananaOffsets::Logic_ObjectManager);
                uintptr_t tileMap = *reinterpret_cast<uintptr_t*>(logicBattle + BananaOffsets::Logic_TileMap);

                if (localPlayer != 0 && objMgr != 0) {
                    int myX = *reinterpret_cast<int*>(localPlayer + BananaOffsets::Obj_X);
                    int myY = *reinterpret_cast<int*>(localPlayer + BananaOffsets::Obj_Y);
                    int myTeam = *reinterpret_cast<int*>(localPlayer + BananaOffsets::Obj_TeamIndex);

                    std::vector<ThreatProjectile> threats;
                    uintptr_t listStruct = fnGetObjList(objMgr);
                    if (listStruct != 0) {
                        uintptr_t* items = *reinterpret_cast<uintptr_t**>(listStruct);
                        int count = *reinterpret_cast<int*>(listStruct + 0x0C);

                        for (int i = 0; i < count; ++i) {
                            uintptr_t obj = items[i];
                            if (!obj || obj == localPlayer) continue;

                            int team = *reinterpret_cast<int*>(obj + BananaOffsets::Obj_TeamIndex);
                            if (team == myTeam) continue; // Свои снаряды игнорируем

                            uintptr_t vtable = *reinterpret_cast<uintptr_t*>(obj);
                            auto fnType = *reinterpret_cast<GetObjectType_t*>(vtable + BananaOffsets::VTable_GetObjectType);
                            int objType = fnType(obj);

                            // Тип 2 = Снаряд, Тип 3 = Область поражения
                            if ((objType == 2 && g_Cfg.dodgeProjectiles) ||
                                (objType == 3 && g_Cfg.dodgeAreaEffects)) {

                                int ox = *reinterpret_cast<int*>(obj + BananaOffsets::Obj_X);
                                int oy = *reinterpret_cast<int*>(obj + BananaOffsets::Obj_Y);
                                int tx = *reinterpret_cast<int*>(obj + BananaOffsets::Proj_TargetX);
                                int ty = *reinterpret_cast<int*>(obj + BananaOffsets::Proj_TargetY);
                                int dmg = *reinterpret_cast<int*>(obj + BananaOffsets::Proj_Damage);

                                float dx = static_cast<float>(tx - ox);
                                float dy = static_cast<float>(ty - oy);
                                float len = std::sqrt(dx * dx + dy * dy);
                                if (len > 1.0f) {
                                    dx /= len;
                                    dy /= len;
                                }

                                ThreatProjectile tp{};
                                tp.x = static_cast<float>(ox);
                                tp.y = static_cast<float>(oy);
                                tp.vx = dx * 2200.0f;
                                tp.vy = dy * 2200.0f;
                                tp.radius = (objType == 3) ? 260.0f : 95.0f;
                                tp.damage = (dmg > 0) ? static_cast<float>(dmg) : 1000.0f;
                                tp.maxRange = len + 150.0f;
                                threats.push_back(tp);
                            }
                        }
                    }

                    if (!threats.empty()) {
                        BananaTileMapAdapter mapAdapter;
                        mapAdapter.tileMapPtr = tileMap;
                        mapAdapter.fnPassable = fnPassable;

                        Vec2 dodgeDir = g_DodgeEngine.ComputeBestDodge(
                            {static_cast<float>(myX), static_cast<float>(myY)},
                            75.0f, // Хитбокс бойца
                            threats,
                            mapAdapter,
                            g_Cfg.safetyMargin
                        );

                        // Если обнаружена угроза — подменяем вектор движения в очереди ClientInput
                        if (std::abs(dodgeDir.x) > 0.01f || std::abs(dodgeDir.y) > 0.01f) {
                            uintptr_t inputQueue = *reinterpret_cast<uintptr_t*>(inputMgr + 0x20);
                            if (inputQueue != 0) {
                                uintptr_t* qItems = *reinterpret_cast<uintptr_t**>(inputQueue);
                                int qCount = *reinterpret_cast<int*>(inputQueue + 0x0C);
                                for (int j = 0; j < qCount; ++j) {
                                    uintptr_t inp = qItems[j];
                                    if (!inp) continue;
                                    int type = *reinterpret_cast<int*>(inp + BananaOffsets::Input_Type);
                                    if (type == 0) { // Движение левым стиком
                                        *reinterpret_cast<int*>(inp + BananaOffsets::Input_X) = static_cast<int>(dodgeDir.x * 1000.0f);
                                        *reinterpret_cast<int*>(inp + BananaOffsets::Input_Y) = static_cast<int>(dodgeDir.y * 1000.0f);
fclose(fp);
return base;
}
void* InitModThread(void*) {
// Ждём загрузки libg.so в память
while ((g_LibGBase = FindLibraryBase("libg.so")) == 0) {
usleep(100000);
}
sleep(1); // Даём движку завершить базовую инициализацию
// 1. Хук игрового ввода джойстика
void* targetInput = reinterpret_cast<void*>(g_LibGBase + BananaOffsets::ClientInputManagerUpdate);
DobbyHook(targetInput, reinterpret_cast<void*>(Hook_ClientInputUpdate), reinterpret_cast<void**>(&Orig_ClientInputUpdate));
// 2. Хук OpenGL eglSwapBuffers для отрисовки меню ImGui
void* eglHandle = dlopen("libEGL.so", RTLD_NOW);
if (eglHandle) {
void* swapFn = dlsym(eglHandle, "eglSwapBuffers");
if (swapFn) {
DobbyHook(swapFn, reinterpret_cast<void*>(Hook_eglSwapBuffers), reinterpret_cast<void**>(&Orig_eglSwapBuffers));
}
}
// 3. Хук сенсорного ввода Android для нажатий в меню
void* androidHandle = dlopen("libandroid.so", RTLD_NOW);
if (androidHandle) {
void* inputFn = dlsym(androidHandle, "AInputQueue_getEvent");
if (inputFn) {
DobbyHook(inputFn, reinterpret_cast<void*>(Hook_AInputQueue_getEvent), reinterpret_cast<void**>(&Orig_AInputQueue_getEvent));
}
}
return nullptr;
}
attribute((constructor))
void OnLoad() {
pthread_t pt;
pthread_create(&pt, nullptr, InitModThread, nullptr);
pthread_detach(pt);
}