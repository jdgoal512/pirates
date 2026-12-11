#include "town/TradeScreen.h"

#include <NiD3DShaderFactory.h>

#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "battle/ShipBattleCore.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "input/Input.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#endif
#include "render/FAnimation.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Wake.h"
#include "sailing/MapShips.h"
#include "scene/PlunderScene.h"
#include "town/TownScene.h"
#include "ui/FFont.h"
#include "ui/FxCheckBox.h"
#include "ui/FxText.h"
#include "ui/FxWidgets.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

static const char* s_tradeFontFiles[TRADE_FONT_COUNT] = {"capt kidd 30pt.fnt", "capt kidd 48pt.fnt", "piratesHand.fnt"};

// The widgets' names (registered with the screen's manager, never looked up). The comma missing after the sell
// cannon button's name joins it to the first icon's: from slot 12 on every name is the next slot's.
static const char* s_tradeButtonNames[TRADE_BUTTON_COUNT] = {
    "TRADE_BUTTON_TO_PLAYER_FOOD",
    "TRADE_BUTTON_TO_PLAYER_LUX",
    "TRADE_BUTTON_TO_PLAYER_GOODS",
    "TRADE_BUTTON_TO_PLAYER_SPICE",
    "TRADE_BUTTON_TO_PLAYER_STUFF",
    "TRADE_BUTTON_TO_PLAYER_CANNON",
    "TRADE_BUTTON_TO_TRADER_FOOD",
    "TRADE_BUTTON_TO_TRADER_LUX",
    "TRADE_BUTTON_TO_TRADER_GOODS",
    "TRADE_BUTTON_TO_TRADER_SPICE",
    "TRADE_BUTTON_TO_TRADER_STUFF",
    "TRADE_BUTTON_TO_TRADER_CANNON"
    "TRADE_ICON_FOOD",
    "TRADE_ICON_LUX",
    "TRADE_ICON_GOODS",
    "TRADE_ICON_SPICE",
    "TRADE_ICON_STUFF",
    "TRADE_ICON_CANNON",
    "TRADE_BUTTON_SELLALL",
    "TRADE_BUTTON_TAKEALL",
    "TRADE_BUTTON_KEEPSHIP",
    "TRADE_BUTTON_ABANDONSHIP",
    "TRADE_BUTTON_EXIT",
};

static const char* s_tradeButtonModels[TRADE_BUTTON_COUNT] = {
    "button_leftArrow.kfm",  "button_leftArrow.kfm",  "button_leftArrow.kfm",  "button_leftArrow.kfm",
    "button_leftArrow.kfm",  "button_leftArrow.kfm",  "button_rightArrow.kfm", "button_rightArrow.kfm",
    "button_rightArrow.kfm", "button_rightArrow.kfm", "button_rightArrow.kfm", "button_rightArrow.kfm",
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    "CheckBox16_16.kfm",     "CheckBox16_16.kfm",     NULL,
};

// The shader constant f4Depths while the screen is open, and the world's, set back when it closes.
static float s_tradeDepths[4] = {-100000.0f, 1000.0f, -10000.0f, 1000.0f};
static float s_tradeWorldDepths[4] = {0.0f, 0.02f, 5.0f, 0.04f};

// A buy or sell button repeats every m_repeatDelay ms while held, 30 ms faster each time down to this.
static const int s_tradeMinRepeatDelay = 50;
static const int s_tradeRepeatDelay = 400;
static const int s_tradeRepeatSpeedUp = 30;
// A key held down gives its sounds at most this often.
static const int s_tradeKeyFeedbackMs = 50;

#ifdef PIRATES_DC
static const int s_tradeUpgradeCount = 9;  // Director's Cut: with the Boarding Platform (bit 8)
#else
static const int s_tradeUpgradeCount = 8;  // the bits of eShipUpgrades
#endif
// The loot's gold is counted onto the pile this many coins a frame.
static const int s_tradeCoinsPerFrame = 10;
#ifdef PIRATES_MODERN
// The original's loop drew as fast as the present let it (no wait; in full screen the display's refresh, mostly
// 60 Hz) and counted a step a frame: the count runs on the frame's time in frames of that length, the coins' fraction
// carried.
static const double TRADE_FRAME_MS = 1000.0 / 60.0;
static double s_tradeCoinCarry;
#endif
// The plunder scene's shades are drawn this many HUD models back, behind the table.
static const int s_tradeShadeDepth = 30000;
// textHighlightBar1024.dds.
static const int s_tradeBarTextureWidth = 1024;
static const int s_tradeBarTextureHeight = 32;

static const unsigned int s_tradeWhite = 0xffffffff;        // the text, and the bars untinted
static const unsigned int s_tradeBlack = 0xff000000;
static const unsigned int s_tradeShade = 0x80000000;        // the plunder scene's right half, behind the prize
static const unsigned int s_tradeWarningColour = 0xffc00000; // the plundered gold, the prize's damage, fleet speed
static const unsigned int s_tradeOverColour = 0xffff4040;    // a hold over its capacity

bool TradeScreenListener::OnEvent(FxWidget* widget, int event, int arg1, int arg2)
{
    TradeScreen* screen = m_screen;
    int button = TRADE_BUTTON_NONE;
    for (int i = 0; i < TRADE_BUTTON_COUNT; ++i) {
        if (widget == screen->m_buttons[i] && widget != NULL) {
            button = i;
            break;
        }
    }
    if (button == TRADE_BUTTON_NONE) {
        return true;
    }
    switch (event) {
    case FXE_Click:
        m_activeButton = button;
        if (m_activeButton == TRADE_BUTTON_KEEP) {
            screen->SetKeepPrize(true, false);
        }
        if (m_activeButton == TRADE_BUTTON_SINK) {
            screen->SetKeepPrize(false, false);
        }
        break;
    case FXE_Press:
        if (m_activeButton != TRADE_BUTTON_KEEP && m_activeButton != TRADE_BUTTON_SINK) {
            widget->m_animation->Play(FXB_Down, 1.0f, 0, 0, 1.0f);
            return true;
        }
        break;
    case FXE_Release:
        if (m_activeButton != TRADE_BUTTON_KEEP && m_activeButton != TRADE_BUTTON_SINK) {
            widget->m_animation->Play(FXB_Normal, 1.0f, 0, 0, 1.0f);
            return true;
        }
        break;
    case FXE_Enter:
        m_activeButton = button;
        if (button != TRADE_BUTTON_KEEP && button != TRADE_BUTTON_SINK) {
            screen->m_row = GetTradeButtonGood(button);
            widget->m_animation->Play(FXB_Highlight, 1.0f, 0, 0, 1.0f);
            return true;
        }
        break;
    case FXE_Leave:
        if (m_activeButton != TRADE_BUTTON_KEEP && m_activeButton != TRADE_BUTTON_SINK) {
            if (m_activeButton == button) {
                m_activeButton = TRADE_BUTTON_NONE;
            }
            widget->m_animation->Play(FXB_Normal, 1.0f, 0, 0, 1.0f);
            return true;
        }
        if (m_activeButton == button) {
            m_activeButton = TRADE_BUTTON_NONE;
        }
        break;
    }
    return true;
}

