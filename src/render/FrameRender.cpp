#include "render/FrameRender.h"

#include <NiAmbientLight.h>
#include <NiCamera.h>
#include <NiDirectionalLight.h>
#include <NiGeometry.h>
#include <NiNode.h>
#include <NiPropertyState.h>
#include <NiTArray.h>
#include <NiTexturingProperty.h>
#include <windows.h>

#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "platform/HeadlessScript.h"
#include "platform/CrashHandler.h"
#include "platform/MovieAndGamepad.h"
#ifdef PIRATES_MODERN
#include "platform/SteamPresence.h"
#endif
#include "platform/WinMain.h"
#include "render/AdvancedLighting.h"
#include "render/FShadowManager.h"
#include "render/FTrail.h"
#ifdef PIRATES_MODERN
#include "render/FramePacing.h"
#endif
#include "render/GameCamera.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/ScreenShot.h"
#include "render/Sky.h"
#include "render/SneakLighting.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "terrain/FLandscapeCells.h"
#include "terrain/LandscapeConfig.h"
#include "terrain/Terrain.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif

// RenderFrame's keepHud of the frame before.
static bool s_bLastFrameKeptHud;

// /noglow (debug): skips the glow passes (render/FrameRender.h).
bool g_bNoSailGlow;

#ifdef PIRATES_MODERN
// The last frame's HUD, world text and backdrops as ClearHudNodes took them off (DrawLastFrame).
static NiAVObjectPtr s_spLastInterfaceHud;
static NiTArray<NiAVObjectPtr> s_lastWorldText(0, 8);
static NiTArray<NiAVObjectPtr> s_lastBackdrop(0, 8);

void ReleaseLastFrame() {
    s_spLastInterfaceHud = NULL;
    s_lastWorldText.RemoveAll();
    s_lastBackdrop.RemoveAll();
}
#endif

// The scene models' layer 0: below this opacity a model is drawn with the translucent pass.
static const float s_translucentOpacity = 0.35f;
// Beyond this distance from the camera (squared: 4000 units) a model's ropes are hidden.
static const float s_ropeDistanceSq = 1.6e7f;
// A wake not updated for more frames than this is deleted.
static const unsigned short s_wakeMaxAge = 5;

void SwitchNearestLights(const NiPoint3* centre) {
    LightDistance lights[SORTED_LIGHT_CAPACITY];
    NiTPointerList<LightDistance*> sorted;
    LightDistance* entry = lights;

    g_spSceneRoot->UpdateEffects();
    const NiDynamicEffectList& effects = g_spSceneRoot->GetEffectList();
    NiTListIterator pos = effects.GetHeadPos();
    while (pos != NULL) {
        NiDynamicEffect* effect = effects.GetNext(pos);
        if (!NiIsKindOf(NiLight, effect)) {
            continue;
        }
#ifdef PIRATES_BUGFIX
        // The table has room for 64 lights and the original filled it past that (the stack after it).
        if (entry == lights + SORTED_LIGHT_CAPACITY) {
            break;
        }
#endif
        NiLight* light = static_cast<NiLight*>(effect);
        NiPoint3 offset = *centre - light->GetWorldTranslate();
        entry->distanceSq = (int)offset.SqrLength();
        entry->light = light;
        if (NiIsKindOf(NiDirectionalLight, light)) {
            entry->distanceSq = 0;
        }
        NiTListIterator at = sorted.GetHeadPos();
        if (at == NULL) {
            sorted.AddHead(entry);
        } else {
            while (at != NULL && entry->distanceSq > sorted.Get(at)->distanceSq) {
                at = sorted.GetNextPos(at);
            }
            if (at != NULL) {
                sorted.InsertBefore(at, entry);
            } else {
                sorted.AddTail(entry);
            }
        }
        entry++;
    }

    int switchedOn = 0;
    NiTListIterator next = sorted.GetHeadPos();
    while (next != NULL) {
        NiLight* light = sorted.GetNext(next)->light;
        if ((switchedOn < ACTIVE_LIGHT_COUNT || NiIsKindOf(NiAmbientLight, light)) && light->GetDimmer() > 0.0f) {
            light->SetSwitch(true);
            if (!NiIsKindOf(NiAmbientLight, light)) {
                switchedOn++;
            }
        } else {
            light->SetSwitch(false);
        }
    }
}

