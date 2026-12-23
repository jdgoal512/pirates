#include "render/Sky.h"

#include <math.h>
#include <stdlib.h>

#include <NiAlphaProperty.h>
#include <NiStencilProperty.h>
#include <NiTexturingProperty.h>
#include <NiZBufferProperty.h>

#include "core/Angles.h"
#include "core/String.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "render/FrameRender.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"

#define SKY_DEG_TO_RAD 0.017453292f

// The dome's far plane, whatever the view camera's.
static const float s_skyDomeFarPlane = 100000.0f;
// The clouds turn at most this often (in MoveClouds's time).
#define CLOUD_STEP (1.0f / 30.0f)
// Each cloud's turning speed is its node's name: thousandths of a degree per unit of time, 0 to -1499.
static const int s_cloudSpeedRange = 1500;
// Each cloud model sits this far out from its node (the dome's root is scaled to the far plane), at this scale.
#define CLOUD_SCALE 1.0
static const char* const s_cloudModelPaths[] = {
    "domecloud1.nif", "domecloud2.nif", "domecloud3.nif", "domecloud4.nif", "domecloud5.nif",
};
static const int s_cloudModelCount = sizeof(s_cloudModelPaths) / sizeof(s_cloudModelPaths[0]);

// The spy glass's camera field of view (degrees) at first, and its lens texture's size.
static const float s_spyGlassFieldOfView = 45.0f;
static const int s_spyGlassInitialFov = 45;
static const unsigned int s_lensTextureSize = 256;
// The screen flags that are off while the world is drawn into the lens.
static const int s_spyGlassScreenClear = SCREEN_DRAW_SHADOWS | SCREEN_DRAW_TRAILS | SCREEN_DRAW_WORLD_TEXT |
                                         SCREEN_DRAW_SCREEN_POLYS | SCREEN_DRAW_INTERFACE | SCREEN_DRAW_WAKES;
#ifdef PIRATES_BUGFIX
static const char* const s_viewLightName = "SpyGlassViewLight";
#endif

SkyDome::SkyDome(NiCamera* viewCamera, const char* path, float scale, bool fixedHeight, float height)
    : SkyBox(path, viewCamera, scale, height, fixedHeight) {
    m_farPlane = s_skyDomeFarPlane;
    m_spClouds = new NiNode;
    m_spCloudLight = new NiPointLight;
    m_spCloudLight->SetConstantAttenuation(1.0f);
    m_spCloudLight->SetLinearAttenuation(0.0f);
    m_spCloudLight->AttachAffectedNode(m_spClouds);
    CreateClouds();
    NiNodePtr spRoot = m_pEntity->GetRoot();
    spRoot->AttachChild(m_spClouds, true);
    m_cloudTime = 0.0f;
}

SkyDome::~SkyDome() {
    m_spCloudLight->DetachAffectedNode(m_spClouds);
    m_spCloudLight = NULL;
    m_spClouds = NULL;
}

void SkyDome::SetModel(const char* path, float scale) {
    {
        NiNodePtr spRoot = m_pEntity->GetRoot();
        spRoot->DetachChild(m_spClouds);
    }
    SkyBox::SetModel(path, scale);
    NiNodePtr spRoot = m_pEntity->GetRoot();
    spRoot->AttachChild(m_spClouds, true);
}

void SkyDome::Render() {
    NiFrustum frustum = m_pViewCamera->GetViewFrustum();
    frustum.m_fFar = m_farPlane;
    m_spCamera->SetViewFrustum(frustum);
    NiNodePtr spRoot = m_pEntity->GetRoot();
    spRoot->SetScale((float)fabs((double)(m_pViewCamera->GetViewFrustum().m_fFar * m_scale)));
    spRoot->Update(0.0f, true);
    m_spCamera->SetRotate(m_pViewCamera->GetWorldRotate());
    if (m_bFixedHeight) {
        m_spCamera->SetTranslate(NiPoint3(0.0f, 0.0f, m_height));
    } else {
        m_spCamera->SetTranslate(NiPoint3(0.0f, 0.0f, m_pViewCamera->GetTranslate().z));
    }
    m_spCamera->Animate(0.0f);
    m_spCamera->Click();
}