TradeScreen::TradeScreen(bool prizeOffered, int cityIndex, int mode, int* stock, int* prices, int prizeShip)
{
    m_merchantAnimation = LEADER_REQUEST_IDLE;
    m_cityIndex = cityIndex;
    if (!prizeOffered) {
        m_prizeShip = TRADE_NO_PRIZE;
    } else {
        m_prizeShip = prizeShip;
    }
    m_mode = mode;
    m_prizeOffered = prizeOffered;
    m_row = TR_None;
    m_lastRepeatTime = -1;
    m_done = false;
    m_repeatDelay = s_tradeRepeatDelay;
    m_keepPrize = true;
    memcpy(m_stock, stock, sizeof(m_stock));
    memcpy(m_prices, prices, sizeof(m_prices));
    m_takeAllWidth = 0;
    g_leaderScenePlayingAnim = LEADER_ANIM_NONE;
    g_leaderSceneQueuedAnim = LEADER_ANIM_NONE;
    g_leaderScenePrevAnim = LEADER_ANIM_NONE;
    m_shownGold = 0;
    m_bCoinsDone = false;
#ifdef PIRATES_MODERN
    s_tradeCoinCarry = 0.0;
#endif
    // Loot: its gold is the player's at once (the screen still counts it up from m_stock).
    if (m_prices[GT_Gold] == 0) {
        g_player.stock[GT_Gold] += stock[GT_Gold];
        g_topPirates[0].goldPlundered += stock[GT_Gold];
        stock[GT_Gold] = 0;
    }
    FlushInput();
    Open();
    Run();
    memcpy(stock, m_stock, sizeof(m_stock));
    memcpy(prices, m_prices, sizeof(m_prices));
}

TradeScreen::~TradeScreen()
{
    Close();
}

void TradeScreen::Open()
{
    m_prizeModel = NULL;
    ForgetSound2D(&g_tradeCoinSound);
    LoadFonts();
    switch (m_mode) {
    case TM_Merchant:
        BeginLeaderScene(m_cityIndex, true);
        break;
    case TM_Overboard:
        BeginPlunderScene(PS_SHIP, 0, true);
        break;
    case TM_RampartsLoot:
        BeginPlunderScene(PS_RAMPARTS, 0, true);
        break;
    default:
        if (m_prizeShip != TRADE_NO_PRIZE && IsRichPrize(m_prizeShip)) {
            BeginPlunderScene(PlunderSceneLight() + PS_TREASURE_FLEET, 0, false);
        } else {
            BeginPlunderScene(PlunderSceneLight(), 0, false);
        }
        break;
    }
    m_widgets = new FxWidgetManager;
    m_listener = new TradeScreenListener(this);
    {
        FxWidgetPtr spRoot = m_widgets->m_root;
        spRoot->m_pListener = m_listener;
    }
    g_pInterface = new FInterface;
    g_pInterface->m_widgets = m_widgets;
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(s_tradeDepths), s_tradeDepths);
    for (int i = 0; i < TRADE_BUTTON_COUNT; ++i) {
        if (i >= TRADE_BUTTON_BUY && i <= TRADE_BUTTON_BUY_LAST) {
            int top = (i - TRADE_BUTTON_BUY + GT_Food) * g_hudHeight / 14 - g_hudHeight / 56 + g_hudHeight / 8;
            m_buttons[i] = CreateTradeButton(s_tradeButtonNames[i], s_tradeButtonModels[i],
                                             g_hudWidth * 4 / 13 - g_hudHeight / 8,
                                             g_hudHeight / 32 + top, -10);
        } else if (i >= TRADE_BUTTON_SELL && i <= TRADE_BUTTON_SELL_LAST) {
            int top = (i - TRADE_BUTTON_SELL + GT_Food) * g_hudHeight / 14 - g_hudHeight / 56 + g_hudHeight / 8;
            m_buttons[i] = CreateTradeButton(s_tradeButtonNames[i], s_tradeButtonModels[i],
                                             g_hudWidth * 4 / 13 + g_hudHeight / 8 + 32,
                                             g_hudHeight / 32 + top, -10);
        } else if ((i == TRADE_BUTTON_KEEP || i == TRADE_BUTTON_SINK) && m_prizeShip != TRADE_NO_PRIZE &&
                   m_prizeOffered) {
            FxCheckBox* box = CreateTradeCheckBox(
                s_tradeButtonNames[i], s_tradeButtonModels[i], g_hudWidth / 4 + 10,
                (i - TRADE_BUTTON_KEEP) * g_hudHeight / 14 * 2 / 3 - g_hudHeight * 5 / 32 + g_hudHeight,
                -10);
            box->m_sequence[0] = 0;
            box->m_sequence[1] = 1;
            m_buttons[i] = box;
            m_buttons[i]->SetScale(1.2f);
            FxWidget* widget = m_buttons[i];
            m_widgets->AddWidget(widget);
            m_widgets->m_root->AttachChild(widget, true);
            widget->UpdateProperties();
            widget->Update(0.0f, true);
            continue;
        } else {
            m_buttons[i] = NULL;
            continue;
        }
        FxWidget* widget = m_buttons[i];
        m_widgets->AddWidget(widget);
        m_widgets->m_root->AttachChild(widget, true);
        widget->UpdateProperties();
        widget->Update(0.0f, true);
        m_buttons[i]->m_animation->Play(FXB_Normal, 1.0f, 0, 0, 1.0f);
    }
    if (m_prizeShip != TRADE_NO_PRIZE && g_ships[m_prizeShip].type != ST_None && m_prizeOffered) {
        SetKeepPrize(m_keepPrize, true);
    }
}

void TradeScreen::Close()
{
    // A village's or a mission's trader: the table is drawn once more over its scene.
    if (g_bLeaderSceneIsVillage || g_bLeaderSceneIsMission) {
        PushWorldLightsOff();
        g_bUpdateEffects = 1;
        Draw();
        RestoreWorldLights();
        g_clickRegionCount = 0;
    }
    if (m_prizeShip != TRADE_NO_PRIZE && !m_keepPrize && m_prizeOffered) {
        RemoveShipFromFleet(m_prizeShip);
    }
    if (m_mode != TM_Merchant) {
        EndPlunderScene();
    } else {
        EndLeaderScene();
    }
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(s_tradeWorldDepths), s_tradeWorldDepths);
    for (int i = 0; i < TRADE_BUTTON_COUNT; ++i) {
        m_buttons[i] = NULL;
    }
    if (m_prizeModel != NULL) {
        g_pSceneLight->DetachAffectedNode(m_prizeModel->GetRoot());
        g_pAmbientLight->DetachAffectedNode(m_prizeModel->GetRoot());
    }
    if (m_prizeModel != NULL) {
        delete m_prizeModel;
        m_prizeModel = NULL;
    }
    if (m_widgets != NULL) {
        delete m_widgets;
        m_widgets = NULL;
    }
    if (m_listener != NULL) {
        delete m_listener;
        m_listener = NULL;
    }
    for (int i = 0; i < TRADE_FONT_COUNT; ++i) {
        if (m_fonts[i] != NULL) {
            delete m_fonts[i];
            m_fonts[i] = NULL;
        }
    }
    if (g_pInterface != NULL) {
        delete g_pInterface;
        g_pInterface = NULL;
    }
    QueueStopSound2D(&g_tradeCoinSound, S2D_Generic_CoinLoop, -1.0f);
}

FxButton* CreateTradeButton(const char* name, const char* model, int x, int y, int z)
{
    return new FxButton(name, model, (float)(x * 1024 / 640), (float)(y * 768 / 480), (float)z);
}