void UpdateWaterReflections() {
    LandscapeManager* landscape = g_pLandscapeManager;
    if (g_pWater->m_detail > 1) {
        NiNode* models = g_objectDetail > 1 ? g_spLowDetailModelRoot : g_spModelRoot;
        g_pWater->AddReflectedObject(models);
        if (g_pWater->m_detail > 2) {
            NiNode* worldRoot = g_spSetRoot;
            NiNode* node3 = g_spActorRoot;
            worldRoot->DetachChild(landscape->m_spRoot);
            g_pWater->AddReflectedObject(worldRoot);
            g_pWater->AddReflectedObject(node3);
        }
    }
    g_pWater->Update((float)g_currentScaledInputLogTimeSecs, landscape);
    if (g_pWater->m_detail > 1) {
        NiNode* models = g_objectDetail > 1 ? g_spLowDetailModelRoot : g_spModelRoot;
        g_pWater->RemoveReflectedObject(models);
        if (g_pWater->m_detail > 2) {
            NiNode* worldRoot = g_spSetRoot;
            NiNode* node3 = g_spActorRoot;
            g_pWater->RemoveReflectedObject(worldRoot);
            g_pWater->RemoveReflectedObject(node3);
            g_spSetRoot->AttachChild(g_pLandscapeManager->m_spRoot, true);
            g_pLandscapeManager->m_spRoot->Update(0.0f, true);
            g_pLandscapeManager->m_spRoot->UpdateEffects();
            g_spSceneRoot->AttachChild(g_spSetRoot, true);
            g_spSceneRoot->AttachChild(g_spActorRoot, true);
            g_spSetRoot->UpdateProperties();
            g_spActorRoot->UpdateProperties();
        }
        g_spSceneRoot->AttachChild(g_spModelRoot, true);
        g_spSceneRoot->AttachChild(g_spLowDetailModelRoot, true);
        g_spSceneRoot->UpdateEffects();
    }
}

void DrawSceneModelLayer(int layer, bool translucent) {
    unsigned int count = g_spModelRoot->GetArrayCount();
    SceneModel* model;
    for (unsigned int i = 0; i < count; i++) {
        NiAVObject* child = g_spModelRoot->GetAt(i);
        if (child == NULL) {
            continue;
        }
#ifdef PIRATES_BUGFIX
        // A child that is not a listed model's root kept the previous child's model (the first child: an
        // uninitialised one); it is skipped.
        if (!g_sceneModelsByRoot.GetAt(child, model)) {
            continue;
        }
#else
        g_sceneModelsByRoot.GetAt(child, model);
#endif
        if (layer == 0) {
            bool isTranslucent = model->m_opacity < s_translucentOpacity;
            if (translucent) {
                if (!isTranslucent) {
                    continue;
                }
            } else if (isTranslucent) {
                continue;
            }
        }
        if (model->m_parts[layer]->GetSize() == 0 || !IsBoundVisible(g_spCamera, model->m_pRoot->GetWorldBound())) {
            continue;
        }
        if (layer == 0) {
            NiPoint3 offset = g_spCamera->GetTranslate() - model->GetRoot()->GetTranslate();
            if (offset.SqrLength() > s_ropeDistanceSq) {
                model->ShowRopes(false);
            } else {
                model->ShowRopes(true);
            }
        }
        for (unsigned int part = 0; part < model->m_parts[layer]->GetSize(); part++) {
            NiAVObject* object = model->m_parts[layer]->GetAt(part);
            if (!object->GetAppCulled()) {
                object->Display(g_spCamera);
            }
        }
    }
}