void SkyDome::CreateClouds() {
    NiNodePtr spModels[s_cloudModelCount];
    spModels[0] = LoadNif(s_cloudModelPaths[0]);
    spModels[1] = LoadNif(s_cloudModelPaths[1]);
    spModels[2] = LoadNif(s_cloudModelPaths[2]);
    spModels[3] = LoadNif(s_cloudModelPaths[3]);
    spModels[4] = LoadNif(s_cloudModelPaths[4]);
    int heading = 0;
    do {
        NiNodePtr spCloud = new NiNode;
        String speed;
        speed.Format("%5d", -(rand() % s_cloudSpeedRange));
        spCloud->SetName(speed.m_chars);
        NiAVObjectPtr spModel = NiStaticCast(NiAVObject, spModels[rand() % s_cloudModelCount]->Clone());
        spModel->SetTranslate(0.0f, 1.0f, 0.0f);
        spModel->SetScale((float)fabs(CLOUD_SCALE));
        spCloud->AttachChild(spModel, true);
        NiMatrix3 turn;
        turn.MakeZRotation(heading * SKY_DEG_TO_RAD);
        int tilt = -(rand() % 10);
        NiMatrix3 tiltRotation;
        tiltRotation.MakeXRotation(tilt * SKY_DEG_TO_RAD);
        spCloud->SetRotate(turn * tiltRotation);
        m_spClouds->AttachChild(spCloud, true);
        heading += rand() % 5 + 10;
    } while (heading < 360);
    m_spClouds->UpdateEffects();
    m_spClouds->UpdateProperties();
    m_spClouds->Update(0.0f, true);
}

void SkyDome::MoveClouds(float time) {
#ifdef PIRATES_MODERN
    // The clouds turn by the time given, every call. The original turns them by this call's time only when
    // CLOUD_STEP has gathered, so at its ~32 fps nearly every frame, and at higher frame rates they turned in 30 Hz
    // steps at a fraction of the speed (each step only a short frame's turn).
    unsigned int count = m_spClouds->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        NiAVObjectPtr spCloud = m_spClouds->GetAt(i);
        if (spCloud != NULL) {
            NiMatrix3 turn;
            turn.MakeZRotation((float)(atof(spCloud->GetName()) * 0.001f * time * SKY_DEG_TO_RAD));
            spCloud->SetRotate(turn * spCloud->GetRotate());
        }
    }
#else
    m_cloudTime += time;
    if (m_cloudTime > CLOUD_STEP) {
        m_cloudTime -= CLOUD_STEP;
        unsigned int count = m_spClouds->GetArrayCount();
        for (unsigned int i = 0; i < count; i++) {
            NiAVObjectPtr spCloud = m_spClouds->GetAt(i);
            if (spCloud != NULL) {
                NiMatrix3 turn;
                turn.MakeZRotation((float)(atof(spCloud->GetName()) * 0.001f * time * SKY_DEG_TO_RAD));
                spCloud->SetRotate(turn * spCloud->GetRotate());
            }
        }
    }
#endif
}

SpyGlass::SpyGlass(NiPointer<NiCamera> viewCamera) {
    m_bShown = false;
    m_frameX = m_depth = m_frameY = 0;
    m_position[0] = m_position[1] = m_position[2] = 0;
    m_angles[0] = m_angles[1] = m_angles[2] = 0;
    m_fov = s_spyGlassInitialFov;
    m_pModel = NULL;
    m_spViewedModel = NULL;
    m_pViewedModelSource = NULL;
    m_bViewModelPending = false;
    CreateModel();
    SetCamera(viewCamera);
    CreateTexture();
}

SpyGlass::~SpyGlass() {
    m_pModel->Detach();
    if (m_pModel != NULL) {
        delete m_pModel;
        m_pModel = NULL;
    }
    m_spCamera = NULL;
    m_spTexture = NULL;
    m_spViewCamera = NULL;
    m_spViewedModel = NULL;
    m_pViewedModelSource = NULL;
}