FxCheckBox* CreateTradeCheckBox(const char* name, const char* model, int x, int y, int z)
{
    return new FxCheckBox(name, model, (float)(x * 1024 / 640), (float)(y * 768 / 480), (float)z, 1.0f, NULL);
}

void TradeScreen::LoadFonts()
{
    for (int i = 0; i < TRADE_FONT_COUNT; ++i) {
        m_fonts[i] = new FFont;
        m_fonts[i]->Load(s_tradeFontFiles[i]);
        m_fonts[i]->CreateGeometryGroup();
    }
}

void TradeScreen::Run()
{
    int lastCursorX = -1;
    int lastCursorY = -1;
    m_prizeModel = NULL;
    FxTextPtr spTip = new FxText("", "MouseOver", static_cast<FFont*>(g_pDefaultFont)->m_path, 1, 0.0f, 0.0f,
                                 10.0f, 0.8f, true, NULL);
    spTip->SetColor(NiColorA(1.0f, 0.8f, 0.0f, 1.0f));
    m_widgets->AddWidget(spTip);
    m_widgets->m_root->AttachChild(spTip, true);
    spTip->UpdateProperties();
    spTip->Update(0.0f, true);
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
    if (m_prizeShip != TRADE_NO_PRIZE && m_prizeOffered) {
#ifdef PIRATES_DC
        m_prizeModel = g_shipTypeModels[DcShipKind(g_ships[m_prizeShip].type)].Clone(false);  // 2004: helper C9
#else
        m_prizeModel = g_shipTypeModels[g_ships[m_prizeShip].type % SHIP_KINDS].Clone(false);
#endif
        m_prizeModel->m_pParent = g_spInterfaceRoot;
        m_prizeModel->m_pLowDetail->m_pParent = g_spInterfaceRoot;
        m_prizeModel->SetLitNode(m_prizeModel->m_pRoot);
        m_prizeModel->SetHullShader(false);
        m_prizeModel->SetHullDamage(g_ships[m_prizeShip].hullDamage);
        m_prizeModel->SetSailDamage(g_ships[m_prizeShip].sailDamage);
        m_prizeModel->SetCopperPlating((unsigned char)(g_ships[m_prizeShip].upgrades & SU_CopperPlating));
        m_prizeModel->SetShipNation(g_nationCodes[g_ships[m_prizeShip].nation], FliesCaptainsFlag(m_prizeShip),
                     m_prizeShip < FLEET_SIZE);
        SetAlphaTestReference(m_prizeModel->GetRoot(), 0x80);
        g_pSceneLight->SetSwitch(true);
        g_pAmbientLight->SetSwitch(true);
        g_pSceneLight->AttachAffectedNode(m_prizeModel->GetRoot());
        g_pAmbientLight->AttachAffectedNode(m_prizeModel->GetRoot());
    }
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h, D37): what the highlighted row takes.
    PadLegendScope legend(NULL);
