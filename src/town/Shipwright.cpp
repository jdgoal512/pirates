#include "town/Shipwright.h"

#include <NiLight.h>
#include <stdlib.h>
#include <string.h>

#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "render/CameraOrbit.h"
#include "render/FAnimation.h"
#include "render/FShadowManager.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/ModelNodes.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/MapShips.h"
#include "scene/CrewModels.h"
#include "ui/FxWidgets.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The yard's models, made by Open and released by Close.
enum {
    SWM_Shipwright = 0,
    SWM_Player = 1,
    SWM_Pouch = 2,
    SWM_Scene = 3,
    SWM_Dock = 4,
    SWM_COUNT = 5,
};

// The fleet's ships afloat in the yard, by fleet slot: clones of the ship types' models in the player's colours.
static SceneModelPtr s_shipwrightFleetModels[FLEET_SIZE];
static SceneModelPtr s_shipwrightModels[SWM_COUNT];
// The fleet slot of the ship shown, s_shipwrightNoShip before the first.
static const int s_shipwrightNoShip = -1;
static int s_shipwrightShip = s_shipwrightNoShip;
// The player's animation (eShipwrightPlayerAnimation) and when it started (g_currentScaledInputLogTimeMs).
static int s_shipwrightPlayerAnimation;
#ifdef PIRATES_MODERN
static double s_shipwrightPlayerAnimationStart;  // exact: the player's animation (whole ms held the pose)
#else
static int s_shipwrightPlayerAnimationStart;
#endif
// The fleet scrolls past the dock, 800 units a slot, towards the ship shown.
static int s_shipwrightScroll;
static int s_shipwrightScrollRate;
#ifdef PIRATES_MODERN
// The original's loop drew as fast as the present let it (no wait; in full screen the display's refresh, mostly
// 60 Hz), stepping the scroll a frame: it is stepped on the frame's time in frames of that length, kept in full.
static const double SHIPWRIGHT_FRAME_MS = 1000.0 / 60.0;
static double s_shipwrightScrollFull;
static double s_shipwrightScrollRateFull;
#endif

static const int s_shipwrightScreenId = SCREEN_WORLD_GLOW | SCREEN_DRAW_SKY | SCREEN_DRAW_WATER |
    SCREEN_DRAW_MODELS | SCREEN_DRAW_SHADOWS | SCREEN_DRAW_ACTORS | SCREEN_DRAW_INTERFACE |
    SCREEN_DRAW_MODEL_LAYER1 | SCREEN_DRAW_MODEL_LAYER2 | SCREEN_DRAW_MODEL_LAYER3 |
    SCREEN_DRAW_TIMED_EFFECTS | SCREEN_DRAW_WIDGETS;
static const int s_shipwrightTimeOfDay = 750;  // hhmm
static const int s_shipwrightSlotWidth = 800;
static const int s_shipwrightTypeCount = sizeof(g_shipTypes) / sizeof(g_shipTypes[0]);
#ifdef PIRATES_DC
static const int s_shipwrightUpgradeCount = 9;  // Director's Cut: with the Boarding Platform (bit 8)
#else
static const int s_shipwrightUpgradeCount = 8;  // the bits of eShipUpgrades
#endif

// The ship models' flag animations (the hulls' .kfm: main_flag, aft_flag).
static const int s_shipwrightMainFlagAnimation = 9;
static const int s_shipwrightAftFlagAnimation = 11;

// The prices (GetShipwrightPriceLevel): per size of ship in a nation's city and elsewhere; a repair's damage is
// divided by the second pair (a settlement's yard is dearer); no ship sells for less than the minimum.
static const int s_shipwrightNationPriceLevel = 25;
static const int s_shipwrightOtherPriceLevel = 15;
static const int s_shipwrightSettlementRepairDivisor = 30;
static const int s_shipwrightRepairDivisor = 50;
static const int s_shipwrightMinSalePrice = 10;

// The fleet's scroll counts as stopped (the people stand at the dock) within this rate.
static const int s_shipwrightSettledScrollRate = 50;

// HUD depths: the panel's frame and the selected action's bar are drawn this many models back.
static const int s_shipwrightFrameDepth = 30000;
static const int s_shipwrightBarDepth = 25000;

static const unsigned int s_shipwrightModelColour = 0xffffffff;  // untinted
static const unsigned int s_shipwrightTextColour = 0xffffffff;
static const unsigned int s_shipwrightDisabledColour = 0x80ffffff;
static const unsigned int s_shipwrightWarningColour = 0xffc00000;  // damage, cargo to dump
static const unsigned int s_shipwrightNameColour = 0xffffcc00;
static const unsigned int s_shipwrightSelectedColour = 0xc0204080;

// The sale's confirmation box.
enum eShipwrightSellChoice {
    SHIPWRIGHT_SELL_YES = 0,
    SHIPWRIGHT_SELL_NO = 1,
};

// The panel's corners, in interface units.
static inline int ShipwrightLeft()
{
    return g_hudWidth / 32 + g_hudWidth / 3;
}

static inline int ShipwrightTop()
{
    return g_hudHeight / 32 + g_hudHeight / 24;
}

static inline int ShipwrightBottom()
{
    return g_hudHeight * 3 / 4 + g_hudHeight / 24 - g_hudHeight / 14;
}

static inline void StartShipwrightPlayerAnimation(int animation)
{
    if (s_shipwrightPlayerAnimation != animation) {
        s_shipwrightPlayerAnimation = animation;
        s_shipwrightPlayerAnimationStart = g_currentScaledInputLogTimeMs;
    }
}

// The number of upgrades the ship has.
static __forceinline int CountShipUpgrades(int upgrades)
{
    int count = (upgrades & SU_CopperPlating) ? 1 : 0;
    if (upgrades & SU_CottonSails) {
        count++;
    }
    if (upgrades & SU_TripleHammocks) {
        count++;
    }
    if (upgrades & SU_IronScantlings) {
        count++;
    }
    if (upgrades & SU_ChainShot) {
        count++;
    }
    if (upgrades & SU_GrapeShot) {
        count++;
    }
    if (upgrades & SU_FinePowder) {
        count++;
    }
    if (upgrades & SU_BronzeCannon) {
        count++;
    }
    return count;
}

// What a city's shipwright charges per size of ship: a nation's city more than a haven, a village or a settlement.
static __forceinline int GetShipwrightPriceLevel(int cityIndex)
{
    return g_cityStats[cityIndex].type >= CT_PirateHaven ? s_shipwrightOtherPriceLevel : s_shipwrightNationPriceLevel;
}