void SpyGlass::PlaceCamera(int x, int y, int z, int heading, int pitch, int roll, int fov) {
    static NiMatrix3 s_baseRotation(NiPoint3::UNIT_Y, NiPoint3::UNIT_Z, NiPoint3::UNIT_X);
    if (heading != m_angles[0] || pitch != m_angles[1] || roll != m_angles[2]) {
        NiMatrix3 turnY;
        turnY.MakeYRotation(HeadingToRadians(heading));
        NiMatrix3 turnZ;
        turnZ.MakeZRotation(HeadingToRadians(pitch));
        NiMatrix3 turnX;
        turnX.MakeXRotation(HeadingToRadians(roll));
        m_spCamera->SetRotate(s_baseRotation * turnY * turnZ * turnX);
        m_spCamera->Animate(0.0f);
        m_angles[0] = heading;
        m_angles[1] = pitch;
        m_angles[2] = roll;
    }
    if (fov != m_fov) {
#ifdef PIRATES_MODERN
        // Widescreen: the lens is a square texture shown as a 4:3 picture, whatever the screen; vanilla would pass
        // 16:9 with g_bWidescreen set, which nothing does.
        SetCameraFov(m_spCamera, HeadingToDegrees(fov), STANDARD_ASPECT);
#else
        SetCameraFov(m_spCamera, HeadingToDegrees(fov), g_bWidescreen ? WIDESCREEN_ASPECT : STANDARD_ASPECT);
#endif
        m_fov = fov;
    }
    if (x != m_position[0] || y != m_position[1] || z != m_position[2]) {
        m_spCamera->SetTranslate(NiPoint3((float)x, (float)y, (float)z));
        m_position[0] = x;
        m_position[1] = y;
        m_position[2] = z;
    }
    m_spCamera->Animate(0.0f);
}

void SpyGlass::Show(int x, int y, int size, int depth) {
    m_frameX = x - g_hudWidth / 2;
    m_depth = depth;
    m_frameY = g_hudHeight - g_hudHeight / 2 - y;
    m_bShown = true;
    m_size = size;
}

void SpyGlass::Render() {
    m_pModel->Detach();
    if (!m_bShown) {
        ClearLensTexture();
        return;
    }
    if (m_spTexture == NULL) {
        CreateTexture();
    }
    g_spRenderer->SetRenderTarget(m_spTexture);
    if (m_bViewModelPending) {
        RenderViewedModel();
    } else {
        if (m_spViewedModel != NULL) {
            m_spViewedModel = NULL;
            m_pViewedModelSource = NULL;
        }
        // The world, drawn by the world's render with the glass's camera in place of the world camera.
        NiPointer<NiCamera> spWorldCamera = g_spCamera;
        NiFrustum worldFrustum = g_spCamera->GetViewFrustum();
        NiFrustum frustum = m_spCamera->GetViewFrustum();
        g_spCamera = m_spCamera;
        if (frustum.m_fNear != worldFrustum.m_fNear || frustum.m_fFar != worldFrustum.m_fFar) {
            UpdateFogShaderConstants();
        }
        m_spCamera->SetScene(spWorldCamera->GetScene());
        PushScreenState(g_screenId & ~s_spyGlassScreenClear);
        DrawScene();
        PopScreenState();
        g_spCamera->SwapBuffers();
        g_spCamera = spWorldCamera;
        if (frustum.m_fNear != worldFrustum.m_fNear || frustum.m_fFar != worldFrustum.m_fFar) {
            UpdateFogShaderConstants();
        }
    }
    g_spRenderer->SetRenderTarget(NULL);
    DrawModelAt(m_pModel, m_frameX, m_depth, m_frameY, 0, 0, 0, -1, 0, m_size);
    m_spCamera->SetScene(NULL);
    m_bShown = false;
}