void RenderFrame(bool keepHud, float flashDuration, const NiPoint3* lightCentre) {
    static CursorHider s_cursorHider(CursorHider::DEFERRED);
#ifdef PIRATES_PVP
    // The session's whole clock - handshake, the 250 ms STATUS, LAN discovery, the peer timeout - and RenderFrame is
    // the one funnel every loop (menu, overworld, pause, battle) draws through, so one call here drives it everywhere.
    Net_SessionTick();
#endif
#ifdef PIRATES_MODERN
    RunSteamCallbacks();
    // The pad in use hides the mouse's pointer too (a real mouse move brings it back, platform/Gamepad.h): a pointer
    // resting over a screen read as a second selection.
    if (((g_gameFlags & GF_Spyglass) && !g_pPauseMenu->m_open) || UsePadPrompts()) {
#else
    if ((g_gameFlags & GF_Spyglass) && !g_pPauseMenu->m_open) {
#endif
        if (s_cursorHider.m_hideCount == 0) {
            s_cursorHider.Hide();
        }
    } else if (s_cursorHider.m_hideCount != 0) {
        s_cursorHider.Show();
    }
    UpdateInputLogTime((g_gameFlags & GF_Paused) == GF_Paused);
    UpdateGamepads(false);
    UpdateGamepadRumble();
    if (g_bQuitting) {
        return;
    }
    if (g_bMovieHasMoreFrames) {
        Sleep(20);
        return;
    }
    if (g_watchdogPriority != 0) {
        DrawDebugTextF(100, 420, "Lost %d", g_watchdogLateMsTotal);
    }
    DrawDebugStats();
    UpdateScreenFlash(g_pScreenFlash, (float)g_elapsedScaledInputLogTimeSecs);
    if (g_pWater != NULL && g_pWater->m_bShown) {
        UpdateWaterReflections();
    }
    if (g_pLandscapeManager != NULL) {
        for (int i = 0; i < g_pLandscapeManager->m_terrainCount; i++) {
            g_pLandscapeManager->m_terrains[i].UpdateModels((float)g_currentScaledInputLogTimeSecs);
        }
    }
    if (g_cameraDepth != 0) {
        g_spCamera->Update(0.0f, true);
    } else {
        AnimateCamera(g_spCamera, 0.0f);
    }
    g_spWorldTextRoot->Update(0.0f, true);
    g_spBackdropRoot->Update(0.0f, true);
    g_spBackdropRoot->UpdateEffects();
    g_spBackdropRoot->UpdateProperties();
#ifdef PIRATES_MODERN
    // The pad's legend bar for the screen shown (ui/PadLegend.h), over its HUD: before the interface's update, which
    // gives its text its properties.
    DrawPadLegend();
#endif
    g_spInterfaceRoot->Update(0.0f, true);
    g_spInterfaceRoot->UpdateEffects();
    g_spInterfaceRoot->UpdateProperties();
    if (g_screenId & SCREEN_DRAW_TIMED_EFFECTS) {
        UpdateTimedEffects(&g_timedEffects, (float)g_elapsedScaledInputLogTimeSecs);
    }
    if (g_pSpyGlass != NULL) {
        g_pSpyGlass->Render();
    }
    if (!keepHud || !s_bLastFrameKeptHud) {
        UpdateSceneModels();
    }
    if (g_screenId & SCREEN_DRAW_TIMED_EFFECTS) {
        AnimateTimedEffects(&g_timedEffects);
    }
    g_spActorRoot->UpdateWorldBound();
    g_spCutsceneRoot->UpdateWorldBound();
    g_spWaterRoot->UpdateWorldBound();
    g_spSetRoot->UpdateWorldBound();
    g_spBattleModelParent->UpdateWorldBound();
    PurgeTextCache();
    if (lightCentre != NULL) {
        SwitchNearestLights(lightCentre);
    }
    if (g_bUpdate) {
        g_spSceneRoot->Update(0.0f, true);
        g_spSceneRoot->UpdateEffects();
        g_spSceneRoot->UpdateProperties();
    }
    if (g_bUpdateEffects) {
        g_spSceneRoot->UpdateEffects();
        g_bUpdateEffects = 0;
    }
    g_pTrailList->Update((float)g_currentScaledInputLogTimeSecs);
    if (g_pAdvancedLighting == NULL) {
        g_pAdvancedLighting = new AdvancedLighting;
        g_pAdvancedLighting->Init();
    }
    if (!g_bNoSailGlow) {
        if (g_bEnableAdvLighting && g_screenId < 0) {
            g_pAdvancedLighting->RenderWorldGlow();
        } else if (g_pAdvancedLighting->m_pReflectiveLists->GetEffectiveSize() != 0) {
            g_pAdvancedLighting->RenderReflectiveGlow();
        }
    }
    if (g_pInterface != NULL) {
        g_pInterface->Update((float)g_elapsedInputLogTimeSecs);
    }
    if (g_framesToSkip < 1) {
        DrawScene();
        if (g_framesToSkip < 1) {
#ifdef PIRATES_MODERN
            // Widescreen: black beside a 4:3 painting and past an authored set's aspect cap. Vanilla has a 4:3
            // screen and nothing beside.
            DrawAspectBars();
            // A screen flash over all of it, its bars included (the bars of the frame fading out fade with it).
            DrawScreenFlashOverlay();
            BeginFramePillarbox();
            HeadlessCaptureFrame();
            LimitFrameRate();
#endif
#ifdef PIRATES_BUGFIX
            // Taken before the present: a DISCARD swap chain leaves its back buffer undefined after one (DXVK has
            // rotated to an older frame). The redrawn-without-interface kind draws its own frame first (below).
            if (g_bPrintScreenPressed && g_bAllowScreenshots && !g_pScreenShot->m_bRedrawWithoutInterface) {
                g_pScreenShot->Take();
                g_bPrintScreenPressed = 0;
            }
#endif
            g_spCamera->SwapBuffers();
#ifdef PIRATES_MODERN
            NoteFrameForHangWatchdog(g_app.m_hWnd);
#endif
        }
    }
    if (g_bPrintScreenPressed && g_framesToSkip < 1) {
        if (g_bAllowScreenshots) {
            g_pScreenShot->Take();
        }
        g_bPrintScreenPressed = 0;
    }
    if (g_pendingScreenFlash > 0.0f) {
        flashDuration = g_pendingScreenFlash;
        g_pendingScreenFlash = 0.0f;
    }
    if (flashDuration > 0.0f && g_framesToSkip < 1) {
        StartScreenFlash(g_pScreenFlash, flashDuration);
    }
    if (!keepHud) {
        ClearHudNodes(false);
    }
    if (g_framesToSkip > 0) {
        g_framesToSkip--;
    }
    s_bLastFrameKeptHud = keepHud;
}

void ClearHudNodes(bool updateModels) {
#ifdef PIRATES_MODERN
    // Widescreen: the paintings taken off with the HUD ask for their bars again when they are drawn again.
    ClearPillarbox();
    // Scene fades: the frame's HUD is held (references only, no copy) until the next frame's is cleared, so that
    // DrawLastFrame can draw the frame once more.
    s_spLastInterfaceHud = g_spInterfaceRoot->DetachChildAt(0);
    g_spInterfaceRoot->AttachChild(new NiNode, true);
    s_lastWorldText.RemoveAll();
    unsigned int count = g_spWorldTextRoot->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        s_lastWorldText.SetAtGrow(i, g_spWorldTextRoot->DetachChildAt(i));
    }
    s_lastBackdrop.RemoveAll();
    count = g_spBackdropRoot->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        s_lastBackdrop.SetAtGrow(i, g_spBackdropRoot->DetachChildAt(i));
    }