bool ShipwrightListener::OnEvent(FxWidget* widget, int event, int arg1, int arg2)
{
    int button = SHIPWRIGHT_BUTTON_NONE;
    if (widget != NULL) {
        for (int i = 0; i < SHIPWRIGHT_BUTTON_COUNT; ++i) {
            if (m_shipwright->m_buttons[i] == widget) {
                button = i;
                break;
            }
        }
    }
    if (button == SHIPWRIGHT_BUTTON_NONE) {
        if (m_activeButton != SHIPWRIGHT_BUTTON_NONE) {
            m_shipwright->m_buttons[m_activeButton]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        }
        m_activeButton = SHIPWRIGHT_BUTTON_NONE;
        return true;
    }
    if (!IsShipwrightShipButton(button)) {
        return true;
    }
    switch (event) {
    case FXE_Click:
        m_activeButton = button;
        m_shipwright->SelectShip(button - SHIPWRIGHT_BUTTON_SHIP);
        return true;
    case FXE_Enter:
        if (m_activeButton != button && s_shipwrightShip != button - SHIPWRIGHT_BUTTON_SHIP) {
            widget->m_animation->Play(FXB_Highlight, 1.0f, 0, 0.0f, 1.0f);
            PlayMenuSound(MNS_MouseOver);
        }
        if (m_activeButton != SHIPWRIGHT_BUTTON_NONE &&
            m_activeButton != s_shipwrightShip + button - SHIPWRIGHT_BUTTON_SHIP) {
            m_shipwright->m_buttons[m_activeButton]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        }
        m_activeButton = button;
        return true;
    case FXE_Leave:
        if (m_activeButton != SHIPWRIGHT_BUTTON_NONE && s_shipwrightShip != button - SHIPWRIGHT_BUTTON_SHIP) {
            m_shipwright->m_buttons[m_activeButton]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        }
        m_activeButton = SHIPWRIGHT_BUTTON_NONE;
        return true;
    }
    return true;
}

Shipwright::Shipwright(int upgrade, int cityIndex)
{
    s_shipwrightShip = s_shipwrightNoShip;
    s_shipwrightPlayerAnimationStart = g_currentScaledInputLogTimeMs;
    s_shipwrightPlayerAnimation = SPA_Idle;
    s_shipwrightScrollRate = 0;
    s_shipwrightScroll = 0;
#ifdef PIRATES_MODERN
    s_shipwrightScrollRateFull = 0.0;
    s_shipwrightScrollFull = 0.0;
#endif
    m_upgrade = upgrade;
    m_cityIndex = cityIndex;
    m_selected = SA_None;
    m_listener = new ShipwrightListener(this);
    m_widgets = new FxWidgetManager;
    {
        FxWidgetPtr spRoot = m_widgets->m_root;
        spRoot->m_pListener = m_listener;
    }
    g_pInterface = new FInterface;
    g_pInterface->m_widgets = m_widgets;
    Open();
    Run();
    if (m_widgets != NULL) {
        delete m_widgets;
        m_widgets = NULL;
    }
    if (m_listener != NULL) {
        delete m_listener;
        m_listener = NULL;
    }
    if (g_pInterface != NULL) {
        delete g_pInterface;
        g_pInterface = NULL;
    }
}

Shipwright::~Shipwright()
{
    Close();
}

void Shipwright::Open()
{
    WaitCursor waitCursor;
    g_dialogFrameTexture = "TBB_HigherAlpha.dds";
    LoadMenuFonts();
    m_bWaterShown = g_pWater->m_bShown;
    m_savedTimeOfDay = g_timeOfDay;
    m_savedLightDirection = g_lightDirection;
    if (!m_bWaterShown) {
        g_pWater->Show();
    }
    PushScreenState(s_shipwrightScreenId);
    SetTimeOfDay(s_shipwrightTimeOfDay);
    g_lightDirection = NiPoint3(-9948.0f, 9729.0f, -21365.0f);
    g_bUpdateEffects = 1;
    g_pShadowManager->SetShadowColor(NiColorA(0.0f, 0.0f, 0.0f, 0.4f));

    s_shipwrightModels[SWM_Shipwright] =
        CreateCrewModel(g_cityStats[m_cityIndex].nation, CREW_MODEL_SHIPWRIGHT, m_cityIndex);
    s_shipwrightModels[SWM_Player] = LoadCharacterModel(g_spActorRoot, "shipw_pc.kfm", 0, 0, 0, 0,
                                                        s_shipwrightModelColour, SMF_BACKGROUND, 0, 0, 0, 0);
    s_shipwrightModels[SWM_Pouch] = new SceneModel("pouch.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                                   s_shipwrightModelColour, 0, 0, 0, 0);
    s_shipwrightModels[SWM_Dock] = new SceneModel("sw_dock.nif", SMF_BACKGROUND, g_spModelRoot, 0, 0, 0, 0,
                                                  s_shipwrightModelColour, 0, 0, 0, 0);
    s_shipwrightModels[SWM_Scene] = new SceneModel("sw_scene.nif", SMF_BACKGROUND, g_spModelRoot, 0, 0, 0, 0,
                                                   s_shipwrightModelColour, 0, 0, 0, 0);
    // The player is dressed for his rank with the city's nation; in a haven, a village or a settlement as he
    // started.
    if (g_cityStats[m_cityIndex].nation < NAT_Pirate) {
        int nation = g_cityStats[m_cityIndex].nation;
        DressPlayerModel(s_shipwrightModels[SWM_Player], (eRank)g_player.promotions[nation], (eNation)nation,
                         g_player.aging);
    } else {
        DressPlayerModel(s_shipwrightModels[SWM_Player], R_None, (eNation)g_player.allegiance, g_player.aging);
    }
    s_shipwrightModels[SWM_Scene]->GetRoot();
    AttachEffectToDummies(s_shipwrightModels[SWM_Scene], "fx_dock", s_shipwrightModels[SWM_Dock], 50, -1);
    NiPoint3 shadowPoint = GetNodePosition(s_shipwrightModels[SWM_Scene], "shadow_01");
    s_shipwrightModels[SWM_Scene]->m_shadowPoint = shadowPoint;
    s_shipwrightModels[SWM_Dock]->m_shadowPoint = shadowPoint;
    s_shipwrightModels[SWM_Shipwright]->m_shadowPoint = shadowPoint;
    s_shipwrightModels[SWM_Player]->m_shadowPoint = shadowPoint;
    s_shipwrightModels[SWM_Pouch]->m_shadowPoint = shadowPoint;

    PushWorldLightsOff();
    g_pSceneLight->SetSwitch(true);
    g_pAmbientLight->SetSwitch(true);
    g_pSceneLight->AttachAffectedNode(g_spWaterRoot);
    g_pAmbientLight->AttachAffectedNode(g_spWaterRoot);
    {
        NiNodePtr basin = g_pWater->m_spBasin;
        g_pSceneLight->AttachAffectedNode(basin);
    }
    {
        NiNodePtr basin = g_pWater->m_spBasin;
        g_pAmbientLight->AttachAffectedNode(basin);
    }
    g_pSceneLight->AttachAffectedNode(g_spModelRoot);
    g_pAmbientLight->AttachAffectedNode(g_spModelRoot);
    s_shipwrightModels[SWM_Scene]->SetLitNode(s_shipwrightModels[SWM_Scene]->GetRoot());
    s_shipwrightModels[SWM_Scene]->SetLitNode(s_shipwrightModels[SWM_Player]->GetRoot());
    s_shipwrightModels[SWM_Scene]->SetLitNode(s_shipwrightModels[SWM_Pouch]->GetRoot());
    s_shipwrightModels[SWM_Scene]->SetLitNode(s_shipwrightModels[SWM_Shipwright]->GetRoot());

    for (int i = 0; i < FLEET_SIZE; ++i) {
        s_shipwrightFleetModels[i] = NULL;
        const Ship& s = g_ships[i];
        if (s.type != ST_None) {
#ifdef PIRATES_DC
            s_shipwrightFleetModels[i] = g_shipTypeModels[DcShipKind(s.type)].Clone(false);  // 2004: helper C9
#else
            s_shipwrightFleetModels[i] = g_shipTypeModels[s.type % SHIP_KINDS].Clone(false);
#endif
            s_shipwrightFleetModels[i]->SetHullDamage(s.hullDamage);
            s_shipwrightFleetModels[i]->SetSailDamage(s.sailDamage);
            s_shipwrightFleetModels[i]->SetCopperPlating((unsigned char)s.upgrades & SU_CopperPlating);
            s_shipwrightFleetModels[i]->SetShipNation("pir", FliesCaptainsFlag(i), false);
            RefreshPlayerSkin(s_shipwrightFleetModels[i]);
            RefreshPlayerSkin(s_shipwrightFleetModels[i]->m_pLowDetail);
        }
    }
}

void Shipwright::Close()
{
    WaitCursor waitCursor;
    g_dialogFrameTexture = "TBB.dds";
    g_lightDirection = m_savedLightDirection;
    g_clickRegionCount = 0;
    UpdateCrewAndCargoAllocation(0, 0);
    g_pSceneLight->DetachAffectedNode(g_spWaterRoot);
    g_pAmbientLight->DetachAffectedNode(g_spWaterRoot);
    {
        NiNodePtr basin = g_pWater->m_spBasin;
        g_pSceneLight->DetachAffectedNode(basin);
    }
    {
        NiNodePtr basin = g_pWater->m_spBasin;
        g_pAmbientLight->DetachAffectedNode(basin);
    }
    g_pSceneLight->DetachAffectedNode(g_spModelRoot);
    g_pAmbientLight->DetachAffectedNode(g_spModelRoot);
    PopWorldLights();
    g_bUpdateEffects = 1;
    s_shipwrightModels[SWM_Scene]->ClearLitNode(s_shipwrightModels[SWM_Scene]->GetRoot());
    s_shipwrightModels[SWM_Scene]->ClearLitNode(s_shipwrightModels[SWM_Player]->GetRoot());
    s_shipwrightModels[SWM_Scene]->ClearLitNode(s_shipwrightModels[SWM_Pouch]->GetRoot());
    s_shipwrightModels[SWM_Scene]->ClearLitNode(s_shipwrightModels[SWM_Shipwright]->GetRoot());
    RemoveEffectFromDummies(s_shipwrightModels[SWM_Scene], "fx_dock", s_shipwrightModels[SWM_Dock]);
    if (!m_bWaterShown) {
        g_pWater->Hide();
    }
    PopScreenState();
    SetTimeOfDay(m_savedTimeOfDay);
    g_bUpdateEffects = 1;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        s_shipwrightFleetModels[i] = NULL;
    }
    for (int i = 0; i < SWM_COUNT; ++i) {
        s_shipwrightModels[i] = NULL;
    }
    ReleaseSound2D(&g_merchantSpeech);
}