#endif
    while (!m_done) {
        g_hudModelCount += 52;
        if (g_bQuitting) {
            m_done = true;
        }
#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the highlight starts on the first good.
        if (m_row == TR_None && IsLastInputGamepad()) {
            m_row = GT_Food;
        }
        // Nor does it stay on Sell All / Take All once that has gone (it went, it emptied the hold).
        if (IsLastInputGamepad() && ((m_row == TR_SellAll && (m_mode != TM_Merchant || GetSellAllValue() <= 0)) ||
                                     (m_row == TR_TakeAll && !CanTakeAll()))) {
            m_row = GT_Food;
        }
#endif
        if (m_mode != TM_Merchant) {
            DrawPlunderScene();
        } else {
            if (g_leaderSceneFlash > 0.0f) {
                Draw();
            }
            UpdateLeaderScene(m_merchantAnimation);
            m_merchantAnimation = LEADER_REQUEST_IDLE;
        }
        Draw();

        // The row under the mouse, when it moved; an icon is its good's row.
        int cursorX = g_cursorX;
        int cursorY = g_cursorY;
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not choose the row (it took the
        // highlight at the first frame and after Sell All); a real mouse move makes the mouse the device again.
        if (UsePadPrompts()) {
            lastCursorX = cursorX;
            lastCursorY = cursorY;
        }
#endif
        int row = HitTestClickRegions(cursorX, cursorY);
        if (row >= TR_IconFirst && row <= TR_IconLast) {
            if (lastCursorX != cursorX || lastCursorY != cursorY) {
                row -= TR_IconFirst - GT_Food;
                goto newRow;
            }
        } else if (lastCursorX != cursorX || lastCursorY != cursorY) {
        newRow:
            if (m_row != row && row != TR_None) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                cursorX = g_cursorX;
            }
            cursorY = g_cursorY;
            m_row = row;
        }
        lastCursorY = cursorY;
        lastCursorX = cursorX;

        // The tooltip over the button under the mouse, or over "Sell All!".
        int active = m_listener->m_activeButton;
        bool showTip = false;
        if ((active >= TRADE_BUTTON_BUY && active <= TRADE_BUTTON_BUY_LAST) ||
            (active >= TRADE_BUTTON_SELL && active <= TRADE_BUTTON_SELL_LAST)) {
            if (active >= TRADE_BUTTON_BUY && active <= TRADE_BUTTON_BUY_LAST) {
                int good = active - TRADE_BUTTON_BUY + GT_Food;
                if (m_prices[good] > 0) {
                    g_textFormatter.SetText("Buy @ITEM for @NUM gold", good, m_prices[good]);
                } else {
                    g_textFormatter.SetText("Take @ITEM", good);
                }
                showTip = CanBuy(good);
            } else {
                int good = active - TRADE_BUTTON_SELL + GT_Food;
                if (m_prices[good] != 0) {
                    g_textFormatter.SetText("Sell @ITEM for @NUM gold", good, m_prices[good]);
                } else {
                    g_textFormatter.SetText("Drop @ITEM", good);
                }
                showTip = CanSell(good);
            }
        }
        int sellAllValue = GetSellAllValue();
        if (m_row == TR_SellAll) {
            showTip = HitTestClickRegions(g_cursorX, g_cursorY) == TR_SellAll;
            g_textFormatter.SetText("Sell all cargo for @NUM gold", sellAllValue);
        }
#ifdef PIRATES_MODERN
        // The tips sit at the mouse: not where the mouse rests while the pad is the device in use.
        if (UsePadPrompts()) {
            showTip = false;
        }
#endif
        if (showTip) {
            spTip->SetText(g_strBuffer);
            int tipX = m_row == TR_Exit ? g_cursorX - 16 : g_cursorX + 16;
            spTip->SetPosition(tipX * 1.6f, (g_cursorY - 16) * 1.6f, -11.0f);
            spTip->SetAppCulled(false);
        } else {
            spTip->SetAppCulled(true);
        }

        // A buy or sell button held down repeats.
#ifdef PIRATES_MODERN
        // Whole ms: the repeat's delay is 50 ms or more.
        int elapsed = (int)g_currentScaledInputLogTimeMs - m_lastRepeatTime;
#else
        int elapsed = g_currentScaledInputLogTimeMs - m_lastRepeatTime;
#endif
        if (g_clickButton == 1 || (g_mouseButtons > 0 && elapsed > m_repeatDelay)) {
            int delay = m_repeatDelay - s_tradeRepeatSpeedUp;
#ifdef PIRATES_MODERN
            m_lastRepeatTime = (int)g_currentScaledInputLogTimeMs;
#else
            m_lastRepeatTime = g_currentScaledInputLogTimeMs;
#endif
            if (delay < s_tradeMinRepeatDelay) {
                delay = s_tradeMinRepeatDelay;
            }
            m_repeatDelay = delay;
            int button = m_listener->m_activeButton;
            if (button >= TRADE_BUTTON_BUY && button <= TRADE_BUTTON_BUY_LAST) {
                Buy(true, button - TRADE_BUTTON_BUY + GT_Food);
            } else if (button >= TRADE_BUTTON_SELL && button <= TRADE_BUTTON_SELL_LAST) {
                Sell(true, button - TRADE_BUTTON_SELL + GT_Food);
            }
        } else if (g_mouseButtons == 0) {
            m_repeatDelay = s_tradeRepeatDelay;
        }

#ifdef PIRATES_MODERN
        bool canAll = m_mode == TM_Merchant ? sellAllValue > 0 : CanTakeAll();
        {
            bool merchant = m_mode == TM_Merchant;
            const char* back = merchant ? "<B> Back" : "<B> Done";
            const char* all = !canAll ? "" : merchant ? "<Y> Sell all   " : "<Y> Take all   ";
            char text[160];
            if (m_row >= GT_Food && m_row <= GT_Cannons) {
                sprintf(text, "%s   <LT> <RT> Whole row   %s%s",
                        merchant ? "<DPADLEFT> <DPADRIGHT> Buy / Sell" : "<DPADLEFT> <DPADRIGHT> Take / Drop", all,
                        back);
            } else {
                sprintf(text, "<A> Select   %s%s", all, back);
            }
            legend.Set(text);
        }
#endif
        RenderFrame(false, 0.0f, NULL);
        int key = GetInput("Menu");
        if (key == '\r' || key == INPUT_KEY_VIRTUAL + VK_CLEAR) {
            key = m_row + INPUT_KEY_REGION;
        }
#ifdef PIRATES_MODERN
        // The Xbox's trade keys: Y sells all or takes all (the row of that), the left trigger takes the whole row,
        // the right one sells or drops it; the keyboard's End and Page Down do the same.
        if (key == INPUT_KEY_GAMEPAD + GPAD_LEFT_TRIGGER) {
            key = INPUT_KEY_VIRTUAL + VK_END;
        } else if (key == INPUT_KEY_GAMEPAD + GPAD_RIGHT_TRIGGER) {
            key = INPUT_KEY_VIRTUAL + VK_NEXT;
        }
        if (key == INPUT_KEY_GAMEPAD + GPAD_Y) {
            if (canAll) {
                key = INPUT_KEY_REGION + (m_mode == TM_Merchant ? TR_SellAll : TR_TakeAll);
            } else {
                QueuePlayOrResume2D(&g_menuRefusedSound, S2D_Generic_IFError, -1, -1, -1, -1.0f, -1);
                key = 0;
            }
        } else if ((key == INPUT_KEY_VIRTUAL + VK_END || key == INPUT_KEY_VIRTUAL + VK_NEXT) && m_row >= GT_Food
                   && m_row <= GT_Cannons) {
            bool moved = false;
            if (key == INPUT_KEY_VIRTUAL + VK_END) {
                for (; CanBuy(m_row); moved = true) {
                    Buy(false, m_row);
                }
            } else {
                for (; CanSell(m_row); moved = true) {
                    Sell(false, m_row);
                }
            }
            if (moved) {
                PlayMenuSound(MNS_CoinClickMany);
            } else {
                QueuePlayOrResume2D(&g_menuRefusedSound, S2D_Generic_IFError, -1, -1, -1, -1.0f, -1);
            }
            key = 0;
        }
#endif
        switch (key) {
        case VK_ESCAPE:
        case ' ':
        case INPUT_KEY_REGION + TR_Exit:
            PlayMenuSound(MNS_Back);
            m_done = true;
            break;
        case INPUT_KEY_VIRTUAL + VK_LEFT:
            Buy(elapsed > s_tradeKeyFeedbackMs, m_row);
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            PreviousRow();
            break;
        case INPUT_KEY_VIRTUAL + VK_RIGHT:
            Sell(elapsed > s_tradeKeyFeedbackMs, m_row);
            break;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            NextRow();
            break;
        case INPUT_KEY_REGION + TR_SellAll:
        case INPUT_KEY_REGION + TR_TakeAll:
            lastCursorX = -1;
            PlayMenuSound(MNS_ButtonClick);
            if (m_mode == TM_Merchant) {
                for (int good = GT_Luxuries; good <= GT_Sugar; ++good) {
                    while (g_player.stock[good] > 0 && CanSell(good)) {
                        Sell(false, good);
                    }
                }
            } else {
                for (int good = GT_Food; good <= GT_Cannons; ++good) {
                    while (CanBuy(good)) {
                        Buy(false, good);
                    }
                }
            }
            break;
        case INPUT_KEY_REGION + TR_KeepPrize:
            SetKeepPrize(true, true);
            break;
        case INPUT_KEY_REGION + TR_SinkPrize:
            SetKeepPrize(false, true);
            break;
        }
    }
    spTip = NULL;
    RestoreWorldLights();
    g_clickRegionCount = 0;
}

