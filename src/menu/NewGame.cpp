#include "menu/NewGame.h"

#include <ctype.h>
#include <math.h>
#include <new>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/PlayerAppearance.h"
#include "input/Input.h"
#include "menu/IntroScene.h"
#include "menu/PauseMenu.h"
#include "render/FAnimation.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/Widescreen.h"
#include "ui/FFont.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/NamePicker.h"
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#ifdef PIRATES_DC
// The portrait's live 3D preview (docs/features/player_model.md): an offscreen render to a texture, the water
// reflections' pattern, with its own camera and lights.
#include <NiAmbientLight.h>
#include <NiBound.h>
#include <NiDirectionalLight.h>
#include <NiRenderedTexture.h>
#include "render/GameCamera.h"
#include "render/Renderer.h"
#include "render/SceneModel.h"
#endif

int g_signupCursor = -1;
bool g_signupChoicesEnabled = true;
const char* g_signupBoxOffTexture = "box_off.dds";
const char* g_signupBoxOnTexture = "box_on.dds";
const char* g_signupPortraits[SIGNUP_CHOICE_COUNT][SIGNUP_CHOICE_COUNT] = {
    {
        "signup_pc_difficulty_01_skill_sword.dds",
        "signup_pc_difficulty_01_skill_gunnery.dds",
        "signup_pc_difficulty_01_skill_navigation.dds",
        "signup_pc_difficulty_01_skill_Medicine.dds",
        "signup_pc_difficulty_01_skill_wittandcharm.dds",
    },
    {
        "signup_pc_difficulty_02_skill_sword.dds",
        "signup_pc_difficulty_02_skill_gunnery.dds",
        "signup_pc_difficulty_02_skill_navigation.dds",
        "signup_pc_difficulty_02_skill_Medicine.dds",
        "signup_pc_difficulty_02_skill_wittandcharm.dds",
    },
    {
        "signup_pc_difficulty_03_skill_sword.dds",
        "signup_pc_difficulty_03_skill_gunnery.dds",
        "signup_pc_difficulty_03_skill_navigation.dds",
        "signup_pc_difficulty_03_skill_Medicine.dds",
        "signup_pc_difficulty_03_skill_wittandcharm.dds",
    },
    {
        "signup_pc_difficulty_04_skill_sword.dds",
        "signup_pc_difficulty_04_skill_gunnery.dds",
        "signup_pc_difficulty_04_skill_navigation.dds",
        "signup_pc_difficulty_04_skill_Medicine.dds",
        "signup_pc_difficulty_04_skill_wittandcharm.dds",
    },
    {
        "signup_pc_difficulty_05_skill_sword.dds",
        "signup_pc_difficulty_05_skill_gunnery.dds",
        "signup_pc_difficulty_05_skill_navigation.dds",
        "signup_pc_difficulty_05_skill_Medicine.dds",
        "signup_pc_difficulty_05_skill_wittandcharm.dds",
    },
};
FxButton* g_pSignupContinueButton;
FFont* g_pSignupFont;
NiTexturePtr g_spSignUpBackground;

// ARGB.
static const unsigned int s_signupTextColour = 0xff3e2816;
static const unsigned int s_signupHighlightColour = 0xffbf8507;
// The text colour at half opacity: a choice that cannot be picked now.
static const unsigned int s_signupDisabledColour = 0x803e2816;
static const unsigned int s_signupNameColour = 0xffc00000;
static const unsigned int s_signupWhite = 0xffffffff;

// The background is drawn under everything else.
static const int s_signupBackgroundFlags = 0x200;

// Sizes in percent.
static const int s_signupHeadingSize = 75;
static const int s_signupChoiceSize = 40;
static const int s_signupNameSize = 120;
static const int s_signupHintSize = 75;
static const int s_signupContinueSize = 67;
// The widest the player's name may be drawn; a longer name is drawn smaller.
static const int s_signupNameMaxWidth = 331;
static const int s_signupHintLineLength = 26;

// The menu font the player's name is drawn in.
static const int s_signupNameFont = 2;

// Typing a name: the longest name, the cursor's blink.
static const int s_nameMaxLength = 25;
static const int s_nameCursorBlinkMs = 250;
static const char* const s_nameCursor = "_";
// The typed name on the sheet: where it starts, and the widest it may be drawn before it is drawn smaller.
static const int s_signupNameX = 237;
static const int s_signupNameY = 68;
static const int s_signupTypedNameMaxWidth = 300;

// The ship's name: its dialog under the prompt, in screen units.
static const int s_shipNameTop = 138;
static const int s_shipNameTextY = 150;
static const int s_shipNameMargin = 8;
static const int s_shipNameFrameHeight = 24;
static const unsigned int s_shipNamePromptColour = 0xffffff80;
static const int s_shipNameKeyWaitMs = 250;
static const int s_shipNameKeyPollMs = 10;

#ifdef PIRATES_MODERN
// The pad's name picker (ui/NamePicker.h): on the sheet under the name's line, centred under the heading; on the
// ship's screen under the name's dialog. The typed fields are for an on-screen keyboard to keep clear of.
static const int s_signupPickerCentreX = 398;
static const int s_signupPickerTop = 104;
static const int s_signupNameFieldWidth = 370;
static const int s_signupNameFieldHeight = 40;
static const int s_shipNamePickerTop = 200;
static const int s_shipNameFieldHeight = 48;
// The sheet's hint names the picker while it is shown (EnterPlayerName's).
static bool s_bSignupPickerShown;
#endif

static const int s_signupScreenId =
    SCREEN_DRAW_WORLD_TEXT | SCREEN_DRAW_SCREEN_POLYS | SCREEN_DRAW_INTERFACE | SCREEN_DRAW_WIDGETS;
static const int s_signupContinueX = 543;
static const int s_signupContinueY = 408;
static const int s_signupContinueZ = -10;

#ifdef PIRATES_DC
// The appearance picker (docs/features/player_model.md): top left, above the portrait. The arrows are the game's
// arrow buttons (the quest pages' and the options' sails and flags use the same); the name between them says who the
// player will be. Positions in the sheet's 640 x 480 units, as the rest of the sheet.
static const int s_signupAppearanceLeftX = 36;
static const int s_signupAppearanceRightX = 160;
static const int s_signupAppearanceY = 17;
static const int s_signupAppearanceNameX = 98;
static const int s_signupAppearanceNameY = 6;
static const int s_signupAppearanceNameSize = 40;
// The widest the character's name is drawn before it is drawn smaller (the arrows keep clear of it): the gap
// between the arrows' inner edges, less a margin each side.
static const int s_signupAppearanceNameMaxWidth = 80;