void Shipwright::Run()
{
#ifdef PIRATES_MODERN
    // Widescreen: the dock is an authored set drawn with the world camera: capped like the others (at most 16:9).
    // Vanilla has a 4:3 screen.
    SceneAspectCapScope sceneCap;
#endif
    int lastCursorX = -1;
    int lastCursorY = -1;
    SceneModelPtr spShipIcon = new SceneModel("mapShipIcon01.nif", 0, g_spInterfaceRoot, 0, 0, 0, 0,
                                              s_shipwrightModelColour, 0, 0, 0, 0);
#ifdef PIRATES_MODERN
    // Pirate-haven relations: a haven's shipwright turns away a pirate-hunter and the one who dug up the resident
    // captain's treasure.
    if (g_bPirateHavenRelations && g_cityStats[m_cityIndex].nation == NAT_Pirate) {
        const char* refusal = NULL;
        if (g_player.favorWithNations[NAT_Pirate] < HAVEN_HOSTILE_FAVOR_BELOW) {
            refusal = g_textPirateHunter;
        } else if (HasHavenCaptainGrudge(m_cityIndex)) {
            refusal = g_textCaptainGrudge;
        }
        if (refusal != NULL) {
            g_textFormatter.SetText(refusal);
            WordWrap(48, 0);
            ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 0, MESSAGE_BOX_NO_TIMEOUT, DrawShipwrightScene, NULL,
                           -1, false, false);
            return;
        }
    }
#endif
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h, D37): what A does to the ship shown, and the fleet's ships when there are
    // more than one.
    PadLegendScope legend(NULL);