void TradeScreen::Draw()
{
    g_clickRegionCount = 0;
    // The plunder scene darkened behind the table, the left half more.
    if (m_mode != TM_Merchant) {
        g_hudModelCount += s_tradeShadeDepth;
        g_bHudDepthReversed = true;
        DrawHudQuad(NULL, 0, 0, 0, 0, -(g_hudWidth / 4), -g_hudHeight / 3, g_hudWidth * 3 / 4,
                 g_hudHeight * 5 / 3, s_tradeBlack, 10);
        DrawHudQuad(NULL, 0, 0, 0, 0, g_hudWidth / 2, -g_hudHeight / 3, g_hudWidth / 2,
                 g_hudHeight * 5 / 3, s_tradeShade, 0xa0);
        g_hudModelCount -= s_tradeShadeDepth;
        g_bHudDepthReversed = false;
    }

    // The highlight bar under the row.
    int row = m_row;
    if (row >= GT_Food && row <= GT_Cannons) {
        int barWidth = s_tradeBarTextureWidth;
        int barHeight = s_tradeBarTextureHeight;
        int halfWidth = g_hudWidth / 2;
        int top = row * g_hudHeight / 14 - (m_mode != TM_Merchant ? 0 : 8) + g_hudHeight / 128 -
                  g_hudHeight / 56 + g_hudHeight / 8;
        int left = g_hudWidth * 4 / 13 - halfWidth / 2 + 16;
        NiTexture* bar = LoadInterfaceTexture("textHighlightBar1024.dds", 0, 0, &barWidth, &barHeight);
        DrawHudQuad(bar, 0, 0, barWidth, barHeight, left, top, halfWidth, g_hudHeight / 14, s_tradeWhite, 0);
    } else if (row == TR_SellAll || row == TR_TakeAll) {
        int barWidth = s_tradeBarTextureWidth;
        int barHeight = s_tradeBarTextureHeight;
#ifdef PIRATES_BUGFIX
        // Take All's bar took the width of "Keep her" (unset without a prize): Take All has its own.
        int labelWidth = row == TR_TakeAll ? m_takeAllWidth : m_labelWidths[TRADE_LABEL_SELL_ALL];
#else
        int labelWidth = m_labelWidths[row - TR_SellAll];
#endif
        int height = g_hudHeight / 14 * 2 / 3;
        int top = g_hudHeight * 7 / 14 + g_hudHeight / 14 / 3 - g_hudHeight / 56 - 2 +
                  g_hudHeight / 8;
        int left = g_hudWidth * 4 / 13 + g_hudWidth / 32 - labelWidth;
        NiTexture* bar = LoadInterfaceTexture("textHighlightBar1024.dds", 0, 0, &barWidth, &barHeight);
        DrawHudQuad(bar, 0, 0, barWidth, barHeight, left, top, labelWidth * 2, height, s_tradeWhite, 0);
    } else if (row == TR_KeepPrize) {
        DrawHudImage("textHighlightBar1024.dds", 0, 0, s_tradeBarTextureWidth, s_tradeBarTextureHeight,
                     g_hudWidth / 4 + 10, g_hudHeight - g_hudHeight * 5 / 32 + 1, m_labelWidths[TRADE_LABEL_KEEP],
                     g_hudHeight / 14 * 2 / 3 * 2 / 3, s_tradeWhite, 0);
    } else if (row == TR_SinkPrize) {
        int rowHeight = g_hudHeight / 14 * 2 / 3;
#ifdef PIRATES_BUGFIX
        // The bar took the width of "Keep her".
        int labelWidth = m_labelWidths[TRADE_LABEL_SINK];
#else
        int labelWidth = m_labelWidths[TRADE_LABEL_KEEP];
#endif
        DrawHudImage("textHighlightBar1024.dds", 0, 0, s_tradeBarTextureWidth, s_tradeBarTextureHeight,
                     g_hudWidth / 4 + 10, rowHeight - g_hudHeight * 5 / 32 + 1 + g_hudHeight, labelWidth,
                     rowHeight * 2 / 3, s_tradeWhite, 0);
    }

    if (CanTakeAll()) {
        g_textFormatter.SetText("Take All!");
        g_hudTextSize = 100;
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        int top = g_hudHeight * 7 / 14 - g_hudHeight / 56 + g_hudHeight / 8;
        int x = g_hudWidth * 4 / 13 + g_hudWidth / 32;
        int left = x - width / 2;
        AddClickRegion(TR_TakeAll, left, top, left + width, top + g_hudHeight / 14);
        DrawHudText(m_fonts[TRADE_FONT_TABLE], g_strBuffer, x, top, 100, s_tradeWhite, HUD_ALIGN_CENTRED, -1, 0);
        m_takeAllWidth = width;
    }
    int sellAllValue = GetSellAllValue();
    if (m_mode == TM_Merchant && sellAllValue > 0) {
        g_textFormatter.SetText("Sell All!", sellAllValue);
        g_hudTextSize = 100;
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        int top = g_hudHeight * 7 / 14 - g_hudHeight / 56 + g_hudHeight / 8;
        int x = g_hudWidth * 4 / 13 + g_hudWidth / 32;
        AddClickRegionSized(TR_SellAll, x - width / 2, top, width, g_hudHeight / 14);
        DrawHudText(m_fonts[TRADE_FONT_TABLE], g_strBuffer, x, top, g_hudTextSize, s_tradeWhite, HUD_ALIGN_CENTRED, -1,
                    0);
        m_labelWidths[TRADE_LABEL_SELL_ALL] = width;
    }

    // The headings: the player's name over his column, the trader's over the other.
    g_textFormatter.SetText("@PCNAME", g_playerName);
    g_hudTextSize = 100;
    TruncateTextToWidth(g_hudWidth * 4 / 11, m_fonts[TRADE_FONT_HEADING]);
    DrawHudText(m_fonts[TRADE_FONT_HEADING], g_strBuffer, g_hudWidth / 16, -g_hudHeight / 56, 100, s_tradeWhite,
                HUD_ALIGN_LEFT, -1, 0);
    g_textFormatter.SetText("@TRADER", m_mode);
    DrawHudText(m_fonts[TRADE_FONT_HEADING], g_strBuffer, g_hudWidth * 2 / 5 + 32, -g_hudHeight / 56, 100, s_tradeWhite,
                HUD_ALIGN_LEFT, -1, 0);

    {
        int sliderWidth = g_hudWidth * 4 / 7;
        int top = g_hudHeight / 14 - g_hudHeight / 56 - 12 + g_hudHeight / 8;
        int barWidth = 0x80;
        int barHeight = 0x10;
        NiTexture* bar = LoadInterfaceTexture("optionsSliderBar.dds", 0, 0, &barWidth, &barHeight);
        DrawHudQuad(bar, 0, 0, barWidth, barHeight, g_hudWidth * 4 / 13 - sliderWidth / 2 + 16, top, sliderWidth, 2,
                 s_tradeWhite, 0);
    }

    // The table: gold, then a row per good, the trader's amount right of the icon and the player's left of it.
    for (int good = GT_Gold; good < GOOD_TYPE_COUNT; ++good) {
        int amount;
        const char* format;
        if (good == GT_Gold) {
            if (m_mode == TM_Merchant) {
                DrawSceneModelScaled(&g_goodIcons[GT_Gold], g_hudWidth * 4 / 13,
                                     g_hudHeight / 8 - g_hudHeight / 56 - 8, 55.0f);
            }
            amount = m_stock[GT_Gold] - m_shownGold;
            format = "@NUM gold";
        } else {
            DrawSceneModelScaled(&g_goodIcons[good], g_hudWidth * 4 / 13,
                                 good * g_hudHeight / 14 - g_hudHeight / 56 + g_hudHeight / 8, 55.0f);
            int top = good * g_hudHeight / 14 - g_hudHeight / 56 + g_hudHeight / 8;
            int iconLeft = g_hudWidth * 4 / 13;
            AddClickRegion(good + TR_IconFirst - GT_Food, iconLeft, top, iconLeft + 32, top + 32);
            int halfWidth = g_hudWidth / 2;
            int left = iconLeft - halfWidth / 2;
            AddClickRegion(good, left, top, left + halfWidth, top + g_hudHeight / 14);
            if (good == GT_Cannons) {
                amount = m_stock[GT_Cannons];
                format = "@NUM guns";
            } else {
                amount = m_stock[good];
                format = "@NUM tons";
            }
        }
        g_textFormatter.SetText(format, amount);
        int eighth = g_hudHeight / 8;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 20 + 32 + g_hudWidth * 4 / 13 + eighth,
                    good * g_hudHeight / 14 + g_hudHeight / 128 - g_hudHeight / 56 + eighth, 100,
                    s_tradeWhite, HUD_ALIGN_LEFT, -1, 0);

        if (good == GT_Gold) {
            format = "@NUM gold";
            amount = g_player.stock[GT_Gold];
        } else if (good == GT_Cannons) {
            format = "@NUM guns";
            amount = g_player.stock[GT_Cannons];
        } else {
            format = "@NUM tons";
            amount = g_player.stock[good];
        }
        g_textFormatter.SetText(format, amount);
        g_hudTextSize = 100;
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        int column = g_hudWidth * 4 / 13;
        int gap = g_hudWidth / 20;
        int playerEighth = g_hudHeight / 8;
        int x;
        int align;
        int top = good * g_hudHeight / 14 + g_hudHeight / 128 - g_hudHeight / 56;
        if (column - width - playerEighth - gap < 5) {
            align = HUD_ALIGN_LEFT;
            x = 5;
        } else {
            align = HUD_ALIGN_RIGHT;
            x = column - playerEighth - gap;
        }
        DrawHudText(NULL, g_strBuffer, x, playerEighth + top, 100, s_tradeWhite, align, -1, 0);

        if (good == GT_Food) {
            // A ton feeds a crew of 20 (30 with a cooper) for a month, a third of a month per 10 tons... as written.
            int perMonth = (g_player.crew + 1) / (((g_player.specialists & SP_Cooper) | 8) >> 2);
            int months;
            if (perMonth == 0) {
                months = 12;
            } else {
                months = g_player.stock[GT_Food] * 10 / perMonth;
            }
            g_textFormatter.SetText("(@NUM months)", months);
            int foodEighth = g_hudHeight / 8;
            DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 - g_hudWidth / 20 - foodEighth,
                        g_hudHeight / 14 + 18 + g_hudHeight / 128 - g_hudHeight / 56 + foodEighth, 51,
                        s_tradeWhite, HUD_ALIGN_RIGHT, -1, 0);
        }
        if (m_mode == TM_Merchant && good != GT_Gold) {
            g_textFormatter.SetText("@NUM gold", m_prices[good]);
            DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + 16,
                        good * g_hudHeight / 14 + g_hudHeight / 128 - g_hudHeight / 56 +
                            g_hudHeight / 8,
                        100, s_tradeWhite, HUD_ALIGN_CENTRED, -1, 0);
        }
        g_textFormatter.SetText("@ITEM", good);
        if (good != GT_Gold) {
            DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + 16,
                        good * g_hudHeight / 14 - (m_mode != TM_Merchant ? 0 : 8) + g_hudHeight / 128 -
                            g_hudHeight / 56 + g_hudHeight / 8,
                        50, s_tradeWhite, HUD_ALIGN_CENTRED, -1, 0);
        }
    }

    // The totals under the two columns, red when over.
    int space = GetAvailableCargoSpace(m_prizeShip == TRADE_NO_PRIZE || m_keepPrize);
    g_textFormatter.SetText("Space in hold: @NUM tons", space);
    WordWrap(24, 0);
    int eighth = g_hudHeight / 8;
    g_hudTextSize = 67;
    DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + g_hudWidth / 20 * -2 - eighth,
                g_hudHeight / 32 + (g_hudHeight * 7 / 14 - g_hudHeight / 56) + eighth, 67,
                space >= 0 ? s_tradeWhite : s_tradeOverColour, HUD_ALIGN_CENTRED, -1, 0);
    int total = GetStockTotal();
    g_textFormatter.SetText(m_mode == TM_Merchant ? "Total stock: @NUM tons" : "Total cargo: @NUM tons", total);
    WordWrap(24, 0);
    eighth = g_hudHeight / 8;
    g_hudTextSize = 67;
    DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + eighth + 32 + g_hudWidth / 20 * 2,
                g_hudHeight / 32 + (g_hudHeight * 7 / 14 - g_hudHeight / 56) + eighth, 67,
                total >= 0 ? s_tradeWhite : s_tradeOverColour, HUD_ALIGN_CENTRED, -1, 0);
    DrawContinueButton(g_hudHeight - 42, false, g_hudWidth - 42, TR_Exit);

    if (m_mode == TM_Merchant) {
        return;
    }
    // The loot's gold, counted onto the pile ten coins a frame.
    if (m_stock[GT_Gold] != 0) {
        if (m_shownGold < m_stock[GT_Gold]) {
            QueuePlayOrResume2D(&g_tradeCoinSound, S2D_Generic_CoinLoop, -1, -1, -1, -1.0f, -1);
        } else if (!m_bCoinsDone) {
            QueueStopSound2D(&g_tradeCoinSound, S2D_Generic_CoinLoop, -1.0f);
            QueuePlaySound2D(S2D_Generic_CoinsEnd, -1, -1, -1, NULL, -1.0f, -1);
            m_bCoinsDone = true;
        }
        DrawGoldPile(m_shownGold, m_stock[GT_Gold], g_hudWidth * 4 / 13 + 8,
                     g_hudHeight / 8 - g_hudHeight / 56 + 8);
        int step = m_stock[GT_Gold] - m_shownGold;
#ifdef PIRATES_MODERN
        // s_tradeCoinsPerFrame a TRADE_FRAME_MS frame, over this frame's share of one (a step a drawn frame counted
        // the gold up faster the higher the frame rate).
        s_tradeCoinCarry += s_tradeCoinsPerFrame * FrameTicks(TRADE_FRAME_MS);
        int coins = (int)s_tradeCoinCarry;
        s_tradeCoinCarry -= coins;
        if (step > coins) {
            step = coins;
        }
#else
        if (step > s_tradeCoinsPerFrame) {
            step = s_tradeCoinsPerFrame;
        }
#endif
        m_shownGold += step;
        g_hudTextSize = 67;
        g_textFormatter.SetText("@NUM gold pieces plundered!", m_shownGold);
        DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + 23, g_hudHeight / 8 - g_hudHeight / 56 - 7,
                    g_hudTextSize, s_tradeBlack, HUD_ALIGN_CENTRED, -1, 0);
        g_hudTextSize = 67;
        DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + 24, g_hudHeight / 8 - g_hudHeight / 56 - 8,
                    g_hudTextSize, s_tradeWarningColour, HUD_ALIGN_CENTRED, -1, 0);
    }

    // The prize: what she needs, keep or sink, her model, damage and upgrades.
    int prize = m_prizeShip;
    if (prize != TRADE_NO_PRIZE && m_prizeOffered) {
        int fleetCrew = 0;
        for (int i = 0; i < prize; ++i) {
            fleetCrew += CalculateCrewRequirement(i);
        }
        g_textFormatter.SetText("What shall we do with the enemy ship, Captain? ");
        g_textFormatter.AppendText("(@SHIPTYPE, @NUM tons)", g_ships[m_prizeShip].type,
                             g_shipTypes[g_ships[m_prizeShip].type].maxCargo);
        int available = g_player.crew - fleetCrew;
        if (available < CalculateCrewRequirement(m_prizeShip)) {
            g_textFormatter.AppendText(" We are short @NUM crew to keep our fleet sailing at full speed.\n",
                                 CalculateCrewRequirement(m_prizeShip) + fleetCrew - g_player.crew);
        } else {
            g_textFormatter.AppendText(" We need @NUM of our @NUM available crew to keep her sailing.\n",
                                 CalculateCrewRequirement(m_prizeShip), available);
        }
        WordWrap(48, 0);
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 10,
                    g_hudHeight / 14 * 3 / 2 + g_hudHeight * 7 / 14 - g_hudHeight / 56 +
                        g_hudHeight / 8,
                    60, s_tradeWhite, HUD_ALIGN_LEFT, -1, 0);

        g_textFormatter.SetText("Keep her");
        m_labelWidths[TRADE_LABEL_KEEP] = (int)MeasureTextScaled(NULL, g_strBuffer);
        int keepTop = g_hudHeight - g_hudHeight * 5 / 32 + 1;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 26, keepTop, 60, s_tradeWhite, HUD_ALIGN_LEFT, -1, 0);
        int left = g_hudWidth / 4 + 6;
        AddClickRegion(TR_KeepPrize, left, keepTop, m_labelWidths[TRADE_LABEL_KEEP] + 20 + left,
                       g_hudHeight / 14 * 2 / 3 + keepTop);
        g_textFormatter.SetText("Sink her");
        m_labelWidths[TRADE_LABEL_SINK] = (int)MeasureTextScaled(NULL, g_strBuffer);
        int rowHeight = g_hudHeight / 14 * 2 / 3;
        int sinkTop = rowHeight - g_hudHeight * 5 / 32 + 1 + g_hudHeight;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 26, sinkTop, 60, s_tradeWhite, HUD_ALIGN_LEFT, -1, 0);
        left = g_hudWidth / 4 + 6;
        AddClickRegion(TR_SinkPrize, left, sinkTop, m_labelWidths[TRADE_LABEL_SINK] + 20 + left, rowHeight + sinkTop);
        if (IsFleetSpeedReduced() && m_keepPrize) {
            g_textFormatter.SetText("Warning - Fleet speed reduced");
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 28 + m_labelWidths[TRADE_LABEL_KEEP],
                        g_hudHeight - g_hudHeight * 5 / 32 + 1, 51, s_tradeWarningColour, HUD_ALIGN_LEFT, -1, 0);
        }

        int xOffset;
        int size;
        int angle;
        int yOffset;
        GetShipHudModelPose(&xOffset, &size, &angle, &yOffset, (eShipType)g_ships[m_prizeShip].type);
        DrawInterfaceModelAt(-30, g_hudWidth / 8 - 16 + xOffset, g_hudHeight * 7 / 8 + yOffset - 5, m_prizeModel,
                     angle + 0xeaaaaaab, 0xf8e38e39, 0, size, 0, g_currentScaledInputLogTimeMs)
            ->Animate();
        g_textFormatter.SetText("Hull Damage: @NUM%", g_ships[m_prizeShip].hullDamage);
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 8, g_hudHeight * 7 / 8, 51, s_tradeWarningColour, HUD_ALIGN_CENTRED,
                    -1, 0);
        g_textFormatter.SetText("Sail Damage: @NUM%", g_ships[m_prizeShip].sailDamage);
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 8, g_hudHeight * 7 / 8 + 10, 51, s_tradeWarningColour,
                    HUD_ALIGN_CENTRED, -1, 0);

        int upgradesTop = g_hudHeight * 11 / 12;
        short upgrades = g_ships[m_prizeShip].upgrades;
        int lastUpgrade = -1;
        int x = 0;
        for (int bit = 0; bit < s_tradeUpgradeCount; ++bit) {
            if (upgrades & (1 << bit)) {
                ++lastUpgrade;
            }
        }
        if (lastUpgrade == -1) {
            g_textFormatter.SetText("No Upgrades");
            g_hudTextSize = 51;
            int width = (int)MeasureTextScaled(NULL, g_strBuffer) + 12;
            DrawHudPanel(g_hudWidth / 8 - width / 2 - 4, upgradesTop + 3, width, 6, 2);
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 8, upgradesTop + 5, 51, s_tradeWhite, HUD_ALIGN_CENTRED,
                        -1, 0);
        } else {
            int width = (lastUpgrade + 2) * 16;
            DrawHudPanel(g_hudWidth / 8 - width / 2 + 4, upgradesTop + 3, width, 6, 2);
            for (int upgrade = 0; upgrade < s_tradeUpgradeCount; ++upgrade) {
                if ((1 << upgrade) & g_ships[m_prizeShip].upgrades) {
                    DrawHudModel(&g_upgradeIconModels[upgrade], g_hudWidth / 8 - lastUpgrade * 16 / 2 + x + 4,
                              upgradesTop + 12, 50.0f, 0.0f);
                    x += 16;
                }
            }
        }
    }
    if (g_player.nShips == FLEET_SIZE && !m_prizeOffered) {
        g_textFormatter.SetText("Your fleet is full.");
        g_hudTextSize = 100;
        MeasureTextScaled(NULL, g_strBuffer);
        DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 13 + g_hudWidth / 32,
                    g_hudHeight / 14 * 3 / 2 + g_hudHeight * 7 / 14 - g_hudHeight / 56 +
                        g_hudHeight / 8,
                    100, s_tradeWhite, HUD_ALIGN_CENTRED, -1, 0);
    }
}