// The portrait's live preview (docs/features/player_model.md): the character the picker is on, posed and rendered
// offscreen to a texture every frame, in the portrait slot instead of the sheet's static portrait. The model is
// parented onto a root of its own and never attached to the game's scene (UpdateSceneModels leaves it alone); its
// own camera and lights render it, and DrawSignupSheet blits the texture into the slot, alpha-composited over the
// sheet's art. The manifest is the player's intro one, so a chosen appearance's model is drawn under it the same
// way as in the game (SceneModel::LoadKfmFile); SMF_LOAD_ANIMATIONS loads every animation with the model, so the
// pose needs no deferred path.
static const int s_signupPreviewWidth = 256;
static const int s_signupPreviewHeight = 512;
// The camera's field of view, degrees across the 4:3 frustum's diagonal (SetCameraFov), and the fraction of the
// frame's height the character's bounding sphere fills. The slot is tall and thin, so the framing is by height:
// the sphere fits the height and the character's width fits what is left of it.
static const float s_signupPreviewFov = 35.0f;
static const float s_signupPreviewFit = 0.9f;
// Which way the camera stands around the +z-up character: 0 south of it looking north, 1 east looking west, 2 north
// looking south, 3 west looking east. The stand held below faces east -- a few degrees from +x, read off the pack's
// interactive_intro_s1 .kf -- so side 1 (east) looks at the face. The character's own yaw, degrees, turns the model
// and its lights together (a turntable's light) off dead-on for a three-quarter view; MakeZRotation is clockwise-
// positive here, so a positive yaw turns the east-facing character toward the south, its own right. Both are for the
// eye.
static const int s_signupPreviewCameraSide = 1;
static const float s_signupPreviewModelYaw = 35.0f;
// A town rig's (the barmaid's, a daughter's) yaw, degrees, in place of the above: under a scene manifest she draws at
// her rest pose (GetAnimation returns NULL for her), which faces about a quarter-turn off the player's rig -- at the
// player's 35 degrees she stood with her left shoulder to the east camera. MakeZRotation is clockwise-positive (see
// above), so -55 (35 - 90) turns her a quarter-turn counterclockwise to face the camera. For the eye (2026-12-31).
static const float s_signupPreviewTownYaw = -55.0f;
// How far the camera stands above the character's middle, world units. It looks back down at the character from
// there, so this is also its angle down: 0 is a level shot at waist height (a shot from the ground). The character's
// eyes sit ~70 units up and the bound's centre -- where the camera stood before -- ~35, half its height, so a rise
// of ~35 is eye level and 40 just above it. For the eye.
static const float s_signupPreviewCameraRise = 40.0f;
// The sun's turn and tilt, degrees, in CreateSceneLights' convention (turn about z, tilt about y; a negative tilt
// is down): the portrait's own light, off the scene's.
static const float s_signupPreviewLightTurn = 0.0f;
static const float s_signupPreviewLightTilt = -45.0f;
// The pose the preview holds: the player's neutral stand, event 1000 of the manifests -- interactive_intro_s1, a
// walk-then-stand. Its still frame is the neutral stand -- arms at the sides, head in line with the hips, facing
// east. The sign-on wait (event 1002) is also static, but holds the turn's end pose with the head twisted ~100
// degrees over the shoulder, so it is not used here.
static const int s_signupPreviewAnimation = 1000;
// Milliseconds into the animation the preview holds. s1 walks for its first ~2s and then stands; the camera frames
// once, on the first frame, so a walking character would drift out of the slot -- holding the still frame (3s in,
// past the walk and before the head turns to look around) keeps it centered and neutral. For the eye.
static const float s_signupPreviewHoldMs = 3000.0f;
static const float s_signupPreviewDegToRad = 3.14159265358979323846f / 180.0f;

static NiNodePtr s_signupPreviewRoot;
static SceneModel* s_signupPreviewModel;
static GameCameraPtr s_signupPreviewCamera;
static NiRenderedTexturePtr s_signupPreviewTexture;
static float s_signupPreviewAnimMs;
static bool s_signupPreviewFramed;

static void FreeSignupPreview() {
    delete s_signupPreviewModel;
    s_signupPreviewModel = NULL;
    s_signupPreviewRoot = NULL;
    s_signupPreviewCamera = NULL;
    s_signupPreviewTexture = NULL;
    s_signupPreviewAnimMs = 0.0f;
    s_signupPreviewFramed = false;
}

static void LoadSignupPreview() {
    FreeSignupPreview();
    s_signupPreviewRoot = new NiNode;
    s_signupPreviewModel = LoadCharacterModel(s_signupPreviewRoot, "intro_player_character.kfm", 0, 0, 0, 0,
                                              0xffffffff, SMF_LOAD_ANIMATIONS, 0, 0, 0, 0);
    if (s_signupPreviewModel == NULL || s_signupPreviewModel->GetRoot() == NULL) {
        FreeSignupPreview();
        return;
    }
    // The model's root goes under the preview root by hand: Attach would register the model with the game's scene
    // traversal, and UpdateSceneModels would detach what it has not drawn. The yaw turns the character and its
    // lights together; an animation that posed the root would fight it, so it is the preview root's, not the
    // model's.
    s_signupPreviewRoot->AttachChild(s_signupPreviewModel->GetRoot(), true);
    // A town rig's stand faces a different way than the player's rig, so she gets her own yaw (s_signupPreviewTownYaw).
    float modelYaw = s_signupPreviewModelYaw;
    if (g_playerAppearanceInfos[PlayerAppearanceValidate(g_player.appearance)].townRig) {
        modelYaw = s_signupPreviewTownYaw;
    }
    if (modelYaw != 0.0f) {
        NiMatrix3 yaw;
        yaw.MakeZRotation(modelYaw * s_signupPreviewDegToRad);
        s_signupPreviewRoot->SetRotate(yaw);
    }
    // The preview's own lights under the same root and affecting it (CreateSceneLights' pattern).
    NiAmbientLight* ambient = new NiAmbientLight;
    ambient->SetAmbientColor(NiColor(0.55f, 0.55f, 0.55f));
    ambient->SetSwitch(true);
    ambient->SetDimmer(1.0f);
    ambient->AttachAffectedNode(s_signupPreviewRoot);
    s_signupPreviewRoot->AttachChild(ambient, true);
    NiDirectionalLight* sun = new NiDirectionalLight;
    sun->SetSwitch(true);
    sun->SetDimmer(1.0f);
    sun->SetDiffuseColor(NiColor::WHITE);
    sun->SetSpecularColor(NiColor::WHITE);
    NiMatrix3 turn;
    NiMatrix3 tilt;
    turn.MakeZRotation(s_signupPreviewLightTurn * s_signupPreviewDegToRad);
    tilt.MakeYRotation(s_signupPreviewLightTilt * s_signupPreviewDegToRad);
    sun->SetRotate(turn * tilt);
    sun->AttachAffectedNode(s_signupPreviewRoot);
    s_signupPreviewRoot->AttachChild(sun, true);
    ambient->Update(0.0f, true);
    sun->Update(0.0f, true);
    // AttachAffectedNode put the lights in the root's effect list, but the effect state only reaches the geometry when
    // UpdateEffects walks the subtree. The preview root is standalone, so the frame loop's g_spSceneRoot->UpdateEffects
    // never reaches it; without this the character draws unlit -- a black silhouette.
    s_signupPreviewRoot->UpdateEffects();
    // The camera (the reflections' pattern) and the texture: 32-bit with smooth alpha, so the slot composites over
    // the sheet's art (DrawHudQuad's alpha test drops what the clear left transparent).
    s_signupPreviewCamera = new GameCamera(s_signupPreviewFov);
    s_signupPreviewCamera->SetRenderer(g_spRenderer);
    SetCameraFov(s_signupPreviewCamera, s_signupPreviewFov,
                 (float)s_signupPreviewWidth / (float)s_signupPreviewHeight);
    NiTexture::FormatPrefs prefs;
    prefs.m_ePixelLayout = NiTexture::FormatPrefs::TRUE_COLOR_32;
    prefs.m_eMipMapped = NiTexture::FormatPrefs::NO;
    prefs.m_eAlphaFmt = NiTexture::FormatPrefs::SMOOTH;
    s_signupPreviewTexture =
        NiRenderedTexture::Create(s_signupPreviewWidth, s_signupPreviewHeight, g_spRenderer, prefs);
    if (s_signupPreviewTexture == NULL) {
        FreeSignupPreview();
    }
}