#endif
    for (;;) {
        if (g_bQuitting) {
            return;
        }
        g_clickRegionCount = 0;
        UpdateButtons();
        if (s_shipwrightShip == s_shipwrightNoShip) {
            SelectShip(0);
        }
        int repairCost = GetShipRepairCost(m_cityIndex, s_shipwrightShip);
        int salePrice = GetShipSalePrice(m_cityIndex, s_shipwrightShip);
        int upgradeCost = GetShipUpgradeCost(m_cityIndex, s_shipwrightShip);
        bool canRepair = (g_ships[s_shipwrightShip].sailDamage > 0 || g_ships[s_shipwrightShip].hullDamage > 0) &&
                         g_player.stock[GT_Gold] >= repairCost;
        bool canSell = g_player.nShips > 1;
        bool canUpgrade = m_upgrade != SHIPWRIGHT_NO_UPGRADE &&
                          !(g_ships[s_shipwrightShip].upgrades & (1 << m_upgrade)) &&
                          g_player.stock[GT_Gold] > upgradeCost;
        // Selling a ship takes her hold and her hammocks with her.
        int space = GetAvailableCargoSpace(true);
        int crewCapacity = GetCrewCapacity(true);
        bool mustDumpCargo = canSell && space - g_shipTypes[g_ships[s_shipwrightShip].type].maxCargo < 0;
        bool losesCrew = canSell && crewCapacity - g_shipTypes[g_ships[s_shipwrightShip].type].maxCrew < g_player.crew;

        DrawShipwrightScene();
        g_hudModelCount += s_shipwrightFrameDepth;
        g_bHudDepthReversed = true;
        DrawDialogFrame((int)(g_hudWidth / 2 + 240.96f), 54 - (int)(g_hudHeight * 3 / 4 * -1.5f),
                        g_hudWidth / 3 - g_hudWidth / 18 + 32,
                        g_hudHeight / 24 - g_hudHeight / 5 - 8, HQF_NO_DEPTH_TEST);
        g_hudModelCount -= s_shipwrightFrameDepth;
        g_bHudDepthReversed = false;

        // The ship: her type, her name, her damage.
#ifdef PIRATES_DC
        // The original takes the type % 27; with the Carrack % 28 (2004: fixes_b, 0x4D6893).
        int type = g_ships[s_shipwrightShip].type % DcShipTypeCount();
#else
        int type = g_ships[s_shipwrightShip].type % s_shipwrightTypeCount;
#endif
        g_textFormatter.SetText("@SHIPTYPE (@NUM tons)", type, g_shipTypes[type].maxCargo);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 32, ShipwrightTop() + 22, 65, s_shipwrightTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("'@SHIPNAME'", g_playerShipNames[s_shipwrightShip % FLEET_SIZE]);
        TruncateTextToWidth(g_hudWidth / 2 - g_hudWidth / 16 + 64, NULL);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 32, ShipwrightTop(), 100, s_shipwrightNameColour,
                    HUD_ALIGN_LEFT, -1, 0);
        if (mustDumpCargo) {
            g_textFormatter.SetText("You will need to dispose of @NUM tons of cargo if you sell this ship.\n",
                              abs(space - g_shipTypes[g_ships[s_shipwrightShip].type].maxCargo));
            WordWrap(38, 0);
            DrawHudText(NULL, g_strBuffer, (g_hudWidth / 2 + 64) / 2 + ShipwrightLeft() + 32,
                        ShipwrightTop() + 38, 55, s_shipwrightWarningColour, HUD_ALIGN_LEFT, -1, 0);
        }
        int sailDamage = g_ships[s_shipwrightShip].sailDamage;
        g_textFormatter.SetText("Sail Damage: @NUM%", sailDamage);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 32, ShipwrightTop() + 38, 55,
                    sailDamage > 0 ? s_shipwrightWarningColour : s_shipwrightTextColour, HUD_ALIGN_LEFT, -1, 0);
        int hullDamage = g_ships[s_shipwrightShip].hullDamage;
        g_textFormatter.SetText("Hull Damage: @NUM%", hullDamage);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 32, ShipwrightTop() + 50, 55,
                    hullDamage > 0 ? s_shipwrightWarningColour : s_shipwrightTextColour, HUD_ALIGN_LEFT, -1, 0);

        // The city's upgrade.
        if (m_upgrade != SHIPWRIGHT_NO_UPGRADE) {
            if (g_ships[s_shipwrightShip].upgrades & (1 << m_upgrade)) {
                g_textFormatter.SetText("The shipwright can upgrade your ships with @UPGRADE (@UPGRADED).", m_upgrade,
                                  m_upgrade);
            } else {
                g_textFormatter.SetText("The shipwright offers to upgrade your ship with @UPGRADE (@UPGRADED). ",
                                  m_upgrade, m_upgrade);
                if (!canUpgrade) {
                    g_textFormatter.AppendText("Unfortunately, you need @NUM gold.", upgradeCost);
                }
            }
            WordWrap(50, 0);
            g_hudTextSize = 51;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 32 + g_hudWidth / 3 * 2 - 28, ShipwrightBottom() - 82,
                        51, s_shipwrightTextColour, HUD_ALIGN_LEFT, -1, 0);
        }

        // The player's gold and hold.
        DrawSceneModelScaled(&g_goodIcons[GT_Gold], ShipwrightLeft() + 32, ShipwrightBottom() - 90, 35.0f);
        g_textFormatter.SetText("Gold: @NUM", g_player.stock[GT_Gold]);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 56, ShipwrightBottom() - 84, 65, s_shipwrightTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        DrawSceneModelScaled(spShipIcon, ShipwrightLeft() + 40, ShipwrightBottom() - 58, 35.0f);
        g_textFormatter.SetText("Space in hold: @NUM tons", space);
        WordWrap(30, 0);
        DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 56, ShipwrightBottom() - 66, 65, s_shipwrightTextColour,
                    HUD_ALIGN_LEFT, -1, 0);

        // The ship's upgrades, one under the other.
        int upgradeY = 121;
        for (int upgrade = 0; upgrade < s_shipwrightUpgradeCount; ++upgrade) {
            if (g_ships[s_shipwrightShip].upgrades & (1 << upgrade)) {
                g_textFormatter.SetText("@UPGRADE", upgrade);
                DrawHudModel(&g_upgradeIconModels[upgrade],
                          ShipwrightLeft() - g_hudWidth / 5 + g_hudWidth / 2 + 80, upgradeY + 8, 55.0f, 0.0f);
                DrawHudText(NULL, g_strBuffer, ShipwrightLeft() - g_hudWidth / 5 + g_hudWidth / 2 + 88,
                            upgradeY, 55, s_shipwrightTextColour, HUD_ALIGN_LEFT, -1, 0);
                upgradeY += 16;
            }
        }

        // The ship herself, turning.
        int xOffset;
        int size;
        int angle;
        int yOffset;
        int shown = s_shipwrightShip;
        GetShipHudModelPose(&xOffset, &size, &angle, &yOffset, (eShipType)g_ships[shown].type);
        if (m_spShipModel == NULL && s_shipwrightFleetModels[shown] != NULL) {
            m_spShipModel = s_shipwrightFleetModels[shown]->Clone(false);
            m_spShipModel->m_pParent = g_spInterfaceRoot;
            m_spShipModel->m_pLowDetail->m_pParent = g_spInterfaceRoot;
        }
        DrawInterfaceModelAt(-100, g_hudWidth / 4 + g_hudWidth / 3 + 64, g_hudHeight / 24 + g_hudHeight / 3,
                     m_spShipModel, 0x40000000, 0, 0, size * 100 / 100, 0, g_currentScaledInputLogTimeMs);

        // The actions: a button and its price, highlighted when selected, clickable when the player can.
        if (!canRepair && g_ships[s_shipwrightShip].sailDamage <= 0 && g_ships[s_shipwrightShip].hullDamage <= 0) {
            if (m_buttons[SA_Repair] != NULL) {
                m_buttons[SA_Repair]->SetAppCulled(true);
            }
        } else {
            m_buttons[SA_Repair]->SetAppCulled(false);
            g_textFormatter.SetText("Repair\n@NUM gold", repairCost);
            g_hudTextSize = 60;
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            if (m_selected == SA_Repair) {
                g_hudModelCount += s_shipwrightBarDepth;
                g_bHudDepthReversed = true;
                DrawHudQuad(NULL, 0, 0, 0, 0, ShipwrightLeft(), ShipwrightTop() + 28, width + 96, 64,
                            s_shipwrightSelectedColour, 0xa0 | HQF_NO_DEPTH_TEST);
                g_hudModelCount -= s_shipwrightBarDepth;
                g_bHudDepthReversed = false;
            }
            DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 74, ShipwrightTop() + 86, 60,
                        canRepair ? s_shipwrightTextColour : s_shipwrightDisabledColour, HUD_ALIGN_LEFT, -1, 0);
            if (canRepair) {
                AddClickRegion(SA_Repair, ShipwrightLeft() + 24, ShipwrightTop() + 78, ShipwrightLeft() + 72 + width,
                               ShipwrightTop() + 120);
            }
        }
        if (!canSell) {
            if (m_buttons[SA_Sell] != NULL) {
                m_buttons[SA_Sell]->SetAppCulled(true);
            }
        } else {
            m_buttons[SA_Sell]->SetAppCulled(false);
            g_textFormatter.SetText("Sell\n@NUM gold", salePrice);
            g_hudTextSize = 60;
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            if (m_selected == SA_Sell) {
                g_hudModelCount += s_shipwrightBarDepth;
                g_bHudDepthReversed = true;
                DrawHudQuad(NULL, 0, 0, 0, 0, ShipwrightLeft(), ShipwrightTop() + 98, width + 96, 56,
                            s_shipwrightSelectedColour, 0xa0 | HQF_NO_DEPTH_TEST);
                g_hudModelCount -= s_shipwrightBarDepth;
                g_bHudDepthReversed = false;
            }
            DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 74, ShipwrightTop() + 136, 60, s_shipwrightTextColour,
                        HUD_ALIGN_LEFT, -1, 0);
            AddClickRegion(SA_Sell, ShipwrightLeft() + 24, ShipwrightTop() + 128, ShipwrightLeft() + 72 + width,
                           ShipwrightTop() + 170);
        }
        if (!canUpgrade) {
            if (m_buttons[SA_Upgrade] != NULL) {
                m_buttons[SA_Upgrade]->SetAppCulled(true);
            }
        } else {
            m_buttons[SA_Upgrade]->SetAppCulled(false);
            g_textFormatter.SetText("Upgrade: @UPGRADE\n@NUM gold", m_upgrade, upgradeCost);
            WordWrap(35, 0);
            g_hudTextSize = 60;
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            if (m_selected == SA_Upgrade) {
                g_hudModelCount += s_shipwrightBarDepth;
                g_bHudDepthReversed = true;
                DrawHudQuad(NULL, 0, 0, 0, 0, ShipwrightLeft(), ShipwrightTop() + 168, width + 96, 56,
                            s_shipwrightSelectedColour, 0xa0 | HQF_NO_DEPTH_TEST);
                g_hudModelCount -= s_shipwrightBarDepth;
                g_bHudDepthReversed = false;
            }
            DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 74, ShipwrightTop() + 186, 60, s_shipwrightTextColour,
                        HUD_ALIGN_LEFT, -1, 0);
            AddClickRegion(SA_Upgrade, ShipwrightLeft() + 24, ShipwrightTop() + 178, ShipwrightLeft() + 72 + width,
                           ShipwrightTop() + 220);
        }
        for (int i = 0; i < FLEET_SIZE; ++i) {
            FxWidget* button = m_buttons[SHIPWRIGHT_BUTTON_SHIP + i];
            if (button != NULL) {
                button->SetAppCulled(g_ships[i].type == -1);
            }
        }