int GetTradeButtonGood(int button)
{
    switch (button) {
    case TRADE_BUTTON_BUY + 0:
    case TRADE_BUTTON_SELL + 0:
        return GT_Food;
    case TRADE_BUTTON_BUY + 1:
    case TRADE_BUTTON_SELL + 1:
        return GT_Luxuries;
    case TRADE_BUTTON_BUY + 2:
    case TRADE_BUTTON_SELL + 2:
        return GT_Goods;
    case TRADE_BUTTON_BUY + 3:
    case TRADE_BUTTON_SELL + 3:
        return GT_Spice;
    case TRADE_BUTTON_BUY + 4:
    case TRADE_BUTTON_SELL + 4:
        return GT_Sugar;
    case TRADE_BUTTON_BUY_LAST:
    case TRADE_BUTTON_SELL_LAST:
        return GT_Cannons;
    }
    return TR_None;
}

bool TradeScreen::CanBuy(int good) const
{
    bool includePrize = m_prizeShip == TRADE_NO_PRIZE || m_keepPrize;
    if (m_prices[good] <= g_player.stock[GT_Gold] && m_stock[good] > 0) {
        if (GetAvailableCargoSpace(includePrize) > 0 && good >= GT_Food && good <= GT_Cannons) {
            return true;
        }
    }
    return false;
}