// Frames the camera on the character: the bounding sphere fills the frame's height (the slot is tall and thin, so
// the width fits what is left), clear of the near plane. The root was just updated, so the bound is the posed
// character's.
static void FrameSignupPreviewCamera() {
    NiBound bound = s_signupPreviewModel->GetRoot()->GetWorldBound();
    NiPoint3 center = bound.GetCenter();
    float radius = bound.GetRadius();
    if (radius <= 0.0f) {
        radius = 1.0f;
    }
    const NiFrustum& frustum = s_signupPreviewCamera->GetViewFrustum();
    float distance = radius * frustum.m_fNear / (s_signupPreviewFit * frustum.m_fTop);
    float closest = radius + frustum.m_fNear + 0.1f;
    if (distance < closest) {
        distance = closest;
    }
    // The camera looks along its local x and stands +z-up on the game's basis - SceneLighting's PlaceCamera s_basis,
    // which the GameCamera constructor also sets. A MakeYRotation turns that view about the up axis, so the heading is
    // the compass bearing the camera looks toward (0 north, 90 east, 180 south, 270 west); the camera stands on the far
    // side and looks back across the character.
    static const NiMatrix3 basis(NiPoint3::UNIT_Y, NiPoint3::UNIT_Z, NiPoint3::UNIT_X);
    float heading = 0.0f;
    NiPoint3 offset;
    switch (s_signupPreviewCameraSide) {
    case 1:
        heading = 270.0f;  // stands east of the character, looking west
        offset = NiPoint3(distance, 0.0f, 0.0f);
        break;
    case 2:
        heading = 180.0f;  // stands north of the character, looking south
        offset = NiPoint3(0.0f, distance, 0.0f);
        break;
    case 3:
        heading = 90.0f;  // stands west of the character, looking east
        offset = NiPoint3(-distance, 0.0f, 0.0f);
        break;
    default:
        offset = NiPoint3(0.0f, -distance, 0.0f);  // stands south of the character, looking north
        break;
    }
    // Stand above the character's middle and tip the view down to look back at it, so the shot is taken at or above
    // eye level rather than level with its waist. The pitch is a MakeZRotation about the camera's own right axis (a
    // positive angle looks down), by the angle that brings the centre back into view.
    offset.z += s_signupPreviewCameraRise;
    NiMatrix3 turn;
    turn.MakeYRotation(heading * s_signupPreviewDegToRad);
    NiMatrix3 pitch;
    pitch.MakeZRotation(atan2(s_signupPreviewCameraRise, distance));
    NiMatrix3 rotation = basis * turn * pitch;
    s_signupPreviewCamera->SetTranslate(center + offset);
    s_signupPreviewCamera->SetRotate(rotation);
    AnimateCamera(s_signupPreviewCamera, 0.0f);
    s_signupPreviewFramed = true;
}

// Poses the character and renders it to the texture: the reflections' sequence, with the background colour saved
// and restored (the frame's own stands for the sheet) and the swap a no-op on a texture target. The scene is
// closed between frames, so this is safe here.
static void RenderSignupPreview() {
    if (s_signupPreviewModel == NULL || s_signupPreviewTexture == NULL) {
        return;
    }
    // Held, not played: s1 (event 1000) is a walk-then-stand and the camera frames once, on the first frame, so a
    // walking character would drift out of the slot. Holding s1's still frame (s_signupPreviewHoldMs) gives the
    // static neutral stand; to play the walk instead, advance this by g_elapsedScaledInputLogTimeMs.
    s_signupPreviewAnimMs = s_signupPreviewHoldMs;
    // The pack's .nif bakes a ~90-degree yaw into the model root, which would show the character side-on. The scene
    // draw and DrawHudModel reset the root to identity for the same reason. The s1 .kf keys the root identity and
    // poses the hips and limbs, so the east-facing stand comes from the animation, not the baked yaw.
    s_signupPreviewModel->GetRoot()->SetRotate(NiMatrix3::IDENTITY);
    s_signupPreviewModel->SetAnimationTime(s_signupPreviewAnimation, s_signupPreviewAnimMs);
    s_signupPreviewRoot->Update(0.0f, true);
    if (!s_signupPreviewFramed) {
        FrameSignupPreviewCamera();
    }
    NiColorA saved;
    g_spRenderer->GetBackgroundColor(saved);
    g_spRenderer->SetRenderTarget(s_signupPreviewTexture);
    g_spRenderer->SetBackgroundColor(NiColorA(0.0f, 0.0f, 0.0f, 0.0f));
    s_signupPreviewCamera->Clear(NiRenderer::CLEAR_BACKBUFFER | NiRenderer::CLEAR_ZBUFFER);
    s_signupPreviewCamera->SetScene(s_signupPreviewRoot);
    s_signupPreviewCamera->Click();
    s_signupPreviewCamera->SwapBuffers();
    s_signupPreviewCamera->SetScene(NULL);
    g_spRenderer->SetRenderTarget(NULL);
    g_spRenderer->SetBackgroundColor(saved);
}

// Cycle the appearance pick (docs/features/player_model.md): delta is -1 or +1, wrapping at the ends.
static void CyclePlayerAppearance(int delta) {
    int next = ((int)g_player.appearance + delta) % PA_COUNT;
    if (next < 0) {
        next += PA_COUNT;
    }
    if (next != (int)g_player.appearance) {
        g_player.appearance = (char)next;
#ifdef PIRATES_PVP
        Net_CmdSetCharacterId((unsigned char)next);
#endif
        QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
        LoadSignupPreview();  // the portrait shows the character just cycled to
    }
}
#endif