#ifdef PIRATES_MODERN
        if (UsePadPrompts()) {
            // While the pad is the device in use the mouse's resting place does not choose (a real mouse move makes
            // the mouse the device again), and an action the player can take is always selected, so A does what the
            // legend says: the first one from the top when the screen opens or the one selected went (done, or the
            // ship changed).
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            bool available = (m_selected == SA_Repair && canRepair) || (m_selected == SA_Sell && canSell) ||
                             (m_selected == SA_Upgrade && canUpgrade);
            if (!available) {
                int action = canRepair ? SA_Repair : canSell ? SA_Sell : canUpgrade ? SA_Upgrade : SA_None;
                Select(SA_None);
                if (action != SA_None) {
                    m_buttons[action]->m_animation->Play(FXB_Highlight, 1.0f, 0, 0.0f, 1.0f);
                    m_selected = action;
                }
            }
            char text[128];
            text[0] = '\0';
            if (m_selected == SA_Repair) {
                strcat(text, "<A> Repair   ");
            } else if (m_selected == SA_Sell) {
                strcat(text, "<A> Sell   ");
            } else if (m_selected == SA_Upgrade) {
                strcat(text, "<A> Upgrade   ");
            }
            if (g_player.nShips > 1) {
                strcat(text, "<DPADLEFT> <DPADRIGHT> Ships   ");
            }
            strcat(text, "<B> Back");
            legend.Set(text);
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            Select(HitTestClickRegions(g_cursorX, g_cursorY));
        }
        int active = m_listener->m_activeButton;
        if (IsShipwrightShipButton(active)) {
            int slot = active - SHIPWRIGHT_BUTTON_SHIP;
            g_textFormatter.SetText("Ship #@NUM", slot + 1);
            DrawHudText(NULL, g_strBuffer, ShipwrightLeft() + 56 + slot * 42, ShipwrightBottom() + 22, 51,
                        s_shipwrightTextColour, HUD_ALIGN_CENTRED, -1, 0);
        }
        DrawContinueButton(g_hudHeight - 90, false, g_hudWidth - 58, SHIPWRIGHT_REGION_EXIT);
        RenderFrame(false, 0.0f, NULL);

        int key = GetInput("Menu");
        if (key == '\r') {
            key = m_selected + INPUT_KEY_REGION;
        }
        switch (key) {
        case VK_ESCAPE:
        case INPUT_KEY_REGION + SHIPWRIGHT_REGION_EXIT:
#ifdef PIRATES_MODERN
            // Scene fades: the dock's last frame fades out over the town card (render/TimedEffects.h), taken while
            // its buttons and aspect cap are still there. Vanilla cuts.
            CaptureSceneFade();
#endif
            return;
        case INPUT_KEY_VIRTUAL + VK_LEFT:
            SelectShip((s_shipwrightShip == 0 ? g_player.nShips : s_shipwrightShip) - 1);
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            MoveSelectionUp(canRepair, canSell, canUpgrade);
            break;
        case INPUT_KEY_VIRTUAL + VK_RIGHT:
            SelectShip((s_shipwrightShip + 1) % g_player.nShips);
            break;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            MoveSelectionDown(canRepair, canSell, canUpgrade);
            break;
        case INPUT_KEY_VIRTUAL + '1':
        case INPUT_KEY_VIRTUAL + '2':
        case INPUT_KEY_VIRTUAL + '3':
        case INPUT_KEY_VIRTUAL + '4':
        case INPUT_KEY_VIRTUAL + '5':
        case INPUT_KEY_VIRTUAL + '6':
        case INPUT_KEY_VIRTUAL + '7':
        case INPUT_KEY_VIRTUAL + '8': {
            int slot = key - (INPUT_KEY_VIRTUAL + '1');
            if (slot >= 0 && slot <= g_player.nShips - 1) {
                SelectShip(slot);
            } else {
                PlayMenuSound(MNS_Back);
            }
            break;
        }
        case INPUT_KEY_REGION + SA_Repair:
            g_player.stock[GT_Gold] -= repairCost;
            g_ships[s_shipwrightShip].hullDamage = 0;
            g_ships[s_shipwrightShip].sailDamage = 0;
            PlayMenuSound(MNS_ButtonClick);
#ifdef PIRATES_BUGFIX
            // The fleet model took the damage of g_ships[FLEET_SIZE], the first ship outside the fleet.
            s_shipwrightFleetModels[s_shipwrightShip]->SetHullDamage(g_ships[s_shipwrightShip].hullDamage);
            s_shipwrightFleetModels[s_shipwrightShip]->SetSailDamage(g_ships[s_shipwrightShip].sailDamage);
#else
            s_shipwrightFleetModels[s_shipwrightShip]->SetHullDamage(g_ships[FLEET_SIZE].hullDamage);
            s_shipwrightFleetModels[s_shipwrightShip]->SetSailDamage(g_ships[FLEET_SIZE].sailDamage);
#endif
            m_spShipModel = NULL;
            m_selected = SA_None;
            StartShipwrightPlayerAnimation(SPA_Repair);
            break;
        case INPUT_KEY_REGION + SA_Sell: {
            if (mustDumpCargo || losesCrew) {
                int tons = abs(space - g_shipTypes[g_ships[s_shipwrightShip].type].maxCargo);
                int crew = abs(g_shipTypes[g_ships[s_shipwrightShip].type].maxCrew - crewCapacity + g_player.crew);
                if (mustDumpCargo) {
                    if (losesCrew) {
                        g_textFormatter.SetText("Are you sure you want to sell this ship and dump @NUM tons of cargo and "
                                          "lose @NUM crew?\n 'Yes, I'm sure.'\n 'On second thought, no.'\n",
                                          tons, crew);
                    } else {
                        g_textFormatter.SetText("Are you sure you want to sell this ship and dump @NUM tons of cargo?\n "
                                          "'Yes, I'm sure.'\n 'On second thought, no.'\n",
                                          tons);
                    }
                } else {
                    g_textFormatter.SetText("Are you sure you want to sell this ship and lose @NUM crew?\n 'Yes, I'm "
                                      "sure.'\n 'On second thought, no.'\n",
                                      crew);
                }
                {
                    FxWidgetPtr spRoot = m_widgets->m_root;
                    spRoot->SetAppCulled(true);
                }
                g_clickRegionCount = 0;
                g_hudTextSize = 65;
                WordWrap(48, 0);
                int answer = ShowMessageBox(g_hudWidth / 3 + 56, g_hudHeight / 24 + 35, "", 0,
                                            MESSAGE_BOX_NO_TIMEOUT, DrawShipwrightScene, NULL, -1, false, false);
                {
                    FxWidgetPtr spRoot = m_widgets->m_root;
                    spRoot->SetAppCulled(false);
                }
                if (answer != SHIPWRIGHT_SELL_YES) {
                    break;
                }
            }
            RemoveShipFromFleet(s_shipwrightShip);
            g_player.stock[GT_Gold] += salePrice;
            if (mustDumpCargo) {
                DumpExtraCargo();
            }
            // The fleet moves up a slot: the ship buttons are made again, the models move with their ships.
            for (int i = 0; i < FLEET_SIZE; ++i) {
                FxWidgetPtr& button = m_buttons[SHIPWRIGHT_BUTTON_SHIP + i];
                if (button != NULL) {
                    button->Detach();
                    button = NULL;
                }
            }
            for (int i = s_shipwrightShip; i < FLEET_SIZE - 1; ++i) {
                s_shipwrightFleetModels[i] = s_shipwrightFleetModels[i + 1];
            }
            s_shipwrightFleetModels[g_player.nShips] = NULL;
            UpdateButtons();
            int ship = s_shipwrightShip;
            s_shipwrightShip = s_shipwrightNoShip;
            if (ship > g_player.nShips - 1) {
                ship = g_player.nShips - 1;
            }
            SelectShip(ship);
            m_selected = SA_None;
            StartShipwrightPlayerAnimation(SPA_Sell);
            break;
        }
        case INPUT_KEY_REGION + SA_Upgrade:
            g_player.stock[GT_Gold] -= upgradeCost;
            g_ships[s_shipwrightShip].upgrades |= 1 << m_upgrade;
            PlayMenuSound(MNS_ButtonClick);
            m_selected = SA_None;
            if ((1 << m_upgrade) == SU_CopperPlating) {
                s_shipwrightFleetModels[s_shipwrightShip]->SetCopperPlating(1);
                m_spShipModel = NULL;
            }
            StartShipwrightPlayerAnimation(SPA_Upgrade);
            break;
        }
    }
}