void TradeScreen::Sell(bool feedback, int good)
{
    if (!CanSell(good)) {
        if (feedback) {
            QueuePlayOrResume2D(&g_menuRefusedSound, S2D_Generic_IFError, -1, -1, -1, -1.0f, -1);
        }
        m_repeatDelay = s_tradeRepeatDelay;
    } else {
        if (feedback) {
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
        }
        ++m_stock[good];
        --g_player.stock[good];
        g_player.stock[GT_Gold] += m_prices[good];
        m_stock[GT_Gold] -= m_prices[good];
        m_merchantAnimation = LEADER_REQUEST_SOLD;
    }
    if (feedback) {
#ifdef PIRATES_MODERN
        m_lastRepeatTime = (int)g_currentScaledInputLogTimeMs;  // whole ms: the repeat's delay of 50 ms or more
#else
        m_lastRepeatTime = g_currentScaledInputLogTimeMs;
#endif
    }
}

void TradeScreen::Buy(bool feedback, int good)
{
    if (!CanBuy(good)) {
        if (feedback) {
            QueuePlayOrResume2D(&g_menuRefusedSound, S2D_Generic_IFError, -1, -1, -1, -1.0f, -1);
        }
        m_repeatDelay = s_tradeRepeatDelay;
    } else {
        if (feedback) {
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
        }
        ++g_player.stock[good];
        --m_stock[good];
        m_stock[GT_Gold] += m_prices[good];
        g_player.stock[GT_Gold] -= m_prices[good];
        m_merchantAnimation = LEADER_REQUEST_BOUGHT;
    }
    if (feedback) {
#ifdef PIRATES_MODERN
        m_lastRepeatTime = (int)g_currentScaledInputLogTimeMs;  // whole ms: the repeat's delay of 50 ms or more
#else
        m_lastRepeatTime = g_currentScaledInputLogTimeMs;
#endif
    }
}