void DrawSignupHint(int item, bool enteringName)
{
    if (enteringName) {
#ifdef PIRATES_MODERN
        if (s_bSignupPickerShown) {
            g_textFormatter.SetText("Choose the letters of your name, then Done to continue.");
        } else {
            g_textFormatter.SetText("Type your name and press ENTER to continue.");
        }
#else
        g_textFormatter.SetText("Type your name and press ENTER to continue.");
#endif
    } else {
        switch (item) {
            case SI_Difficulty + DIF_Apprentice:
                g_textFormatter.SetText("The best choice for the new player. Includes numerous play suggestions and milder "
                                  "opponents.");
                break;
            case SI_Difficulty + DIF_Journeyman:
                g_textFormatter.SetText("Try Journeyman once you've gotten your sea legs. Opponents are tougher and "
                                  "swordfights more decisive.");
                break;
            case SI_Difficulty + DIF_Adventurer:
                g_textFormatter.SetText("Adventurer is for the experienced pirate. Sea battles are more dangerous and "
                                  "villains more treacherous.");
                break;
            case SI_Difficulty + DIF_Rogue:
                g_textFormatter.SetText("Only the bold will attempt the Rogue level. Skilled opponents will constantly "
                                  "challenge your command of the seas.");
                break;
            case SI_Difficulty + DIF_Swashbuckler:
                g_textFormatter.SetText("For the consumate sea-dog, Swashbuckler will test every aspect of your pirating "
                                  "skills!");
                break;
            case SI_Skill + PS_Fencing:
                g_textFormatter.SetText("Improves your quickness and reflexes during swordfighting.");
                break;
            case SI_Skill + PS_Gunnery:
                g_textFormatter.SetText("Improves your aim and accuracy during ship battles.");
                break;
            case SI_Skill + PS_Navigation:
                g_textFormatter.SetText("Improves your seamanship and helps in sailing against the wind.");
                break;
            case SI_Skill + PS_Medicine:
                g_textFormatter.SetText("Improves your health and extends your career as a pirate.");
                break;
            case SI_Skill + PS_Romance:
                g_textFormatter.SetText("Very useful when romancing the lovely local governors' daughters.");
                break;
            case SI_Era + 0:
                g_textFormatter.SetText("After the 1590s the Spanish Empire begins a slow slide into decay and chaos, both "
                                  "militarily and economically. ");
                g_textFormatter.AppendText("Conversely, England and France are growing, vital nations. ");
                g_textFormatter.AppendText("The reputed riches, pleasant climate, and emptiness of the Americas all beckon, "
                                     "and a miscellaneous assortment of Frenchmen and Englishmen start new colonial "
                                     "ventures.");
                break;
            case SI_Era + 1:
                g_textFormatter.SetText("The new colonial ports are a godsend to privateers, who now have legal employ "
                                  "thanks to renewed warfare in Europe. ");
                g_textFormatter.AppendText("Pinnaces and barques with piratical intent are everywhere in the Caribbean. "
                                     "Spanish strength continues to wane, especially at sea. ");
                g_textFormatter.AppendText("A well outfitted force can even attempt to capture the treasure fleet on the "
                                     "high seas.");
                break;
            case SI_Era + 2:
                g_textFormatter.SetText("Opportunities abound and success awaits. ");
                g_textFormatter.AppendText("Spain is almost always at war with somebody, and not uncommonly with everybody! ");
                g_textFormatter.AppendText("Since Spanish military power is a joke, the opportunities for plunder are "
                                     "legion. ");
                g_textFormatter.AppendText("After a rich cruise against the hapless Spanish, no voyage is complete without "
                                     "a wild party at Tortuga, Barbados, or Curacao!");
                break;
            case SI_Era + 3:
                g_textFormatter.SetText("This era is sometimes called the \"Golden Age of Buccaneering.\" ");
                g_textFormatter.AppendText("There's plenty of warfare to legalize your actions, and a plethora of rich "
                                     "Spanish and non-Spanish ports to either raid or use as bases, as you prefer. ");
                g_textFormatter.AppendText("Because of her military weakness, Spain's ships and towns are the popular "
                                     "target for buccaneers and pirates of all nationalities.");
                break;
            case SI_Era + 4:
                g_textFormatter.SetText("Prospects in this era appear as good as the 1660s and 1670s. ");
                g_textFormatter.AppendText("However pirate-hunting warships appear more frequently, while the non-Spanish "
                                     "ports are larger and better fortified. ");
                g_textFormatter.AppendText("Take advantage of pirate amnesties when offered, so you are prepared for a "
                                     "sudden outbreak of peace.");
                break;
            default:
                g_strBuffer[0] = '\0';
                return;
        }
    }
    if (g_strBuffer[0] != '\0') {
        g_hudTextSize = s_signupHintSize;
        WordWrap(s_signupHintLineLength, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the interface's size in pixels (GetHudTextHeight); vanilla's window width and height disagree
        // on any shape but 4:3.
        int scale = GetInterfacePixelWidth() * g_hudTextSize / DESIGN_WIDTH;
        g_pCurrentFont = g_pDefaultFont;
        float textHeight = (float)MeasureTextHeight(g_strBuffer, g_pDefaultFont);
        int frameHeight =
            24 - (int)((textHeight * g_interfaceHeight / GetInterfacePixelHeight() + 2.0f) * scale * -0.01f);
#else
        int scale = g_windowWidth * g_hudTextSize / DESIGN_WIDTH;
        g_pCurrentFont = g_pDefaultFont;
        float textHeight = (float)MeasureTextHeight(g_strBuffer, g_pDefaultFont);
        int frameHeight = 24 - (int)((textHeight * g_interfaceHeight / g_windowHeight + 2.0f) * scale * -0.01f);
#endif
        int top = g_hudHeight - frameHeight - 16;
        DrawDialogFrame(176, frameHeight, 8, top);
        DrawHudText(NULL, g_strBuffer, 16, top + 12, g_hudTextSize, s_signupWhite, HUD_ALIGN_LEFT, -1, 0);
    }
}

// Positions are in 1024 x 768 screen units.
void DrawSignupSheet(bool enteringName)
{
    g_clickRegionCount = 0;
    DrawHudQuad(g_spSignUpBackground, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth, g_hudHeight, s_signupWhite,
             s_signupBackgroundFlags);
#ifdef PIRATES_MODERN
    // Widescreen: the 4:3 sign-up sheet centred with black bars; vanilla's fills a 4:3 screen.
    PillarboxFrame();
#endif
    g_screenId |= SCREEN_DRAW_BACKDROP;
#ifdef PIRATES_DC
    // The portrait's live preview (docs/features/player_model.md): the character the picker is on, rendered to a
    // texture; the static portrait stands in where the preview is not there.
    RenderSignupPreview();
    if (s_signupPreviewTexture != NULL) {
        DrawHudQuad(s_signupPreviewTexture, 0, 0, s_signupPreviewWidth, s_signupPreviewHeight, 21, 34, 160, 320,
                    s_signupWhite, 0);
    } else {
        int portraitWidth = 256;
        int portraitHeight = 512;
        NiTexture* portrait = LoadInterfaceTexture(g_signupPortraits[g_difficulty][g_playerSkill], 0, 0,
                                                   &portraitWidth, &portraitHeight);
        DrawHudQuad(portrait, 0, 0, portraitWidth, portraitHeight, 21, 34, 160, 320, s_signupWhite, 0);
    }
#else
    int portraitWidth = 256;
    int portraitHeight = 512;
    NiTexture* portrait =
        LoadInterfaceTexture(g_signupPortraits[g_difficulty][g_playerSkill], 0, 0, &portraitWidth, &portraitHeight);
    DrawHudQuad(portrait, 0, 0, portraitWidth, portraitHeight, 21, 34, 160, 320, s_signupWhite, 0);
#endif
#ifdef PIRATES_DC
    // The appearance pick (docs/features/player_model.md): the arrows above the portrait cycle who the player will
    // be, the name between them says which. The arrows themselves are pause-menu buttons (BeginSignupSheet).
    {
        const char* cname = g_playerAppearanceInfos[PlayerAppearanceValidate(g_player.appearance)].name;
        int size = s_signupAppearanceNameSize;
        g_hudTextSize = size;
        int nameWidth = (int)MeasureTextScaled(g_pSignupFont, cname);
        while (nameWidth > s_signupAppearanceNameMaxWidth) {
            size = size * 9 / 10;
            g_hudTextSize = size;
            nameWidth = (int)MeasureTextScaled(g_pSignupFont, cname);
        }
        DrawHudText(g_pSignupFont, cname, s_signupAppearanceNameX, s_signupAppearanceNameY, size,
                    s_signupTextColour, HUD_ALIGN_CENTRED, -1, 0);
    }
    AddClickRegion(SI_AppearanceLeft, s_signupAppearanceLeftX - 13, s_signupAppearanceY - 13,
                   s_signupAppearanceLeftX + 13, s_signupAppearanceY + 13);
    AddClickRegion(SI_AppearanceRight, s_signupAppearanceRightX - 13, s_signupAppearanceY - 13,
                   s_signupAppearanceRightX + 13, s_signupAppearanceY + 13);
#endif
    g_textFormatter.SetText("Crew Signups");
    DrawHudText(g_pSignupFont, g_strBuffer, 398, 20, 100, s_signupTextColour, HUD_ALIGN_CENTRED, -1, 0);
    g_textFormatter.SetText("Name: ");
    DrawHudText(g_pSignupFont, g_strBuffer, 237, 61, s_signupHeadingSize, s_signupTextColour, HUD_ALIGN_LEFT, -1,
                0);
    if (!enteringName) {
        g_hudTextSize = s_signupHeadingSize;
        int nameX = (int)MeasureTextScaled(g_pSignupFont, g_strBuffer);
        int nameY = 68;
        g_hudTextSize = s_signupNameSize;
        while ((int)MeasureTextScaled(g_fonts[s_signupNameFont], g_playerName.text.m_chars) > s_signupNameMaxWidth) {
            g_hudTextSize = g_hudTextSize * 9 / 10;
            nameY = (nameY | 1) + 2;
        }
        DrawHudText(g_fonts[s_signupNameFont], g_playerName.text.m_chars, nameX + 237, nameY, g_hudTextSize,
                    s_signupNameColour, HUD_ALIGN_LEFT, -1, 0);
    }
    if (g_signupChoicesEnabled) {
        g_textFormatter.SetText("Experience");
        unsigned int headingColour = enteringName ? s_signupDisabledColour : s_signupTextColour;
        DrawHudText(g_pSignupFont, g_strBuffer, 237, 91, s_signupHeadingSize, headingColour, HUD_ALIGN_LEFT, -1, 0);
        int i = 0;
        for (int y = 126; y < 206; y += 16) {
            g_textFormatter.SetText("@DIFFICULTY", i);
            unsigned int colour = s_signupTextColour;
            if (g_signupCursor == SI_Difficulty + i) {
                colour = s_signupHighlightColour;
            }
            if (enteringName) {
                colour = s_signupDisabledColour;
            }
            DrawHudText(g_pSignupFont, g_strBuffer, 270, y - 3, s_signupChoiceSize, colour, HUD_ALIGN_LEFT, -1, 0);
            int boxWidth = 32;
            int boxHeight = 32;
            NiTexture* box = LoadInterfaceTexture(g_signupBoxOffTexture, 0, 0, &boxWidth, &boxHeight);
            DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16, colour, 0);
            if (g_difficulty == i) {
                boxWidth = 32;
                boxHeight = 32;
                box = LoadInterfaceTexture(g_signupBoxOnTexture, 0, 0, &boxWidth, &boxHeight);
                DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16,
                         colour != s_signupDisabledColour ? s_signupWhite : s_signupDisabledColour, 0);
            }
            if (colour != s_signupDisabledColour) {
                AddClickRegion(SI_Difficulty + i, 250, y, 370, y + 16);
            }
            ++i;
        }
        g_textFormatter.SetText("Skill");
        DrawHudText(g_pSignupFont, g_strBuffer, 237, 213, s_signupHeadingSize, headingColour, HUD_ALIGN_LEFT, -1,
                    0);
        i = 0;
        for (int y = 248; y < 328; y += 16) {
            g_textFormatter.SetText("@SPECIALSKILL", i);
            unsigned int colour = s_signupTextColour;
            if (g_signupCursor == SI_Skill + i) {
                colour = s_signupHighlightColour;
            }
            if (enteringName) {
                colour = s_signupDisabledColour;
            }
            DrawHudText(g_pSignupFont, g_strBuffer, 270, y - 3, s_signupChoiceSize, colour, HUD_ALIGN_LEFT, -1, 0);
            int boxWidth = 32;
            int boxHeight = 32;
            NiTexture* box = LoadInterfaceTexture(g_signupBoxOffTexture, 0, 0, &boxWidth, &boxHeight);
            DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16, colour, 0);
            if (g_playerSkill == i) {
                boxWidth = 32;
                boxHeight = 32;
                box = LoadInterfaceTexture(g_signupBoxOnTexture, 0, 0, &boxWidth, &boxHeight);
                DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16,
                         colour != s_signupDisabledColour ? s_signupWhite : s_signupDisabledColour, 0);
            }
            if (colour != s_signupDisabledColour) {
                AddClickRegion(SI_Skill + i, 250, y, 400, y + 16);
            }
            ++i;
        }
        g_textFormatter.SetText("Start Date");
        DrawHudText(g_pSignupFont, g_strBuffer, 237, 334, s_signupHeadingSize, headingColour, HUD_ALIGN_LEFT, -1,
                    0);
        i = 0;
        for (int y = 369; y < 449; y += 16) {
            g_textFormatter.SetText("@ERAS", i);
            unsigned int colour = s_signupTextColour;
            if (g_signupCursor == SI_Era + i) {
                colour = s_signupHighlightColour;
            }
            if (enteringName || g_difficulty == DIF_Apprentice) {
                colour = s_signupDisabledColour;
            }
            DrawHudText(g_pSignupFont, g_strBuffer, 270, y - 3, s_signupChoiceSize, colour, HUD_ALIGN_LEFT, -1, 0);
            if (colour != s_signupDisabledColour) {
                AddClickRegion(SI_Era + i, 250, y, 510, y + 16);
            }
            bool ticked = g_eraStartYear == i;
            if (g_difficulty == DIF_Apprentice) {
                ticked = i == SIGNUP_APPRENTICE_ERA;
            }
            int boxWidth = 32;
            int boxHeight = 32;
            NiTexture* box = LoadInterfaceTexture(g_signupBoxOffTexture, 0, 0, &boxWidth, &boxHeight);
            DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16, colour, 0);
            if (ticked) {
                boxWidth = 32;
                boxHeight = 32;
                box = LoadInterfaceTexture(g_signupBoxOnTexture, 0, 0, &boxWidth, &boxHeight);
                DrawHudQuad(box, 0, 0, boxWidth, boxHeight, 250, y, 16, 16,
                         colour != s_signupDisabledColour ? s_signupWhite : s_signupDisabledColour, 0);
            }
            ++i;
        }
    }
    DrawSignupHint(g_signupCursor, enteringName);
    AddClickRegion(SI_Continue, 522, 388, 564, 428);