void Shipwright::MoveSelectionDown(bool canRepair, bool canSell, bool canUpgrade)
{
    switch (m_selected) {
    case SA_Repair:
        if (canSell) {
            Select(SA_Sell);
        } else if (canUpgrade) {
            Select(SA_Upgrade);
        }
        break;
    case SA_Sell:
        if (canUpgrade) {
            Select(SA_Upgrade);
        } else if (canRepair) {
            Select(SA_Repair);
        }
        break;
    case SA_Upgrade:
        if (canRepair) {
            Select(SA_Repair);
        } else if (canSell) {
            Select(SA_Sell);
        }
        break;
    default:
        if (canRepair) {
            Select(SA_Repair);
        } else if (canUpgrade) {
            Select(SA_Upgrade);
        } else if (canSell) {
            Select(SA_Sell);
        }
        break;
    }
}

void Shipwright::MoveSelectionUp(bool canRepair, bool canSell, bool canUpgrade)
{
    switch (m_selected) {
    case SA_Repair:
        if (canUpgrade) {
            Select(SA_Upgrade);
        } else if (canSell) {
            Select(SA_Sell);
        }
        break;
    case SA_Sell:
        if (canRepair) {
            Select(SA_Repair);
        } else if (canUpgrade) {
            Select(SA_Upgrade);
        }
        break;
    case SA_Upgrade:
        if (canSell) {
            Select(SA_Sell);
        } else if (canRepair) {
            Select(SA_Repair);
        }
        break;
    default:
        if (canUpgrade) {
            Select(SA_Upgrade);
        } else if (canSell) {
            Select(SA_Sell);
        } else if (canRepair) {
            Select(SA_Repair);
        }
        break;
    }
}

void Shipwright::Select(int action)
{
    int previous = m_selected;
    if (previous != action) {
        if (action != SA_None) {
            PlayMenuSound(MNS_MouseOver);
        }
        switch (action) {
        case SA_Repair:
            m_buttons[SA_Repair]->m_animation->Play(FXB_Highlight, 1.0f, 0, 0.0f, 1.0f);
            break;
        case SA_Sell:
            m_buttons[SA_Sell]->m_animation->Play(FXB_Highlight, 1.0f, 0, 0.0f, 1.0f);
            break;
        case SA_Upgrade:
            m_buttons[SA_Upgrade]->m_animation->Play(FXB_Highlight, 1.0f, 0, 0.0f, 1.0f);
            break;
        }
        switch (previous) {
        case SA_Repair:
            m_buttons[SA_Repair]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
            break;
        case SA_Sell:
            m_buttons[SA_Sell]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
            break;
        case SA_Upgrade:
            m_buttons[SA_Upgrade]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
            break;
        }
    }
    m_selected = action;
}

void Shipwright::SelectShip(int shipIndex)
{
    if (shipIndex < g_player.nShips && g_ships[shipIndex].type != ST_None && shipIndex != s_shipwrightShip) {
        // The ship shown before: its button back to normal; the new one's plays its selected sequence after.
#ifdef PIRATES_BUGFIX
        // The test read the action buttons' slots (m_buttons[ship]) for the ship button it then uses.
        if (s_shipwrightShip != s_shipwrightNoShip && m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip] != NULL) {
#else
        if (s_shipwrightShip != s_shipwrightNoShip && m_buttons[s_shipwrightShip] != NULL) {
#endif
            m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->ClearQueue(0);
            m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->StopAll();
            m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        }
        s_shipwrightShip = shipIndex;
        m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->ClearQueue(0);
        m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->StopAll();
        m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        m_buttons[SHIPWRIGHT_BUTTON_SHIP + s_shipwrightShip]->m_animation->Queue(FXB_Down, 1.0f, 0, 0.0f, 1.0f);
        PlayMenuSound(MNS_ButtonClick);
        m_spShipModel = NULL;
    } else {
        PlayMenuSound(MNS_Back);
    }
}