#else
    g_spInterfaceRoot->DetachChildAt(0);
    g_spInterfaceRoot->AttachChild(new NiNode, true);
    unsigned int count = g_spWorldTextRoot->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        g_spWorldTextRoot->DetachChildAt(i);
    }
    count = g_spBackdropRoot->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        g_spBackdropRoot->DetachChildAt(i);
    }
#endif
    if (updateModels) {
        UpdateSceneModels();
    }
}

#ifdef PIRATES_MODERN
// Puts the held HUD of the last frame back (restore) or takes it off again; the interface root's current (empty)
// node is swapped with it.
static void SwapLastFrameHud(bool restore) {
    static NiAVObjectPtr s_spCurrentInterfaceHud;
    if (restore) {
        s_spCurrentInterfaceHud = g_spInterfaceRoot->SetAt(0, s_spLastInterfaceHud);
    } else {
        g_spInterfaceRoot->SetAt(0, s_spCurrentInterfaceHud);
        s_spCurrentInterfaceHud = NULL;
    }
    // A slot something has taken since is left alone. ClearHudNodes' detaching shrinks a root's array past its last
    // child (NiTArray::RemoveAt drops the size when the last slot empties), so a held child can lie past the root's
    // array count: SetAt grows the array for it, and DetachChildAt shrinks it again as ClearHudNodes left it (a
    // merchant's backdrop, the backdrop root's only child, was never put back).
    NiNode* roots[2] = {g_spWorldTextRoot, g_spBackdropRoot};
    NiTArray<NiAVObjectPtr>* held[2] = {&s_lastWorldText, &s_lastBackdrop};
    for (int r = 0; r < 2; r++) {
        for (unsigned int i = 0; i < held[r]->GetSize(); i++) {
            NiAVObject* child = held[r]->GetAt(i);
            if (child == NULL) {
                continue;
            }
            bool inArray = i < roots[r]->GetArrayCount();
            if (restore) {
                if (!inArray || roots[r]->GetAt(i) == NULL) {
                    roots[r]->SetAt(i, child);
                }
            } else if (inArray && roots[r]->GetAt(i) == child) {
                roots[r]->DetachChildAt(i);
            }
        }
    }
}