#ifdef PIRATES_MODERN
    // The pad's cursor on Continue names it as the mouse over it does (ChooseSignupOptions).
    bool continueFocused = UsePadPrompts() ? !enteringName && g_signupCursor == SI_Continue
                                           : HitTestClickRegions(g_cursorX, g_cursorY) == SI_Continue;
    if (continueFocused) {
#else
    if (HitTestClickRegions(g_cursorX, g_cursorY) == SI_Continue) {
#endif
        g_textFormatter.SetText("Continue");
        g_hudTextSize = s_signupContinueSize;
        DrawHudText(NULL, g_strBuffer, 523, 388, s_signupContinueSize, s_signupTextColour, HUD_ALIGN_CENTRED, -1,
                    0);
    }
}

bool ChooseSignupOptions()
{
    FlushInput();
    int lastCursorX = -1;
    int lastCursorY = -1;
    int key;
#ifdef PIRATES_MODERN
    // The pad: the cursor starts on the experience ticked; A ticks the choice under it, and below the last choice is
    // Continue (the button lit as under the mouse), where A goes on.
    PadLegendScope legend(NULL);
    bool continueLit = false;
    if (IsLastInputGamepad()) {
        g_signupCursor = SI_Difficulty + g_difficulty;
    }
#endif
    do {
        DrawSignupSheet(false);
#ifdef PIRATES_MODERN
        if (UsePadPrompts()) {
            // The mouse's resting place does not take the cursor from the pad.
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            bool lit = g_signupCursor == SI_Continue;
            if (lit != continueLit) {
                g_pSignupContinueButton->m_animation->Play(lit ? FXB_Highlight : FXB_Normal, 1.0f, 0, 0, 1.0f);
                continueLit = lit;
            }
        }
        legend.Set(g_signupCursor == SI_Continue ? "<A> Continue   <B> Back" : "<A> Select   <B> Back");
#endif
        if (lastCursorX == -1 || lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            int hovered = HitTestClickRegions(lastCursorX, lastCursorY);
#ifdef PIRATES_DC
            // The appearance arrows are not list items: the cursor stays off them (the arrow button is the
            // feedback), and the cursor's UP / DOWN never land on them.
            if (hovered == SI_AppearanceLeft || hovered == SI_AppearanceRight) {
                hovered = -1;
            }
#endif
            if (hovered != g_signupCursor) {
                g_signupCursor = hovered;
                if (hovered != -1) {
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                }
            }
        }
        RenderFrame(false, 0.0f, NULL);
        key = GetInput("Menu");
#ifdef PIRATES_DC
        // The appearance arrows (docs/features/player_model.md): a click cycles the character the player will
        // be. The click is spent here so it does not also tick the choice under the cursor.
        if (key == INPUT_KEY_REGION + SI_AppearanceLeft || key == INPUT_KEY_REGION + SI_AppearanceRight) {
            CyclePlayerAppearance(key == INPUT_KEY_REGION + SI_AppearanceLeft ? -1 : 1);
            g_clickButton = 0;
            key = 0;
        }
#endif
        if (key == INPUT_KEY_REGION + SI_Continue) {
            key = MI_Enter;
            g_pSignupContinueButton->m_animation->Play(3, 1.0f, 1, 0, 1.0f);
            g_pSignupContinueButton->m_animation->Queue(0, 1.0f, 1, 0.0f, 1.0f);
        } else if (g_clickButton == 1) {
            key = MI_Space;
        }
#ifdef PIRATES_MODERN
        // The pad's A ticks the choice under the cursor (the keyboard's Space); on Continue it goes on (Enter).
        if (key == MI_Enter && IsLastInputGamepad()) {
            if (g_signupCursor == SI_Continue) {
                g_pSignupContinueButton->m_animation->Play(FXB_Clicked, 1.0f, 1, 0, 1.0f);
                g_pSignupContinueButton->m_animation->Queue(FXB_Normal, 1.0f, 1, 0.0f, 1.0f);
            } else {
                key = MI_Space;
            }
        }
        // Down past the last choice is Continue, up from it the last choice.
        if (IsLastInputGamepad()) {
            int lastChoice = g_difficulty == DIF_Apprentice ? SI_Era - 1 : SI_EraEnd - 1;
            if (key == INPUT_KEY_VIRTUAL + VK_DOWN && g_signupCursor == lastChoice) {
                g_signupCursor = SI_Continue;
                PlayMenuSound(MNS_MouseOver);
                continue;
            }
            if (key == INPUT_KEY_VIRTUAL + VK_UP && g_signupCursor == SI_Continue) {
                g_signupCursor = lastChoice;
                PlayMenuSound(MNS_MouseOver);
                continue;
            }
            if (key == INPUT_KEY_VIRTUAL + VK_DOWN && g_signupCursor == SI_Continue) {
                continue;
            }
        }
#endif
        if (key == MI_Space) {
            if (g_signupCursor >= SI_Difficulty && g_signupCursor < SI_Skill) {
                g_difficulty = g_signupCursor - SI_Difficulty;
            } else if (g_signupCursor >= SI_Skill && g_signupCursor < SI_Era) {
                g_playerSkill = (ePlayerSkill)(g_signupCursor - SI_Skill);
            } else if (g_signupCursor >= SI_Era && g_signupCursor < SI_EraEnd && g_difficulty != DIF_Apprentice) {
                g_eraStartYear = g_signupCursor - SI_Era;
            } else {
                continue;
            }
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
        } else if (key == INPUT_KEY_VIRTUAL + VK_UP) {
            if (g_signupCursor == -1) {
                if (g_difficulty == DIF_Apprentice) {
                    g_signupCursor = SI_Era - 1;
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                } else {
                    g_signupCursor = SI_EraEnd - 1;
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                }
            } else if (g_signupCursor > 0) {
                g_signupCursor--;
                PlayUiSound(UIS_MouseOver);
            }
        } else if (key == INPUT_KEY_VIRTUAL + VK_DOWN) {
            int last = g_difficulty == DIF_Apprentice ? SI_Era - 1 : SI_EraEnd - 1;
            if (g_signupCursor < last) {
                g_signupCursor++;
                PlayMenuSound(MNS_MouseOver);
            }
#ifdef PIRATES_DC
        } else if (key == INPUT_KEY_VIRTUAL + VK_LEFT || key == INPUT_KEY_VIRTUAL + VK_RIGHT) {
            // The keyboard's and pad's Left and Right cycle the character the player will be (docs/features/
            // player_model.md); the sheet's arrows do the same when clicked.
            CyclePlayerAppearance(key == INPUT_KEY_VIRTUAL + VK_LEFT ? -1 : 1);
#endif
        } else if (key == MI_Escape || key == MI_Enter) {
            break;
        }
    } while (!g_bQuitting);
    return key != MI_Escape;
}