void Shipwright::UpdateButtons()
{
    // The exit button's place is what the button before it left in these (GetShipwrightButtonPlace).
    int x;
    int y;
    int scale;
    for (int button = 0; button < SHIPWRIGHT_BUTTON_COUNT; ++button) {
        bool changed = IsShipwrightShipButton(button) && g_ships[button - SHIPWRIGHT_BUTTON_SHIP].type != ST_None &&
                       m_buttons[button] != NULL &&
                       strcmp(GetShipwrightButtonName(button).m_chars, m_buttons[button]->GetName()) != 0;
        if (m_buttons[button] == NULL || changed) {
            String model = GetShipwrightButtonModel(button, m_upgrade);
            String name = GetShipwrightButtonName(button);
            if (m_buttons[button] != NULL) {
#ifdef PIRATES_BUGFIX
                // The button was deleted under its references (the manager's root still had it as a child).
                m_buttons[button]->Detach();
#else
                delete m_buttons[button];
#endif
                m_buttons[button] = NULL;
            }
            GetShipwrightButtonPlace(button, &x, &y, &scale);
            m_buttons[button] = new FxButton(name.m_chars, model.m_chars, (float)x, (float)y, -10.0f, scale * 0.01f,
                                             NULL);
            FxWidget* widget = m_buttons[button];
            FxWidgetManager* widgets = m_widgets;
            widgets->AddWidget(widget);
            widgets->m_root->AttachChild(widget, true);
            widget->UpdateProperties();
            widget->Update(0.0f, true);
            m_buttons[button]->m_animation->Play(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
        }
    }
}

int GetShipRepairCost(int cityIndex, int shipIndex)
{
    const Ship& s = g_ships[shipIndex];
    int upgrades = CountShipUpgrades(s.upgrades);
    int priceLevel = GetShipwrightPriceLevel(cityIndex) * 2;
    int nation = g_cityStats[cityIndex].nation;
    if (g_player.promotions[nation] >= R_Admiral) {
        upgrades /= 2;
    }
    if (g_player.promotions[nation] >= R_Duke) {
        upgrades = 0;
    }
    int size = g_shipTypes[s.type].size;
    int maxCost = size * priceLevel * 3 / 2 * (upgrades + 4) / 4;
    int cost = (s.sailDamage + s.hullDamage) * (upgrades + 4) * size * priceLevel / 4 /
               (g_cityStats[cityIndex].type == CT_Settlement ? s_shipwrightSettlementRepairDivisor
                                                             : s_shipwrightRepairDivisor);
    unsigned char rank = (unsigned char)g_player.promotions[nation];
    if (rank >= R_Major) {
        cost -= cost / 2;
    }
    if (cost > maxCost) {
        cost = maxCost;
    }
    if (rank >= R_Count) {
        return 0;
    }
    return cost;
}

int GetShipSalePrice(int cityIndex, int shipIndex)
{
    const Ship& s = g_ships[shipIndex];
    int upgrades = CountShipUpgrades(s.upgrades);
    int repairCost = GetShipRepairCost(cityIndex, shipIndex);
    int price = GetShipwrightPriceLevel(cityIndex) * g_shipTypes[s.type].size * 6 / 2 * (upgrades + 4) / 4 -
                repairCost;
    if (price < s_shipwrightMinSalePrice) {
        price = s_shipwrightMinSalePrice;
    }
    return price;
}

int GetShipUpgradeCost(int cityIndex, int shipIndex)
{
    int cost = (g_shipTypes[g_ships[shipIndex].type].size + 1) * GetShipwrightPriceLevel(cityIndex) * 4;
    short rank = g_player.promotions[g_cityStats[cityIndex].nation];
    if (rank >= R_Admiral) {
        cost -= cost / 2;
    }
    if (rank >= R_Duke) {
        return 0;
    }
    return cost;
}

String GetShipwrightButtonModel(int button, int upgrade)
{
    if (IsShipwrightShipButton(button)) {
#ifdef PIRATES_DC
        // The Carrack has the treasure galleon's button (2004: helper C8).
        return GetShipButtonModel(DcSharedShipKind(g_ships[button - SHIPWRIGHT_BUTTON_SHIP].type));
#else
        return GetShipButtonModel(g_ships[button - SHIPWRIGHT_BUTTON_SHIP].type % SHIP_KINDS);
#endif
    }
    switch (button) {
    case SA_Repair:
        return "button_repair.kfm";
    case SA_Sell:
        return "button_sell.kfm";
    case SA_Upgrade:
        return GetUpgradeButtonModel(upgrade);
    default:
        return "button_continueExit.kfm";
    }
}

String GetShipwrightButtonName(int button)
{
    if (IsShipwrightShipButton(button)) {
        int slot = button - SHIPWRIGHT_BUTTON_SHIP;
        return GetShipButtonName(g_ships[slot].type, slot);
    }
    switch (button) {
    case SA_Repair:
        return "buttonRepair";
    case SA_Sell:
        return "buttonSell";
    case SA_Upgrade:
        return "buttonUpgrade";
    default:
        return "buttonExit";
    }
}

String GetShipButtonName(int type, int slot)
{
    String name;
    String hull;
    switch (type) {
    case ST_WarCanoe:
        hull = "buttonPinnace";
        break;
    case ST_Sloop:
        hull = "buttonSloop";
        break;
    case ST_Brigantine:
        hull = "buttonBrigantine";
        break;
    case ST_CoastalBarque:
        hull = "buttonBarque";
        break;
    case ST_Fluyt:
        hull = "buttonFluyt";
        break;
    case ST_Merchantman:
        hull = "buttonMerchantman";
        break;
    case ST_Frigate:
        hull = "buttonFrigate";
        break;
    case ST_FastGalleon:
        hull = "buttonFastgalleon";
        break;
    default:
        hull = "buttonTreasureGalleon";
        break;
    }
    name.Format("%s:%d", hull.m_chars, slot);
    return name;
}

String GetShipButtonModel(int kind)
{
    switch (kind) {
    case ST_WarCanoe:
        return "button_tartane.kfm";
    case ST_Sloop:
        return "button_sloop.kfm";
    case ST_Brigantine:
        return "button_brigantine.kfm";
    case ST_CoastalBarque:
        return "buttons_barque.kfm";
    case ST_Fluyt:
        return "button_fluyt.kfm";
    case ST_Merchantman:
        return "button_merchantman.kfm";
    case ST_Frigate:
        return "button_frigate.kfm";
    case ST_FastGalleon:
        return "button_fastgalleon.kfm";
    default:
        return "button_treasuregalleon.kfm";
    }
}

void GetShipwrightButtonPlace(int button, int* x, int* y, int* scale)
{
    if (IsShipwrightShipButton(button)) {
        *x = ShipwrightLeft() - 70 + button * 42;
        *y = ShipwrightBottom();
        *scale = 100;
    } else {
        switch (button) {
        case SA_Repair:
            *x = ShipwrightLeft() + 48;
            *y = ShipwrightTop() + 98;
            *scale = 80;
            break;
        case SA_Sell:
            *x = ShipwrightLeft() + 48;
            *y = ShipwrightTop() + 148;
            *scale = 80;
            break;
        case SA_Upgrade:
            *x = ShipwrightLeft() + 48;
            *y = ShipwrightTop() + 198;
            *scale = 80;
            break;
        }
    }
    // From the 640 x 480 the panel is laid out in to the widgets' 1024 x 768.
    *x = (int)(*x * 1.6f);
    *y = (int)(*y * 1.6f);
}

void DrawShipwrightScene()
{
    if (s_shipwrightPlayerAnimation != SPA_Idle &&
        s_shipwrightModels[SWM_Player]->GetAnimationDurationMs(s_shipwrightPlayerAnimation) <=
            g_currentScaledInputLogTimeMs - s_shipwrightPlayerAnimationStart) {
        s_shipwrightPlayerAnimation = SPA_Idle;
        s_shipwrightPlayerAnimationStart = g_currentScaledInputLogTimeMs;
    }
    // The slot the fleet has scrolled nearest to: the player, the shipwright and the pouch stand at its dock once
    // the fleet has (almost) stopped.
    int dockSlot = (s_shipwrightScroll + s_shipwrightSlotWidth / 2) / s_shipwrightSlotWidth;
#ifdef PIRATES_MODERN
    // The scroll's turn rate a frame of SHIPWRIGHT_FRAME_MS, over this frame's share of one, in full; the ints keep
    // the original's meaning (the rate a frame, for the settled test).
    double ticks = FrameTicks(SHIPWRIGHT_FRAME_MS);
    s_shipwrightScrollRateFull = StepTurnRateFrame(s_shipwrightScrollFull, s_shipwrightShip * s_shipwrightSlotWidth,
                                                   s_shipwrightScrollRateFull, 10.0, 250.0, 0.0, ticks);
    double scrollTarget = s_shipwrightShip * s_shipwrightSlotWidth;
    double scrollNext = s_shipwrightScrollFull + s_shipwrightScrollRateFull * ticks;
    if ((s_shipwrightScrollRateFull > 0.0 && scrollNext > scrollTarget) ||
        (s_shipwrightScrollRateFull < 0.0 && scrollNext < scrollTarget)) {
        scrollNext = scrollTarget;
        s_shipwrightScrollRateFull = 0.0;
    }
    s_shipwrightScrollFull = scrollNext;
    s_shipwrightScrollRate = (int)s_shipwrightScrollRateFull;
    s_shipwrightScroll = (int)floor(s_shipwrightScrollFull + 0.5);
#else
    s_shipwrightScrollRate = StepTurnRate(s_shipwrightScroll, s_shipwrightShip * s_shipwrightSlotWidth,
                                          s_shipwrightScrollRate, 10, 250, 0);
    s_shipwrightScroll += s_shipwrightScrollRate;
#endif
    s_shipwrightModels[SWM_Scene]->Draw(-100, 1000, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 50, -1, 0);
    if (s_shipwrightScrollRate >= -s_shipwrightSettledScrollRate &&
        s_shipwrightScrollRate <= s_shipwrightSettledScrollRate) {
        int x = dockSlot * s_shipwrightSlotWidth - 125;
        DrawModelAt(s_shipwrightModels[SWM_Player], x, 1000, 0, 0, 0, 0, s_shipwrightPlayerAnimation,
                     g_currentScaledInputLogTimeMs - s_shipwrightPlayerAnimationStart, 50);
        DrawModelAt(s_shipwrightModels[SWM_Shipwright], x, 1000, 0, 0, 0, 0, s_shipwrightPlayerAnimation,
                     g_currentScaledInputLogTimeMs - s_shipwrightPlayerAnimationStart, 50);
        DrawModelAt(s_shipwrightModels[SWM_Pouch], x, 1000, 0, 0, 0, 0, s_shipwrightPlayerAnimation,
                     g_currentScaledInputLogTimeMs - s_shipwrightPlayerAnimationStart, 50);
    }
    // The fleet near the dock, rolling.
    for (int i = 0; i < FLEET_SIZE; ++i) {
        int x = i * s_shipwrightSlotWidth;
        if (s_shipwrightScroll - x >= -3201 && s_shipwrightScroll - x <= 801 && s_shipwrightFleetModels[i] != NULL) {
#ifdef PIRATES_MODERN
            // The phase on the clock's 16 ms with their fraction (in whole 16 ms it held still for frames above
            // 62.5 a second), wrapped as the original's unsigned product.
            int roll = SafeGetAxisAlignedDistance(
                (int)(unsigned int)(long long)((g_currentScaledInputLogTimeSecs * (1000.0 / 16) + i * 100) * 0xb60b60),
                0x2222222);
#else
            int roll = SafeGetAxisAlignedDistance((((unsigned int)g_currentScaledInputLogTimeMs >> 4) + i * 100) *
                                                      0xb60b60,
                                                  0x2222222);
#endif
            int size = g_shipTypes[g_ships[i].type].size;
            if (size < 5) {
                size = 5;
            }
            SceneModel* drawn = s_shipwrightFleetModels[i]->Draw(
                x + (g_shipTypes[g_ships[i].type].size - 8) * 3, size * 180 + 500, 0,
                MakeEulerRotation(0.0f, HeadingToRadians(roll / 6), HeadingToRadians(roll)),
#ifdef PIRATES_DC
                (DcShipTier(g_ships[i].type) + 4) * 20, -1, 0);  // Carrack tier 1
#else
                (g_ships[i].type / SHIP_KINDS + 4) * 20, -1, 0);
#endif
#ifdef PIRATES_MODERN
            // The flags at exact times: whole ms stepped them above 1000 frames a second.
            drawn->SetAnimationTime(s_shipwrightMainFlagAnimation, g_currentScaledInputLogTimeMs / 2);
            drawn->SetAnimationTime(s_shipwrightAftFlagAnimation, g_currentScaledInputLogTimeMs / 3);
#else
            drawn->SetAnimationTime(s_shipwrightMainFlagAnimation, (unsigned int)g_currentScaledInputLogTimeMs >> 1);
            drawn->SetAnimationTime(s_shipwrightAftFlagAnimation, (unsigned int)g_currentScaledInputLogTimeMs / 3);
#endif
        }
    }
    int distance = SafeGetAxisAlignedDistance(0x3e38e38f, 700);
    PlaceCamera(s_shipwrightScroll - 200 - SafeGetAxisAlignedDistance(0x15555555, distance),
                 550 - SafeGetAxisAlignedDistance(0x55555555, distance),
                 SafeGetAxisAlignedDistance(0x1c71c70, -700) + 140, 0x15555555, (int)0xfe38e38f, 0, 0x2aaaaaaa);
}

String GetUpgradeButtonModel(int upgrade)
{
    switch (1 << upgrade) {
    case SU_CopperPlating:
        return "button_copperPlating.kfm";
    case SU_CottonSails:
        return "button_cottonSails.kfm";
    case SU_TripleHammocks:
        return "button_tripleHammocks.kfm";
    case SU_IronScantlings:
        return "button_ironScantlings.kfm";
    case SU_ChainShot:
        return "button_chainShot.kfm";
    case SU_GrapeShot:
        return "button_grapeShot.kfm";
    case SU_FinePowder:
        return "button_fineGrainPowder.kfm";
#ifdef PIRATES_DC
    case 1 << DC_UPGRADE_BOARDING_PLATFORM:
        return "button_boardingplatform.kfm";  // Pak9 (the original fell back to the bronze cannon's)
#endif
    default:
        return "button_bronzeCannon.kfm";
    }
}