void DrawLastFrame() {
    SwapLastFrameHud(true);
    DrawScene();
    SwapLastFrameHud(false);
    DrawLastFrameAspectBars();
}

void DrawSceneWithAspectBars() {
    DrawScene();
    DrawAspectBars();
}

// The HUD node BeginOverlayFrames set aside (the screen may have been part-way through drawing it).
static NiAVObjectPtr s_spOverlaySavedHud;

void BeginOverlayFrames() {
    s_spOverlaySavedHud = g_spInterfaceRoot->SetAt(0, new NiNode);
}

void PresentOverlayFrame() {
    UpdateInputLogTime(true);
    NiAVObjectPtr spOverlay = g_spInterfaceRoot->GetAt(0);
    // A screen that reads its input after drawing its HUD and before presenting it (the main menu) had this frame's
    // HUD in hand: that is shown. Otherwise the last frame's, held by ClearHudNodes.
    NiNode* pending = NiDynamicCast(NiNode, s_spOverlaySavedHud);
    bool showPending = pending != NULL && pending->GetChildCount() != 0;
    if (showPending) {
        g_spInterfaceRoot->SetAt(0, pending);
    } else {
        SwapLastFrameHud(true);
    }
    g_spInterfaceRoot->AttachChild(spOverlay, true);
    g_spInterfaceRoot->Update(0.0f, true);
    g_spInterfaceRoot->UpdateEffects();
    g_spInterfaceRoot->UpdateProperties();
    // DrawScene clears the backdrop bit after drawing it; the held frame needs it again on the next.
    int screenId = g_screenId;
    DrawScene();
    g_screenId = screenId;
    g_spInterfaceRoot->DetachChild(spOverlay);
    if (!showPending) {
        SwapLastFrameHud(false);
    }
    DrawLastFrameAspectBars();
    HeadlessCaptureFrame();
    LimitFrameRate();
    g_spCamera->SwapBuffers();
    NoteFrameForHangWatchdog(g_app.m_hWnd);
    g_spInterfaceRoot->SetAt(0, new NiNode);
    PurgeTextCache();
}

void EndOverlayFrames() {
    g_spInterfaceRoot->SetAt(0, s_spOverlaySavedHud);
    s_spOverlaySavedHud = NULL;
}
#endif