bool TrimNameToFit(String* name)
{
    int maxWidth = g_hudWidth / 4;
    bool fitted = true;
    g_hudTextSize = 100;
    while (name->Length() != 0) {
        if (name->Length() <= s_nameMaxLength && (int)MeasureTextScaled(NULL, name->m_chars) <= maxWidth) {
            break;
        }
        name->Delete(name->Length() - 1, 1);
        fitted = false;
    }
    return fitted;
}

void EnterPlayerName()
{
    String saved(g_playerName.text.m_chars);
    FlushInput();
#ifdef PIRATES_MODERN
    // The name is typed on the keyboard, or picked from a grid with the pad (ui/NamePicker.h).
    NamePicker picker;
    PadLegendScope legend(picker.GetLegend());
    TextEntryScope textEntry(s_signupNameX, s_signupNameY - 8, s_signupNameFieldWidth, s_signupNameFieldHeight);
#endif
    bool cursorShown = true;
    String name(g_playerName.text.m_chars);
#ifdef PIRATES_MODERN
    int startMs = (int)GetElapsedTimeMs();  // whole ms: the cursor's blink
#else
    int startMs = GetElapsedTimeMs();
#endif
    int key;
    do {
#ifdef PIRATES_MODERN
        s_bSignupPickerShown = picker.IsShown();
        DrawSignupSheet(true);
        s_bSignupPickerShown = false;
        picker.Draw(name.m_chars, s_signupPickerCentreX, s_signupPickerTop);
        legend.Set(picker.GetLegend());
#else
        DrawSignupSheet(true);
#endif
        g_hudTextSize = s_signupHeadingSize;
        g_textFormatter.SetText("Name: ");
        int x = s_signupNameX + (int)MeasureTextScaled(g_pSignupFont, g_strBuffer);
        int y = s_signupNameY;
        g_hudTextSize = s_signupNameSize;
        while ((int)MeasureTextScaled(g_fonts[s_signupNameFont], name.m_chars) > s_signupTypedNameMaxWidth) {
            g_hudTextSize = g_hudTextSize * 9 / 10;
            y = (y | 1) + 2;
        }
        if (cursorShown) {
            name.Append(s_nameCursor, 1);
            DrawHudText(g_fonts[s_signupNameFont], name.m_chars, x, y, g_hudTextSize, s_signupNameColour,
                        HUD_ALIGN_LEFT, -1, 0);
            name.TrimEnd(s_nameCursor[0]);
        } else {
            DrawHudText(g_fonts[s_signupNameFont], name.m_chars, x, y, g_hudTextSize, s_signupNameColour,
                        HUD_ALIGN_LEFT, -1, 0);
        }
        cursorShown = ((int)(GetElapsedTimeMs() - startMs) / s_nameCursorBlinkMs & 1) != 0;
        RenderFrame(false, 0.0f, NULL);
        key = GetInput("Menu");
#ifdef PIRATES_MODERN
        key = picker.HandleKey(key, name.m_chars);
#endif
#ifdef PIRATES_DC
        // The appearance arrows (docs/features/player_model.md) work while the name is typed too: a click, or
        // the Left and Right keys, cycles the character the player will be. The pad's name grid takes its
        // arrows first while it is shown.
        if (key == INPUT_KEY_REGION + SI_AppearanceLeft || key == INPUT_KEY_VIRTUAL + VK_LEFT
            || key == INPUT_KEY_REGION + SI_AppearanceRight || key == INPUT_KEY_VIRTUAL + VK_RIGHT) {
            CyclePlayerAppearance(key == INPUT_KEY_REGION + SI_AppearanceLeft || key == INPUT_KEY_VIRTUAL + VK_LEFT
                                      ? -1
                                      : 1);
            continue;
        }
#endif
        if (key == INPUT_KEY_REGION + SI_Continue) {
            g_pSignupContinueButton->m_animation->Play(3, 1.0f, 1, 0, 1.0f);
            g_pSignupContinueButton->m_animation->Queue(0, 1.0f, 1, 0.0f, 1.0f);
            goto finish;
        }
        if (key > 0 && key < INPUT_KEY_VIRTUAL) {
            int sound;
            if (key == MI_Escape) {
                sound = MNS_ButtonClick;
                name.Clear();
                cursorShown = true;
            } else if (key == MI_Backspace) {
                sound = MNS_ButtonClick;
                name = name.Left(name.Length() - 1);
                cursorShown = true;
            } else if (key == MI_Enter) {
            finish:
                name.TrimStart();
                name.TrimEnd();
                if (name.Length() != 0) {
                    break;
                }
                sound = MNS_Back;
                name = saved;
                key = 0;
            } else {
                sound = MNS_Back;
                if ((key >= -128 && isalnum((unsigned char)key)) || key == ' ') {
                    name.AppendChar((char)key);
                    if (TrimNameToFit(&name)) {
                        QueuePlaySound2D(S2D_Opening_Pencil, -1, -1, -1, NULL, -1.0f, -1);
                        cursorShown = true;
                        continue;
                    }
                }
            }
            PlayMenuSound(sound);
        }
    } while (key != MI_Enter && !g_bQuitting);
    QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
    name.TrimStart();
    name.TrimEnd();
    if (name.Length() != 0) {
        g_playerName.text = name.m_chars;
    }
}

