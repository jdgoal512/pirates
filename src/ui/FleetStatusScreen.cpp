#include "ui/FleetStatusScreen.h"

#include <string.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/NewGame.h"
#include "menu/PauseMenu.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/PadGlyphs.h"
#endif
#include "render/FAnimation.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/Renderer.h"
#include "render/SceneModel.h"
#include "ui/FxWidgets.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

static const int s_fleetShipIconCount = SHIP_KINDS;  // a ship type's icon is [type % SHIP_KINDS], as its model
static const int s_fleetSpecialistCount = 8;
#ifdef PIRATES_DC
static const int s_fleetUpgradeCount = 9;  // Director's Cut: with the Boarding Platform (bit 8)
#else
static const int s_fleetUpgradeCount = 8;
#endif
static const int s_fleetRowHeight = 40;
static const int s_fleetTextX = 108;
static const int s_fleetIconX = 44;
static const int s_fleetUpgradeSpacing = 10;
static const int s_fleetButtonZ = -10;
static const unsigned int s_fleetTextColour = 0xffffffff;
static const unsigned int s_fleetHeadingColour = 0xffc00000;
static const unsigned int s_fleetSpecialistColour = 0xffffff80;
// The "Abandon" heading takes one line in the English texts, two in the translations.
static const int s_fleetLastEnglish = 11;
// Each ship's buttons are the pause menu's page buttons 15 + 3 * ship: make flagship, abandon, rename. Their
// "disabled" and "highlighted" sequences.
static const int s_fleetButtonsPerShip = 3;
static const int s_fleetSequenceNormal = 0;
static const int s_fleetSequenceHighlighted = 7;
static const int s_fleetSequenceDisabled = 9;

// The page's click regions, and GetPauseMenuInput's reports of them (INPUT_KEY_REGION + the region).
static const int s_fleetRegionFlagship = 0;  // + ship
static const int s_fleetRegionAbandon = 8;   // + ship
static const int s_fleetRegionRename = 16;   // + ship
static const int s_fleetRegionEnd = 24;
static const int s_fleetKeyAbandon = '.';
static const int s_fleetKeyRename = 'r';

#ifdef PIRATES_MODERN
// The Xbox's list of a ship's commands, for the pad (whose buttons have no letters): the region its choice clicks, or
// 0 for none. Make Flagship and Abandon are greyed where the page has no such buttons (the flagship, a page for
// viewing).
static int ChooseFleetCommand(int ship, bool editable, int y)
{
    enum {
        FLEET_COMMAND_FLAGSHIP = 0,
        FLEET_COMMAND_RENAME = 1,
        FLEET_COMMAND_ABANDON = 2,
    };
    g_textFormatter.SetText("@SHIPTYPE '", g_ships[ship].type);
    strcat(g_strBuffer, g_playerShipNames[ship].text.m_chars);
    strcat(g_strBuffer, "'\n Make Flagship\n Rename\n Abandon\n");
    unsigned int disabled = 0;
    if (ship == 0 || !editable) {
        disabled = 1 << FLEET_COMMAND_FLAGSHIP | 1 << FLEET_COMMAND_ABANDON;
    }
    PlayMenuSound(MNS_Select);
    PushScreenState(g_screenId & ~SCREEN_DRAW_WIDGETS);
    g_clickRegionCount = 0;
    int choice = ShowMessageBox(g_hudWidth / 2, y | 1, "snapall", disabled, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL,
                                disabled != 0 ? FLEET_COMMAND_RENAME : FLEET_COMMAND_FLAGSHIP, 0, 0);
    PopScreenState();
    switch (choice) {
    case FLEET_COMMAND_FLAGSHIP:
        return INPUT_KEY_REGION + s_fleetRegionFlagship + ship;
    case FLEET_COMMAND_RENAME:
        return INPUT_KEY_REGION + s_fleetRegionRename + ship;
    case FLEET_COMMAND_ABANDON:
        return INPUT_KEY_REGION + s_fleetRegionAbandon + ship;
    }
    return 0;
}
#endif