void TradeScreen::SetKeepPrize(bool keep, bool playSound)
{
    m_keepPrize = keep;
    if (playSound) {
        QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
    }
    NiDynamicCast(FxCheckBox, (FxWidget*)m_buttons[TRADE_BUTTON_KEEP])->SetChecked(keep);
    NiDynamicCast(FxCheckBox, (FxWidget*)m_buttons[TRADE_BUTTON_SINK])->SetChecked(!keep);
    if (!keep) {
        DumpCargoToFit();
    }
}

void TradeScreen::NextRow()
{
    int row = m_row + 1;
    switch (m_row) {
    case GT_Cannons:
        if (m_mode == TM_Merchant) {
            row = GetSellAllValue() > 0 ? TR_SellAll : GT_Food;
        } else if (CanTakeAll()) {
            row = TR_TakeAll;
        } else {
#ifdef PIRATES_BUGFIX
            // Without a prize the row after the cannons was the sink check box's, which is not there; Enter on it
            // dereferenced the missing box.
            row = m_prizeShip == TRADE_NO_PRIZE ? GT_Food : TR_KeepPrize;
#else
            row = (m_prizeShip == TRADE_NO_PRIZE) + TR_KeepPrize;
#endif
        }
        break;
    case TR_TakeAll:
        row = m_prizeShip != TRADE_NO_PRIZE ? TR_KeepPrize : GT_Food;
        break;
    case TR_None:
    case TR_SellAll:
    case TR_SinkPrize:
        row = GT_Food;
        break;
    }
    m_row = row;
    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
}

void TradeScreen::PreviousRow()
{
    int row;
    switch (m_row) {
    default:
        row = m_row - 1;
        break;
    case TR_SellAll:
    case TR_TakeAll:
        row = GT_Cannons;
        break;
    case TR_KeepPrize:
        row = CanTakeAll() ? TR_TakeAll : GT_Cannons;
        break;
    case TR_None:
    case GT_Food:
        if (m_mode == TM_Merchant) {
            row = GetSellAllValue() > 0 ? TR_SellAll : GT_Cannons;
        } else if (m_prizeShip == TRADE_NO_PRIZE) {
            row = CanTakeAll() ? TR_TakeAll : GT_Cannons;
        } else {
            row = TR_SinkPrize;
        }
        break;
    }
    m_row = row;
    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
}

int TradeScreen::GetSellAllValue() const
{
    int value = 0;
    if (m_prices[GT_Luxuries] != 0) {
        for (int good = GT_Luxuries; good <= GT_Sugar; ++good) {
            value += g_player.stock[good] * m_prices[good];
        }
    }
    if (value > m_stock[GT_Gold]) {
        value = m_stock[GT_Gold];
    }
    return value;
}

void GetShipHudModelPose(int* xOffset, int* size, int* angle, int* yOffset, eShipType type)
{
    *xOffset = 0;
    *yOffset = 0;
    *size = 5;
    *angle = 0xe71c71c8;
#ifdef PIRATES_DC
    switch (DcSharedShipKind(type)) {  // the Carrack posed as the treasure galleon (2004: helper C8)
#else
    switch (type % SHIP_KINDS) {
#endif
    case ST_WarCanoe:
        *yOffset = -5;
        *size = 12;
        break;
    case ST_Sloop:
        *size = 10;
        *angle = 0xeaaaaaab;
        break;
    case ST_Brigantine:
        *size = 9;
        *yOffset = 2;
        break;
    case ST_CoastalBarque:
        *size = 9;
        *angle = 0xe0000000;
        break;
    case ST_Fluyt:
        *size = 8;
        *yOffset = 4;
        break;
    case ST_Merchantman:
        *yOffset = 2;
        *size = 8;
        break;
    case ST_Frigate:
        *size = 6;
        break;
    case ST_FastGalleon:
    case ST_TradeGalleon:
        *size = 5;
        break;
    }
}

bool TradeScreen::IsFleetSpeedReduced() const
{
    int crew[FLEET_SIZE];
    int spare = g_player.crew;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        crew[i] = g_ships[i].crewCount;
        if (g_ships[i].type != ST_None) {
            crew[i] = CalculateCrewRequirement(i);
            spare -= crew[i];
        }
    }
    if (spare < 0) {
        return true;
    }
    // Never runs (spare is not negative here); it would take a hand from the ship past the fleet's last.
    if (g_player.nShips > 1) {
        for (int missing = -spare; missing > 0; --missing) {
            int most = 0;
            int ship = -1;
            int i;
            for (i = 0; i < g_player.nShips; ++i) {
                if (crew[i] >= most) {
                    most = crew[i];
                    ship = i;
                }
            }
            if (ship != -1) {
                --crew[i];
            }
        }
    }
    // A ship over its capacity hands the rest to the ships after it.
    int extra = 0;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type == ST_None) {
            continue;
        }
#ifdef PIRATES_MODERN
        // Gameplay fix: the original takes every ship's capacity from the prize's type; the fix from the ship's own.
        int capacity = g_shipTypes[g_ships[IsFixEnabled(FIX_FleetSpeedCapacity) ? i : m_prizeShip].type].maxCrew;
#else
        int capacity = g_shipTypes[g_ships[m_prizeShip].type].maxCrew;
#endif
        if (g_ships[i].upgrades & SU_TripleHammocks) {
            capacity += capacity / 2;
        }
        if (crew[i] > capacity) {
            extra = crew[i] - capacity;
            crew[i] = capacity;
        } else if (extra > 0) {
            int moved = extra;
            if (moved > capacity - crew[i]) {
                moved = capacity - crew[i];
            }
            crew[i] += moved;
            extra -= moved;
        }
    }
    const ShipType& flagship = g_shipTypes[g_ships[0].type];
#ifdef PIRATES_DC
    int minimum = flagship.size + DcShipTier(g_ships[0].type) * flagship.size / 4;  // Carrack tier 1
#else
    int minimum = flagship.size + g_ships[0].type / SHIP_KINDS * flagship.size / 4;
#endif
    return crew[0] < (g_ships[0].sailDamage + g_ships[0].hullDamage) * (g_difficulty + 2) * minimum * 2 / 300 +
                         minimum * 2;
}

void TradeScreen::DumpCargoToFit()
{
    int space = GetAvailableCargoSpace(m_prizeShip == TRADE_NO_PRIZE || m_keepPrize);
    while (space < 0) {
        if (g_player.stock[GT_Goods] > 0) {
            Sell(false, GT_Goods);
        } else if (g_player.stock[GT_Sugar] > 0) {
            Sell(false, GT_Sugar);
        } else if (g_player.stock[GT_Spice] > 0) {
            Sell(false, GT_Spice);
        } else if (g_player.stock[GT_Luxuries] > 0) {
            Sell(false, GT_Luxuries);
        } else if (g_player.stock[GT_Food] > 0) {
            Sell(false, GT_Food);
        } else if (g_player.stock[GT_Cannons] > 0) {
            Sell(false, GT_Cannons);
        }
        space = GetAvailableCargoSpace(m_prizeShip == TRADE_NO_PRIZE || m_keepPrize);
    }
}

bool TradeScreen::CanTakeAll() const
{
    if (GetStockTotal() > 0 && m_mode != TM_Merchant) {
        if (GetAvailableCargoSpace(m_prizeShip == TRADE_NO_PRIZE || m_keepPrize) > 0) {
            return true;
        }
    }
    return false;
}