void EnterShipName(int shipIndex)
{
    int key = 0;
    FlushInput();
    int width = 0;
    int height = 0;
    NiTexturePtr background = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &width, &height);
    bool cursorShown = true;
    String name(g_playerShipNames[shipIndex].text.m_chars);
    String saved(name);
    Ship* pShip = &g_ships[shipIndex];
#ifdef PIRATES_MODERN
    // The name is typed on the keyboard, or picked from a grid with the pad (ui/NamePicker.h).
    NamePicker picker;
    PadLegendScope legend(picker.GetLegend());
    TextEntryScope textEntry(g_hudWidth / 4, s_shipNameTop, g_hudWidth / 2, s_shipNameFieldHeight);
#endif
    do {
        // The backdrop is the top left 1024 x 768 (or 512 x 384) of its texture.
        if (width == DESIGN_WIDTH) {
            height = DESIGN_HEIGHT;
        } else if (width == 512) {
            height = 384;
        }
        DrawHudQuad(background, 0, 0, width, height, 0, 0, g_hudWidth, g_hudHeight, s_signupWhite, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
        g_textFormatter.SetText("Name your @SHIPTYPE:  ", (int)pShip->type);
        float promptWidth = (float)MeasureTextScaled(NULL, g_strBuffer);
        int frameWidth = g_hudWidth / 4 + (int)MeasureTextScaled(NULL, s_nameCursor) + (int)promptWidth;
        int halfWidth = frameWidth / 2;
        DrawDialogFrame(frameWidth + 2 * s_shipNameMargin,
                        s_shipNameFrameHeight + (int)GetHudTextHeight(NULL, NULL),
                        g_hudWidth / 2 - halfWidth - s_shipNameMargin, s_shipNameTop);
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2 - halfWidth, s_shipNameTextY, 100, s_shipNamePromptColour,
                    HUD_ALIGN_LEFT, -1, 0);
        if (cursorShown) {
            name.Append(s_nameCursor, 1);
            DrawHudText(NULL, name.m_chars,
                        g_hudWidth / 2 + (int)MeasureTextScaled(NULL, g_strBuffer) - halfWidth, s_shipNameTextY,
                        100, s_signupWhite, HUD_ALIGN_LEFT, -1, 0);
            name.TrimEnd(s_nameCursor[0]);
        } else {
            DrawHudText(NULL, name.m_chars,
                        g_hudWidth / 2 + (int)MeasureTextScaled(NULL, g_strBuffer) - halfWidth, s_shipNameTextY,
                        100, s_signupWhite, HUD_ALIGN_LEFT, -1, 0);
        }
        cursorShown = !cursorShown;
#ifdef PIRATES_MODERN
        picker.Draw(name.m_chars, g_hudWidth / 2, s_shipNamePickerTop);
        legend.Set(picker.GetLegend());
#endif
        RenderFrame(false, 0.0f, NULL);
#ifdef PIRATES_MODERN
        int waitStartMs = (int)GetElapsedTimeMs();  // whole ms: a wait for a key
#else
        int waitStartMs = GetElapsedTimeMs();
#endif
        while (!g_bQuitting) {
            key = GetInput("Menu");
            if (key != 0) {
                break;
            }
            if ((int)(GetElapsedTimeMs() - waitStartMs) >= s_shipNameKeyWaitMs) {
                break;
            }
            Sleep(s_shipNameKeyPollMs);
        }
#ifdef PIRATES_MODERN
        key = picker.HandleKey(key, name.m_chars);
#endif
        if (key > 0 && key < INPUT_KEY_VIRTUAL) {
            int sound;
            if (key == MI_Escape) {
                sound = MNS_ButtonClick;
                name.Clear();
                cursorShown = true;
            } else if (key == MI_Backspace) {
                sound = MNS_ButtonClick;
                name = name.Left(name.Length() - 1);
                cursorShown = true;
            } else if (key == MI_Enter) {
                name.TrimStart();
                name.TrimEnd();
                if (name.Length() != 0) {
                    break;
                }
                sound = MNS_Back;
                name = saved;
                key = 0;
            } else {
                sound = MNS_Back;
                if ((key >= -128 && isalnum((unsigned char)key)) || key == ' ') {
                    name.AppendChar((char)key);
                    if (TrimNameToFit(&name)) {
                        sound = MNS_ButtonClick;
                        cursorShown = true;
                    }
                }
            }
            PlayMenuSound(sound);
        }
    } while (key != MI_Enter && !g_bQuitting);
    QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
    name.TrimStart();
    name.TrimEnd();
    g_playerShipNames[shipIndex].text = name.m_chars;
    g_playerShipNames[shipIndex].gender = 0;
    g_playerShipNames[shipIndex].plural = 0;
    background = NULL;
}