void SpyGlass::CreateModel() {
    m_pModel = new SceneModel;
    m_pModel->Load("SpyGlass.nif", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);

    // The lens shows where the mask wrote 1 to the stencil.
    NiStencilPropertyPtr spStencil = new NiStencilProperty;
    spStencil->SetStencilOn(true);
    spStencil->SetStencilFunction(NiStencilProperty::TEST_EQUAL);
    spStencil->SetStencilPassAction(NiStencilProperty::ACTION_KEEP);
    spStencil->SetStencilFailAction(NiStencilProperty::ACTION_KEEP);
    spStencil->SetStencilPassZFailAction(NiStencilProperty::ACTION_KEEP);
    spStencil->SetStencilReference(1);
    NiAVObjectPtr spLens = m_pModel->GetRoot()->GetObjectByName("Rendered");
    NiNodePtr spNode = NiDynamicCast(NiNode, spLens);
    spLens = spNode->GetAt(0);
    spLens->AttachProperty(spStencil);
    NiPropertyPtr spProperty = spLens->GetProperty(NiProperty::ALPHA);
    if (spProperty != NULL) {
        spLens->DetachProperty(spProperty);
    }

    // The mask writes 1 to the stencil and nothing to the colour or depth.
    spStencil = new NiStencilProperty;
    spStencil->SetStencilOn(true);
    spStencil->SetStencilFunction(NiStencilProperty::TEST_ALWAYS);
    spStencil->SetStencilFailAction(NiStencilProperty::ACTION_KEEP);
    spStencil->SetStencilPassAction(NiStencilProperty::ACTION_REPLACE);
    spStencil->SetStencilPassZFailAction(NiStencilProperty::ACTION_KEEP);
    spStencil->SetStencilReference(1);
    NiAlphaPropertyPtr spAlpha = new NiAlphaProperty;
    spAlpha->SetAlphaBlending(true);
    spAlpha->SetSrcBlendMode(NiAlphaProperty::ALPHA_ZERO);
    spAlpha->SetDestBlendMode(NiAlphaProperty::ALPHA_ONE);
    spAlpha->SetAlphaTesting(true);
    spAlpha->SetTestMode(NiAlphaProperty::TEST_GREATEREQUAL);
    spAlpha->SetNoSorter(true);
    spAlpha->SetTestRef(128);
    NiZBufferPropertyPtr spZBuffer = new NiZBufferProperty;
    spZBuffer->SetZBufferTest(false);
    spZBuffer->SetZBufferWrite(false);
    NiAVObjectPtr spMask = m_pModel->GetRoot()->GetObjectByName("Stencil");
    spNode = NiDynamicCast(NiNode, spMask);
    spMask = spNode->GetAt(0);
    spProperty = spMask->GetProperty(NiProperty::ALPHA);
    if (spProperty != NULL) {
        spMask->DetachProperty(spProperty);
    }
    spMask->AttachProperty(spStencil);
    spMask->AttachProperty(spAlpha);
    spMask->AttachProperty(spZBuffer);

    // DIAGNOSTIC (gray square): the model's third part, Plane01/"Editable Mesh" (the compass ring,
    // spyglass_01.dds), is never configured here. Its NIF state is stencil-disabled and alpha-test off with
    // SRCALPHA/INVSRCALPHA blending, and the texture is 24% black at alpha 85 (33% opaque) on a 256x256 quad the
    // size of the lens -- so it darkens everything behind it to 67% in a square around the circular lens, unclipped.
    // Detach it to confirm it is the gray/blue square the user sees over sea. Revert once confirmed.
    NiAVObjectPtr spCompass = m_pModel->GetRoot()->GetObjectByName("Plane01");
    if (spCompass != NULL) {
        m_pModel->GetRoot()->DetachChild(spCompass);
    }

    m_pModel->GetRoot()->UpdateProperties();
}

void SpyGlass::SetCamera(NiPointer<NiCamera> viewCamera) {
    m_spViewCamera = viewCamera;
    m_spCamera = new GameCamera(s_spyGlassFieldOfView);
    m_spCamera->SetRenderer(g_spRenderer);
    m_spCamera->SetViewFrustum(viewCamera->GetViewFrustum());
}

void SpyGlass::CreateTexture() {
#ifdef PIRATES_MODERN
    // A sharper lens at modern resolutions: 1024 (the original's 256), within the device's largest texture.
    unsigned int lensSize = 1024;
    const D3DCAPS9* caps = g_spRenderer->GetDeviceCaps();
    if (caps != NULL) {
        if (lensSize > caps->MaxTextureWidth) lensSize = caps->MaxTextureWidth;
        if (lensSize > caps->MaxTextureHeight) lensSize = caps->MaxTextureHeight;
    }
    if (lensSize < s_lensTextureSize) lensSize = s_lensTextureSize;
#else
    const unsigned int lensSize = s_lensTextureSize;
#endif
    m_spTexture = NiRenderedTexture::Create(lensSize, lensSize, g_spRenderer);
    if (m_spTexture == NULL) {
        // Out of video memory: make room and try once more.
        GetD3DDevice()->EvictManagedResources();
        m_spTexture = NiRenderedTexture::Create(lensSize, lensSize, g_spRenderer);
    }
    NiAVObjectPtr spLens = m_pModel->GetRoot()->GetObjectByName("Rendered");
    NiNodePtr spNode = NiDynamicCast(NiNode, spLens);
    spLens = spNode->GetAt(0);
    NiStaticCast(NiTexturingProperty, spLens->GetProperty(NiProperty::TEXTURING))->SetBaseTexture(m_spTexture);
}