void ShowFleetScreen(bool editable)
{
    SceneModelPtr shipIcons[s_fleetShipIconCount];
    shipIcons[0] = new SceneModel("tartane.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[1] = new SceneModel("sloop.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[2] = new SceneModel("brigantine.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[3] = new SceneModel("barque.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[4] = new SceneModel("fluyt.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[5] = new SceneModel("merchantman.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[6] = new SceneModel("frigate.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[7] = new SceneModel("fastgalleon.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    shipIcons[8] = new SceneModel("treasuregalleon.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    // By specialist (the bits of g_player.specialists).
    SceneModelPtr specialistIcons[s_fleetSpecialistCount];
    specialistIcons[0] = new SceneModel("spec_carpenter.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[1] = new SceneModel("spec_sailmaker.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[2] = new SceneModel("spec_cooper.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[3] = new SceneModel("spec_gunner.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[4] = new SceneModel("spec_surgeon.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[5] = new SceneModel("spec_navigator.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[6] =
        new SceneModel("spec_quartermaster.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    specialistIcons[7] = new SceneModel("spec_cook.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModelPtr pageDivider = new SceneModel("pageDivider.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);

    bool done = false;
    int selected = 0;
    int shipCount = 0;
    for (int ship = 0; ship < FLEET_SIZE; ++ship) {
        if (g_ships[ship].type != -1) {
            ++shipCount;
        }
    }
    int flagshipX = g_hudWidth / 2 - g_hudWidth / 32;
    int abandonX = g_hudWidth / 2 + g_hudWidth / 32;
    int renameX = g_hudWidth / 2 + g_hudWidth / 32 * 3;
    int specialistsTitleX = g_hudWidth - g_hudWidth / 5;
    int shipTop = g_infoRowY[2] - 32;
    int specialistX = g_hudWidth + g_hudWidth / -5 - g_hudWidth / 16;
    PauseMenuButton* buttons[FLEET_SIZE][s_fleetButtonsPerShip];
    for (int ship = 0, y = shipTop; ship < shipCount; ++ship, y += s_fleetRowHeight) {
        int id = PAUSE_MENU_PAGE_BUTTONS + ship * s_fleetButtonsPerShip;
        if (ship != 0) {
            buttons[ship][0] =
                AddPauseMenuButton(g_pPauseMenu, id, NULL, "button_makeFlagship.kfm", flagshipX, y, s_fleetButtonZ);
            if (!editable) {
                buttons[ship][0]->m_animation->Play(s_fleetSequenceDisabled, 1.0f, 0, 0, 1.0f);
                buttons[ship][0]->m_enabled = false;
            }
            buttons[ship][1] =
                AddPauseMenuButton(g_pPauseMenu, id + 1, NULL, "button_abandon.kfm", abandonX, y, s_fleetButtonZ);
            if (!editable) {
                buttons[ship][1]->m_animation->Play(s_fleetSequenceDisabled, 1.0f, 0, 0, 1.0f);
                buttons[ship][1]->m_enabled = false;
            }
        }
        buttons[ship][2] =
            AddPauseMenuButton(g_pPauseMenu, id + 2, NULL, "button_changeName.kfm", renameX, y, s_fleetButtonZ);
    }

    int lastCursorX = -1;
    int lastCursorY = -1;
    do {
        if (g_bQuitting) {
            done = true;
        }
        DrawPauseMenuBackdrop(g_pPauseMenu, false);
        g_clickRegionCount = 0;
        g_textFormatter.SetText("Ships");
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, 170, g_infoRowY[1] - 30, g_hudTextSize, s_fleetTextColour,
                    HUD_ALIGN_CENTRED, -1, 0);
        g_textFormatter.SetText("Flagship");
        g_hudTextSize = 50;
        DrawHudText(NULL, g_strBuffer, flagshipX, g_infoRowY[1] - 13, g_hudTextSize, s_fleetHeadingColour,
                    HUD_ALIGN_CENTRED, -1, 0);
        g_textFormatter.SetText("Abandon");
        int headingY;
        if (g_textFormatter.m_language < LANGUAGE_ENGLISH_US || g_textFormatter.m_language > s_fleetLastEnglish) {
            headingY = g_infoRowY[1] + 3;
        } else {
            headingY = g_infoRowY[1] - 13;
        }
        g_hudTextSize = 50;
        DrawHudText(NULL, g_strBuffer, abandonX, headingY, g_hudTextSize, s_fleetHeadingColour,
                    HUD_ALIGN_CENTRED, -1, 0);
        g_textFormatter.SetText("Rename");
        g_hudTextSize = 50;
        DrawHudText(NULL, g_strBuffer, renameX, g_infoRowY[1] - 13, g_hudTextSize, s_fleetHeadingColour,
                    HUD_ALIGN_CENTRED, -1, 0);
        DrawSceneModelScaled(pageDivider, specialistX - 64, shipTop + 32, 50.0f);

        for (int ship = 0; ship < FLEET_SIZE; ++ship) {
            if (g_ships[ship].type == -1) {
                continue;
            }
            int y = shipTop + ship * s_fleetRowHeight;
            unsigned int colour = 0xffffffff;
            if (selected == ship) {
                DrawHudQuad(NULL, 0, 0, 0, 0, s_fleetIconX, y - 12, g_hudWidth / 2, s_fleetRowHeight,
                         MENU_BAR_COLOUR, MENU_BAR_FLAGS);
                colour = MENU_GOLD_COLOUR;
            }
#ifdef PIRATES_DC
            // The Carrack has the treasure galleon's icon (2004: helper C8).
            DrawSceneModelScaled(shipIcons[DcSharedShipKind(g_ships[ship].type)], s_fleetIconX, y - 20, 40.0f);
#else
            DrawSceneModelScaled(shipIcons[g_ships[ship].type % s_fleetShipIconCount], s_fleetIconX, y - 20, 40.0f);
#endif
            if (ship == 0) {
                g_textFormatter.SetText("Your flagship...");
                g_hudTextSize = 50;
                DrawHudText(NULL, g_strBuffer, s_fleetTextX, y - 23, g_hudTextSize,
                            colour != 0 ? colour : s_fleetTextColour, HUD_ALIGN_LEFT, -1, 0);
            }
            g_textFormatter.SetText("@SHIPTYPE: ", g_ships[ship].type);
            g_hudTextSize = 80;
            DrawHudText(NULL, g_strBuffer, s_fleetTextX, y - 13, g_hudTextSize,
                        colour != 0 ? colour : s_fleetTextColour, HUD_ALIGN_LEFT, -1, 0);
            g_hudTextSize = 80;
            int typeWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
            g_textFormatter.SetText("'@SHIPNAME'", g_playerShipNames[ship]);
            g_hudTextSize = 50;
            DrawHudText(NULL, g_strBuffer, typeWidth + s_fleetTextX, y - 9, g_hudTextSize,
                        colour != 0 ? colour : s_fleetTextColour, HUD_ALIGN_LEFT, -1, 0);
            // Triple hammocks double the crew a ship holds; the most it can hold is half that.
            int maxCrew = ((g_ships[ship].upgrades & SU_TripleHammocks | 8) >> 2) *
                          g_shipTypes[g_ships[ship].type].maxCrew / 2;
            if (g_ships[ship].sailDamage == 0 && g_ships[ship].hullDamage == 0) {
                g_textFormatter.SetText("(@NUM crew, @NUM max)", g_ships[ship].crewCount, maxCrew);
            } else {
                int hull = g_ships[ship].hullDamage;
                if (hull < 0) {
                    hull = 0;
                } else if (hull > 100) {
                    hull = 100;
                }
                int sails = g_ships[ship].sailDamage;
                if (sails < 0) {
                    sails = 0;
                } else if (sails > 100) {
                    sails = 100;
                }
                g_textFormatter.SetText("(@NUM crew, @NUM max; Damage Sails:@NUM% Hull:@NUM%)", g_ships[ship].crewCount,
                                  maxCrew, sails, hull);
            }
            g_hudTextSize = 50;
            DrawHudText(NULL, g_strBuffer, s_fleetTextX, y + 2, g_hudTextSize,
                        colour != 0 ? colour : s_fleetTextColour, HUD_ALIGN_LEFT, -1, 0);
            int upgradesTop = y + 17;
            if (ship != 0 && editable) {
                AddClickRegion(s_fleetRegionFlagship + ship, 98, y - 8, flagshipX + 20, y + 22);
                AddClickRegion(s_fleetRegionAbandon + ship, abandonX - 10, y - 8, abandonX + 20, y + 22);
            }
            AddClickRegion(s_fleetRegionRename + ship, renameX - 10, y - 8, renameX + 20, y + 22);
            for (int upgrade = 0, x = s_fleetTextX; upgrade < s_fleetUpgradeCount; ++upgrade) {
                if (g_ships[ship].upgrades & (1 << upgrade)) {
                    DrawSceneModelScaled(&g_upgradeIconModels[upgrade], x, upgradesTop, 35.0f);
                    x += s_fleetUpgradeSpacing;
                }
            }
        }

#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not choose the row (it took the
        // selection at the first frame); a real mouse move makes the mouse the device again.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        // The mouse moved over another ship's row: it is selected, and its flagship button no longer highlighted.
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            if (g_cursorX >= s_fleetIconX && g_cursorX < renameX + 20 && g_cursorY >= shipTop - 12 &&
                g_cursorY < shipTop + shipCount * s_fleetRowHeight - 12) {
                int row = (g_cursorY - shipTop + 12) / s_fleetRowHeight;
                if (row != selected) {
                    PauseMenuButton* button =
                        g_pPauseMenu->GetButton(selected * s_fleetButtonsPerShip + PAUSE_MENU_PAGE_BUTTONS);
                    if (button != NULL) {
                        button->m_animation->StopAll();
                        button->m_animation->m_queue.RemoveAll();
                        button->m_animation->Play(s_fleetSequenceNormal, 1.0f, 0, 0, 1.0f);
                    }
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                    selected = row;
                }
            }
        }
        // The selected ship's flagship button is highlighted while the mouse is over a ship's row.
        if (selected != -1) {
            PauseMenuButton* button = g_pPauseMenu->GetButton(selected * s_fleetButtonsPerShip + PAUSE_MENU_PAGE_BUTTONS);
            if (button != NULL) {
                int sequence;
                if (HitTestClickRegions(g_cursorX, g_cursorY) < s_fleetRegionAbandon) {
                    button->m_animation->StopAll();
                    button->m_animation->m_queue.RemoveAll();
                    sequence = s_fleetSequenceHighlighted;
                } else {
                    button->m_animation->StopAll();
                    button->m_animation->m_queue.RemoveAll();
                    sequence = s_fleetSequenceNormal;
                }
                button->m_animation->Play(sequence, 1.0f, 0, 0, 1.0f);
            }
        }

        g_textFormatter.SetText("Specialists");
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, specialistsTitleX, g_infoRowY[1] - 30, g_hudTextSize,
                    s_fleetTextColour, HUD_ALIGN_CENTRED, -1, 0);
        for (int specialist = 0, y = shipTop - 15; specialist < s_fleetSpecialistCount; ++specialist) {
            if ((1 << specialist) & g_player.specialists) {
                g_textFormatter.SetText("@SPEC", specialist);
                g_hudTextSize = 80;
                DrawHudText(NULL, g_strBuffer, specialistX - 20, y + 2, g_hudTextSize, s_fleetSpecialistColour,
                            HUD_ALIGN_LEFT, -1, 0);
                DrawHudModelAt(specialistIcons[specialist], specialistX - 60, y, 75);
                g_textFormatter.SetText("A @SPEC can @SPECED.", specialist, specialist);
                g_hudTextSize = 50;
                DrawHudText(NULL, g_strBuffer, specialistX - 20, y + 18, g_hudTextSize, s_fleetTextColour,
                            HUD_ALIGN_WRAP | HUD_ALIGN_LEFT, (g_hudWidth - specialistX) * DESIGN_WIDTH / LAYOUT_WIDTH, 0);
                y += s_fleetRowHeight;
            }
        }

        int input = GetPauseMenuInput(g_pPauseMenu, true);
        if (input == MI_PageChanged || input == MI_Escape || input == MI_Space) {
            done = true;
        }
        // The keys act on the selected ship as its buttons do.
        switch (input) {
        case s_fleetKeyRename:
#ifdef PIRATES_BUGFIX
            // Every ship has a rename button, the flagship too; the original's test (copied from the flagship and
            // abandon keys) keeps the key from renaming the flagship.
            if (selected < 0) {
#else
            if (selected < 1) {
#endif
                goto next;
            }
            input = INPUT_KEY_REGION + s_fleetRegionRename + selected;
            break;
        case MI_Enter:
#ifdef PIRATES_MODERN
            // The pad's A opens the ship's commands; the keyboard's Enter is still Make Flagship.
            if (IsLastInputGamepad() && selected >= 0 && selected < shipCount) {
                input = ChooseFleetCommand(selected, editable, shipTop + selected * s_fleetRowHeight - 8);
                if (input == 0) {
                    goto next;
                }
                break;
            }
#endif
            if (selected < 1 || !editable) {
                goto next;
            }
            input = INPUT_KEY_REGION + s_fleetRegionFlagship + selected;
            break;
        case s_fleetKeyAbandon:
            if (selected < 1 || !editable) {
                goto next;
            }
            input = INPUT_KEY_REGION + s_fleetRegionAbandon + selected;
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            if (selected != 0) {
                --selected;
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            goto next;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            if (selected < shipCount - 1) {
                PlayMenuSound(MNS_MouseOver);
                ++selected;
            }
            goto next;
        }
        if (input >= INPUT_KEY_REGION && input < INPUT_KEY_REGION + s_fleetRegionEnd) {
            int ship = (input - INPUT_KEY_REGION) % FLEET_SIZE;
            if (g_ships[ship].type != -1) {
                if (input < INPUT_KEY_REGION + s_fleetRegionAbandon) {
                    PlayMenuSound(MNS_Select);
                    MakeFlagship(ship);
                } else if (input < INPUT_KEY_REGION + s_fleetRegionRename) {
                    PlayMenuSound(MNS_Select);
                    short type = g_ships[ship].type;
                    PushScreenState(g_screenId & ~SCREEN_DRAW_WIDGETS);
                    int cargo = g_shipTypes[type].maxCargo;
                    g_clickRegionCount = 0;
                    if (cargo > GetAvailableCargoSpace(true)) {
                        g_textFormatter.SetText("You will discard @NUM tons of cargo if you abandon this ship.\n Ooops, never "
                                          "mind.\n No problem.\n",
                                          cargo - GetAvailableCargoSpace(true));
                        WordWrap(40, 0);
                    } else {
                        g_textFormatter.SetText("Are you sure you want to abandon this @SHIPTYPE?\n Ooops, never mind.\n "
                                          "Yes, abandon it.\n",
                                          type);
                        WordWrap(32, 0);
                    }
                    if (ShowMessageBox(g_hudWidth / 2, g_hudHeight / 3 | 1, "snapall", 0,
                                              MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0) != 1) {
                        ship = -1;
                    }
                    PopScreenState();
                    if (ship != -1) {
                        --shipCount;
                        int id = PAUSE_MENU_PAGE_BUTTONS + shipCount * s_fleetButtonsPerShip;
                        RemovePauseMenuButton(g_pPauseMenu, id);
                        buttons[shipCount][0] = NULL;
                        RemovePauseMenuButton(g_pPauseMenu, id + 1);
                        buttons[shipCount][1] = NULL;
                        RemovePauseMenuButton(g_pPauseMenu, id + 2);
                        buttons[shipCount][2] = NULL;
                        RemoveShipFromFleet(ship);
                    }
                } else {
                    // The name is typed on a screen of its own: the interface gets the button's release first, and
                    // none of the typing.
                    if (g_pInterface != NULL) {
                        g_spRenderer->GetBackbufferWidth();
                        g_spRenderer->GetBackbufferHeight();
                        if (g_pInterface->m_widgets != NULL) {
                            g_pInterface->m_widgets->OnMouse(lastCursorX, lastCursorY, FXM_LeftUp);
                        }
                    }
                    FInterface* savedInterface = g_pInterface;
                    g_pInterface = NULL;
                    EnterShipName(ship);
                    g_pInterface = savedInterface;
                }
                UpdateCrewAndCargoAllocation(0, 1);
            }
        }
    next:
        ClearHudNodes(true);
    } while (!done);

    for (int id = PAUSE_MENU_PAGE_BUTTONS; id < PAUSE_MENU_PAGE_BUTTONS + FLEET_SIZE * s_fleetButtonsPerShip;
         id += s_fleetButtonsPerShip) {
        RemovePauseMenuButton(g_pPauseMenu, id);
        RemovePauseMenuButton(g_pPauseMenu, id + 1);
        RemovePauseMenuButton(g_pPauseMenu, id + 2);
    }
}