void BeginSignupSheet()
{
    int width = 0;
    int height = 0;
    g_spSignUpBackground = LoadInterfaceTexture("signUp_BG.dds", 0, 0, &width, &height);
    g_pInterface = new FInterface;
    g_pInterface->m_widgets = g_pPauseMenu->m_widgets;
    g_pSignupContinueButton = AddPauseMenuButton(g_pPauseMenu, SIGNUP_CONTINUE_BUTTON, "Continue",
                                                 "button_continueExit.kfm", s_signupContinueX, s_signupContinueY,
                                                 s_signupContinueZ);
#ifdef PIRATES_DC
    // The appearance arrows (docs/features/player_model.md): the same arrow buttons the quest pages and the
    // options' sails and flags use. AddPauseMenuButton shows them.
    AddPauseMenuButton(g_pPauseMenu, SIGNUP_APPEARANCE_LEFT_BUTTON, "AppearanceLeft", "button_leftArrow.kfm",
                       s_signupAppearanceLeftX, s_signupAppearanceY, s_signupContinueZ);
    AddPauseMenuButton(g_pPauseMenu, SIGNUP_APPEARANCE_RIGHT_BUTTON, "AppearanceRight", "button_rightArrow.kfm",
                       s_signupAppearanceRightX, s_signupAppearanceY, s_signupContinueZ);
    LoadSignupPreview();
#endif
    PushScreenState(s_signupScreenId);
    for (int i = 0; i < MENU_FONT_COUNT; ++i) {
        LoadMenuFont(i);
    }
    g_pSignupFont = new FFont;
    g_pSignupFont->Load("signupfont_48pt.fnt");
    g_pSignupFont->CreateGeometryGroup();
    g_signupChoicesEnabled = AnySaveGameExists() != 0;
}

void EndSignupSheet()
{
    PopScreenState();
    RemovePauseMenuButton(g_pPauseMenu, SIGNUP_CONTINUE_BUTTON);
#ifdef PIRATES_DC
    RemovePauseMenuButton(g_pPauseMenu, SIGNUP_APPEARANCE_LEFT_BUTTON);
    RemovePauseMenuButton(g_pPauseMenu, SIGNUP_APPEARANCE_RIGHT_BUTTON);
    FreeSignupPreview();
#endif
    if (g_pInterface != NULL) {
        delete g_pInterface;
        g_pInterface = NULL;
    }
    if (g_pSignupFont != NULL) {
        delete g_pSignupFont;
        g_pSignupFont = NULL;
    }
    FreeMenuFonts();
    g_spSignUpBackground = NULL;
}

void RunSignupSheet()
{
    BeginSignupSheet();
    g_difficulty = DIF_Apprentice;
    g_playerSkill = PS_Fencing;
    g_eraStartYear = SIGNUP_APPRENTICE_ERA;
    do {
        EnterPlayerName();
    } while (g_signupChoicesEnabled && !ChooseSignupOptions());
    int era = SIGNUP_APPRENTICE_ERA;
    if (g_difficulty != DIF_Apprentice) {
        era = g_eraStartYear;
    }
    g_eraStartYear = SIGNUP_FIRST_YEAR + era * SIGNUP_ERA_YEARS;
    EndSignupSheet();
}