void DrawScene() {
    g_spCamera->Clear(NiRenderer::CLEAR_BACKBUFFER | NiRenderer::CLEAR_STENCIL | NiRenderer::CLEAR_ZBUFFER);
    if (g_screenId & SCREEN_DRAW_BACKDROP) {
        g_spInterfaceCamera->SetScene(g_spBackdropRoot);
        g_spInterfaceCamera->Click();
        g_spInterfaceCamera->Clear(NiRenderer::CLEAR_STENCIL | NiRenderer::CLEAR_ZBUFFER);
        g_spInterfaceCamera->SetScene(g_spInterfaceRoot);
        g_screenId &= ~SCREEN_DRAW_BACKDROP;
    }
#ifdef PIRATES_MODERN
    // Texture filtering: anisotropy from the sky to the trails; not the backdrop above, nor the world text, screen
    // polygons and interface after.
    BeginWorldTextureFiltering();
#endif
    if (g_screenId & SCREEN_DRAW_SKY) {
        g_pSkyDome->MoveClouds((float)g_elapsedScaledInputLogTimeSecs);
        g_pSkyDome->m_pViewCamera = g_spCamera;
        g_pSkyDome->Render();
    }
    NiCamera* camera = g_spCamera;
    g_spRenderer->SetCameraData(camera->GetWorldLocation(), camera->GetWorldDirection(), camera->GetWorldUpVector(),
                                camera->GetWorldRightVector(), camera->GetViewFrustum(), camera->GetViewPort());
    g_spRenderer->BeginPaint();
    NiAccumulatorPtr spSorter = g_spRenderer->GetSorter();
    NiTextureAccumulatorPtr spTextureSorter = new NiTextureAccumulator;
    FDecalTextureAccumulatorPtr spDecalSorter = new FDecalTextureAccumulator;

    if (g_pSneakShadows != NULL && g_pSneakShadows->m_bEnabled && !g_pPauseMenu->m_open) {
        spSorter->StartAccumulating(g_spCamera);
        g_pSneakShadows->Render();
        spSorter->FinishAccumulating();
    } else {
        if ((g_screenId & SCREEN_DRAW_WATER) && g_pWater->m_bShown) {
            spSorter->StartAccumulating(g_spCamera);
            {
                NiNodePtr spBasin = g_pWater->m_spBasin;
                spBasin->Display(g_spCamera);
            }
            spSorter->FinishAccumulating();
        }
        if (PollBackgroundLoads() != 0) {
            Sleep(20);
        }
        if (g_screenId & SCREEN_DRAW_MODELS) {
            g_spRenderer->SetSorter(spDecalSorter);
            spDecalSorter->StartAccumulating(g_spCamera);
            DrawSceneModelLayer(0, false);
            spDecalSorter->FinishAccumulating();
            g_spRenderer->SetSorter(spSorter);
        }
        if (g_screenId & SCREEN_DRAW_BATTLE_MODELS) {
            spSorter->StartAccumulating(g_spCamera);
            g_spBattleModelParent->CullShow(g_spCamera);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_WATER) {
            spSorter->StartAccumulating(g_spCamera);
            g_spWaterRoot->Display(g_spCamera);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_TERRAIN) {
            spSorter->StartAccumulating(g_spCamera);
            g_pLandscapeManager->DrawShaderTerrains(g_spCamera);
            g_spSetRoot->CullShow(g_spCamera);
            spSorter->FinishAccumulating();
            spSorter->StartAccumulating(g_spCamera);
            g_pLandscapeManager->DrawTerrainModels(g_spCamera);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_CANOPY) {
            spSorter->StartAccumulating(g_spCamera);
            for (int i = 0; i < g_pLandscapeManager->m_terrainCount; i++) {
                g_pLandscapeManager->m_terrains[i].DrawCanopy(g_spCamera);
            }
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_MODELS) {
            g_spRenderer->SetSorter(spDecalSorter);
            spDecalSorter->StartAccumulating(g_spCamera);
            DrawSceneModelLayer(0, true);
            spDecalSorter->FinishAccumulating();
            g_spRenderer->SetSorter(spSorter);
        }
        if (g_screenId & SCREEN_DRAW_MODEL_LAYER1) {
            spSorter->StartAccumulating(g_spCamera);
            DrawSceneModelLayer(1, true);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_MODEL_LAYER2) {
            spSorter->StartAccumulating(g_spCamera);
            DrawSceneModelLayer(2, true);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_MODEL_LAYER3) {
            spSorter->StartAccumulating(g_spCamera);
            DrawSceneModelLayer(3, true);
            spSorter->FinishAccumulating();
        }
        g_spRenderer->SetSorter(spSorter);
        if (g_screenId & SCREEN_DRAW_WAKES) {
            spSorter->StartAccumulating(g_spCamera);
            for (int i = 0; i < SHIP_WAKE_COUNT; i++) {
                ShipWake* wake = g_shipWakes[i];
                if (wake != NULL) {
                    if (g_shipWakeAges[i] == 0) {
                        if (g_pLandscapeManager->m_worldDetail > 0) {
                            wake->GetGeometry()->Display(g_spCamera);
                        }
                    } else if (g_shipWakeAges[i] > s_wakeMaxAge) {
                        delete wake;
                        g_shipWakes[i] = NULL;
                    }
                }
                g_shipWakeAges[i]++;
            }
            spSorter->FinishAccumulating();
        }
        if (g_bEnableShadows && (g_screenId & SCREEN_DRAW_SHADOWS)) {
            spSorter->StartAccumulating(g_spCamera);
            g_pShadowManager->Render(true);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_CUTSCENE) {
            spSorter->StartAccumulating(g_spCamera);
            g_spCutsceneRoot->CullShow(g_spCamera);
            spSorter->FinishAccumulating();
        }
        if (g_screenId & SCREEN_DRAW_ACTORS) {
            g_spRenderer->SetSorter(spTextureSorter);
            spTextureSorter->StartAccumulating(g_spCamera);
            g_spActorRoot->CullShow(g_spCamera);
            spTextureSorter->FinishAccumulating();
            g_spRenderer->SetSorter(spSorter);
        }
        if (g_screenId & SCREEN_DRAW_TRAILS) {
            spSorter->StartAccumulating(g_spCamera);
            {
                NiNodePtr spNode = g_pTrailList->m_spNode;
                spNode->CullShow(g_spCamera);
            }
            spSorter->FinishAccumulating();
        }
    }
#ifdef PIRATES_MODERN
    EndWorldTextureFiltering();
#endif
    if (g_screenId & SCREEN_DRAW_WORLD_TEXT) {
        spSorter->StartAccumulating(g_spCamera);
        g_spWorldTextRoot->CullShow(g_spCamera);
        spSorter->FinishAccumulating();
    }
    g_spCamera->SetScene(g_spSceneRoot);
    if (g_screenId & SCREEN_DRAW_SCREEN_POLYS) {
        g_spCamera->DrawScreenPolys();
        g_spCamera->DrawScreenTextures();
    }
    g_spRenderer->EndPaint();
    if (g_screenId & SCREEN_DRAW_INTERFACE) {
        g_spInterfaceCamera->Clear(NiRenderer::CLEAR_STENCIL | NiRenderer::CLEAR_ZBUFFER);
        g_spInterfaceCamera->Click();
    }
    if (!(g_gameFlags & GF_Spyglass) || (g_screenId & SCREEN_DRAW_SHADOWS)) {
        g_pShadowManager->m_pShadows->RemoveAll();
    }
    if (g_pInterface != NULL && (g_screenId & SCREEN_DRAW_WIDGETS)) {
        g_pInterface->Render(0);
    }
}