void SpyGlass::ClearLensTexture() {
    NiAVObjectPtr spLens = m_pModel->GetRoot()->GetObjectByName("Rendered");
    NiNodePtr spNode = NiDynamicCast(NiNode, spLens);
    spLens = spNode->GetAt(0);
    NiTexturingProperty* texturing = NiStaticCast(NiTexturingProperty, spLens->GetProperty(NiProperty::TEXTURING));
    NiTexturingProperty::Map* baseMap = texturing->GetBaseMap();
    if (baseMap == NULL) {
        baseMap = new NiTexturingProperty::Map;
        texturing->SetBaseMap(baseMap);
    }
    baseMap->SetTexture(NULL);
    m_spTexture = NULL;
}

void SpyGlass::SetViewedModel(SceneModel* model, int angleZ, int angleX, int angleY, int size) {
    if (model != m_pViewedModelSource) {
        m_spViewedModel = model->Clone(false);
        m_pViewedModelSource = model;
    }
    if (m_spViewedModel != NULL) {
        m_viewAngleZ = angleZ;
        m_viewAngleX = angleX;
        m_viewAngleY = angleY;
        m_viewSize = size;
        m_bViewModelPending = true;
    }
}

void SpyGlass::RenderViewedModel() {
#ifdef PIRATES_BUGFIX
    // The original adds another light to the copy each time it draws it and never takes one off; a message showing
    // the model draws it every frame, so they pile up. The first one is kept and moved.
    NiPointLight* oldLight =
        NiDynamicCast(NiPointLight, m_spViewedModel->GetRoot()->GetObjectByName(s_viewLightName));
    if (oldLight != NULL) {
        oldLight->SetTranslate(m_spCamera->GetWorldTranslate());
    } else
#endif
    {
        // Lit from the camera.
        NiPointLight* light = new NiPointLight;
#ifdef PIRATES_BUGFIX
        light->SetName(s_viewLightName);
#endif
        light->SetAmbientColor(NiColor::WHITE);
        light->SetDiffuseColor(NiColor::WHITE);
        light->AttachAffectedNode(m_spViewedModel->GetRoot());
        light->SetConstantAttenuation(1.0f);
        light->SetLinearAttenuation(0.0f);
        light->SetTranslate(m_spCamera->GetWorldTranslate());
        m_spViewedModel->GetRoot()->AttachChild(light, true);
    }
    NiMatrix3 turnZ;
    turnZ.MakeZRotation(HeadingToRadians(m_viewAngleZ));
    NiMatrix3 turnX;
    turnX.MakeXRotation(HeadingToRadians(m_viewAngleX));
    NiMatrix3 turnY;
    turnY.MakeYRotation(HeadingToRadians(m_viewAngleY));
    m_spViewedModel->GetRoot()->SetScale((float)fabs(m_viewSize * 0.01f));
    m_spViewedModel->GetRoot()->SetRotate(turnZ * turnX * turnY);
    m_spViewedModel->GetRoot()->SetTranslate(NiPoint3(0.0f, 0.0f, 0.0f));
    m_spViewedModel->GetRoot()->UpdateProperties();
    m_spViewedModel->GetRoot()->UpdateEffects();
    m_spViewedModel->GetRoot()->Update(0.0f, true);
    m_spCamera->SetRenderer(g_spRenderer);
    m_spCamera->SetScene(m_spViewedModel->GetRoot());
    m_spCamera->Animate(0.0f);
    m_spCamera->Clear(NiRenderer::CLEAR_BACKBUFFER | NiRenderer::CLEAR_ZBUFFER | NiRenderer::CLEAR_STENCIL);
    m_spCamera->Click();
    m_spCamera->SwapBuffers();
    m_bViewModelPending = false;
}