bool FDecalTextureAccumulator::RegisterObject(NiGeometry* pkObject) {
    NiTexture* pkTex = pkObject->GetPropertyState()->GetTexturing()->GetBaseTexture();
    NiTexturingProperty::Map* pkDecal = pkObject->GetPropertyState()->GetTexturing()->GetDecalMap(0);
    if (pkDecal != NULL) {
        // Only a hash key: the two textures' addresses combined, the decal's scaled by NiTexture's size.
        pkTex += reinterpret_cast<size_t>(pkDecal->GetTexture());
    }
    unsigned int uiIndex = HashID(pkTex);

    if (m_pkFreeList == NULL) {
        m_pkFreeList = new Node[m_uiGrowBy];
        m_kFreeBlocks.AddHead(m_pkFreeList);
        Node* pkTemp = m_pkFreeList;
        for (unsigned int i = 1; i < m_uiGrowBy; i++) {
            pkTemp->m_pkHashNext = pkTemp + 1;
            pkTemp++;
        }
        pkTemp->m_pkHashNext = NULL;
        m_uiGrowBy <<= 1;
    }

    m_uiCurrentSlot = 0;
    Node* pkNew = m_pkFreeList;
    m_pkFreeList = m_pkFreeList->m_pkHashNext;
    pkNew->m_pkObj = pkObject;
    pkNew->m_pkTex = pkTex;

    Node* pkHashChain = m_ppkHashTable[uiIndex];
    for (Node* pkChain = pkHashChain; pkChain != NULL; pkChain = pkChain->m_pkHashNext) {
        if (pkChain->m_pkTex == pkTex) {
            pkNew->m_pkObjNext = pkChain->m_pkObjNext;
            pkChain->m_pkObjNext = pkNew;
            return true;
        }
    }
    pkNew->m_pkHashNext = pkHashChain;
    m_ppkHashTable[uiIndex] = pkNew;
    pkNew->m_pkObjNext = NULL;
    return true;
}
