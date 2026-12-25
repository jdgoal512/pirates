#include "sailing/GameModels.h"

#include <NiAVObject.h>

#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "render/SceneModel.h"
#include "sailing/Dolphins.h"
#include "sailing/SailingLoop.h"
#include "sailing/WorldLocations.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

void LoadGameModels()
{
    WaitCursor waitCursor;
    CreateSinTable();
    g_wakeMaterial = new SceneModel("Wake3unique.dds", SMF_NONE, g_spActorRoot, 0, 0, 128, 128, MODEL_WHITE, 0, 0, 0,
                                    0);
    g_wakeFoamMaterial = new SceneModel("Wake3unique.dds", SMF_NONE, g_spActorRoot, 0, 0, 128, 128, MODEL_WHITE, 0, 0,
                                        0, 0);
    g_wakeMaterial->SetZBuffer(true, false);
    g_wakeFoamMaterial->SetZBuffer(true, false);
    g_bowFrothModel.Load("fx_ship_bowfroth.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_bowFrothModel.SetLocalParticles();
    g_sideFrothModels[0].Load("fx_ship_sidefroth_tartane.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_sideFrothModels[1].Load("fx_ship_sidefroth_sloop.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_sideFrothModels[2].Load("fx_ship_sidefroth_brigantine.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_sideFrothModels[3].Load("fx_ship_sidefroth_barque.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_sideFrothModels[4].Load("fx_ship_sidefroth_fluyt.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_sideFrothModels[5].Load("fx_ship_sidefroth_merchantman.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_sideFrothModels[6].Load("fx_ship_sidefroth_frigate.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_sideFrothModels[7].Load("fx_ship_sidefroth_fast_galleon.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_sideFrothModels[8].Load("fx_ship_sidefroth_treasuregalleon.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[0].Load("tartane.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[0].SetHullShader(false);
    g_shipTypeModels[0].SetLowDetailModel("tartane-lowend.kfm");
    g_shipTypeModels[1].Load("sloop1.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[1].SetLowDetailModel("sloop1-lowend.kfm");
    g_shipTypeModels[1].SetShipNation("pir", false, false);
    g_shipTypeModels[2].Load("ship_brigantine.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[2].SetLowDetailModel("ship_brigantine-lowend.kfm");
    g_shipTypeModels[3].Load("barque.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[3].SetLowDetailModel("barque-lowend.kfm");
    g_shipTypeModels[4].Load("fluyt.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[4].SetLowDetailModel("Fluyt-lowend.kfm");
    g_shipTypeModels[4].SetShipNation("dut", false, false);
    g_shipTypeModels[5].Load("ship_merman.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[5].SetLowDetailModel("ship_merman-lowend.kfm");
    g_shipTypeModels[6].Load("frigate.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[6].SetLowDetailModel("frigate-lowend.kfm");
    g_shipTypeModels[7].Load("FastGalleon.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[7].SetLowDetailModel("FastGalleon-lowend.kfm");
    g_shipTypeModels[7].SetShipNation("fre", false, false);
    g_shipTypeModels[8].Load("treasure_galleon.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipTypeModels[8].SetLowDetailModel("treasure_galleon-lowend.kfm");
#ifdef PIRATES_DC
    // Director's Cut: the Carrack's actor (Pak9) in hull slot 9, the original's unused constructed slot (2004: hook
    // after the treasure galleon's low-detail model).
    if (IsDcEnabled(DC_Carrack)) {
        g_shipTypeModels[DC_CARRACK_KIND].Load("carrack.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                               0);
        g_shipTypeModels[DC_CARRACK_KIND].SetLowDetailModel("carrack-lowend.kfm");
    }
    // The Galleass has no actor of her own: the barque's, the triple-masted lateen-rigged hull that reads as a
    // Mediterranean warship; her pedia picture is still the treasure galleon's.
    if (IsDcEnabled(DC_Galleass)) {
        g_shipTypeModels[DC_GALLEASS_KIND].Load("barque.kfm", SMF_NONE, g_spModelRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                0, 0);
        g_shipTypeModels[DC_GALLEASS_KIND].SetLowDetailModel("barque-lowend.kfm");
    }
#endif
    g_shipBattleModels[0].Load("tartane-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0, 0,
                               MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[1].Load("sloop1-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0, 0,
                               MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[2].Load("ship_brigantine-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0,
                               0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[3].Load("barque-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0, 0,
                               MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[4].Load("fluyt-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0, 0,
                               MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[5].Load("ship_merman-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0,
                               0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[6].Load("frigate-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0, 0,
                               MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[7].Load("FastGalleon-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0, 0, 0,
                               0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipBattleModels[8].Load("treasure_galleon-battle.kfm", SMF_BACKGROUND | SMF_LOAD_ANIMATIONS, g_spModelRoot, 0,
                               0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    // The map's ships start undamaged, with their options applied and their properties updated.
#ifdef PIRATES_DC
    // With the Carrack's and the Galleass's (the 2004 patch left it out of this loop); a kind whose feature is off
    // has no model loaded, and its slot is skipped.
    for (SceneModel* model = g_shipTypeModels; model < g_shipTypeModels + DcShipKindCount(); model++) {
        if (model->m_pRoot == NULL) {
            continue;
        }
#else
    for (SceneModel* model = g_shipTypeModels; model <= &g_shipTypeModels[SHIP_KINDS - 1]; model++) {
#endif
        model->GetRoot();
        model->SetHullDamage(0);
        model->ApplyShipOptions(0);
        model->m_pRoot->UpdateProperties();
        if (model->m_pLowDetail != NULL) {
            model->m_pLowDetail->m_pRoot->UpdateProperties();
        }
    }
    g_smokeTrailModel.Load("smoketrail.nif", SMF_NONE, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_smokeTrailModel.m_duration = -1.0f;
    g_sinkingFrothModel.Load("fx_ship_sinking_froth.nif", SMF_NONE, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shotModels[SHT_Round].Load("ABV shot ball002.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                 0, 0);
    g_shotModels[SHT_Chain].Load("ABV Shot Chain002.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                 0, 0);
    g_shotModels[SHT_Grape].Load("ABV shot Grape002.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                 0, 0);
    g_dolphinModel.Load("dolphin.kfm", SMF_NONE, g_spBattleModelParent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_shipExplosionModel.Load("fx_ship_destruction_explosion.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_cannonHitImpactModels[0].Load("fx_cannon_hit_impact01.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                    MODEL_WHITE, 0, 0, 0, 0);
    g_cannonHitImpactModels[1].Load("fx_cannon_hit_impact02.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                    MODEL_WHITE, 0, 0, 0, 0);
    g_cannonHitImpactModels[2].Load("fx_cannon_hit_impact03.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                    MODEL_WHITE, 0, 0, 0, 0);
    g_cannonBallShadowModel.Load("cannon_ball_shadow.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                 0, 0, 0);
    g_cannonFlashModel.Load("flash.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_smokeExplosionModel.Load("smoke explosion.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                               0);
    g_columnFireModel.Load("ColumnFire.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_cannonBallSplashModels[0].Load("cannon_ball_splash_01.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                     MODEL_WHITE, 0, 0, 0, 0);
    g_cannonBallSplashModels[1].Load("cannon_ball_splash_02.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                     MODEL_WHITE, 0, 0, 0, 0);
    g_cannonBallSplashModels[2].Load("cannon_ball_splash_03.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                     MODEL_WHITE, 0, 0, 0, 0);
    g_dustImpactModel.Load("fx_dust_impact.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_seaLifeSplashModel.Load("fx_dolphin_splash.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                              0, 0);
    g_cannonBallSplashModels[0].ResetParticles(NULL);
    g_cannonBallSplashModels[1].ResetParticles(NULL);
    g_cannonBallSplashModels[2].ResetParticles(NULL);
    g_dustImpactModel.ResetParticles(NULL);
    g_seaLifeSplashModel.ResetParticles(NULL);
    g_cannonFireModels[0].Load("fx_cannon_fire_01.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                               0, 0);
    g_cannonFireModels[1].Load("fx_cannon_fire_02.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                               0, 0);
    g_cannonFireModels[2].Load("fx_cannon_fire_03.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                               0, 0);
    g_cannonFireModels[0].ResetParticles(NULL);
    g_cannonFireModels[1].ResetParticles(NULL);
    g_cannonFireModels[2].ResetParticles(NULL);
    g_stormModel.Load("stormcloud_sound.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_cloudModel.Load("cloud00.nif", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadModel.Load("keypad.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadMinimized.Load("keypad_minimized.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_cannonLightModel.Load("fx_cannon_light.nif", SMF_BACKGROUND, g_spSceneRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_cannonLightModel.m_duration = -1.0f;
    g_burningSmokeModels[BURNING_SMOKE_LOW].Load("fx_burning_smoke_low_damage.nif", SMF_BACKGROUND, g_spActorRoot, 0,
                                                 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_burningSmokeModels[BURNING_SMOKE_LOW].m_duration = -1.0f;
    g_burningSmokeModels[BURNING_SMOKE_MEDIUM].Load("fx_burning_smoke_medium_damage.nif", SMF_BACKGROUND,
                                                    g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_burningSmokeModels[BURNING_SMOKE_MEDIUM].m_duration = -1.0f;
    g_burningSmokeModels[BURNING_SMOKE_HIGH].Load("fx_burning_smoke_high_damage.nif", SMF_BACKGROUND, g_spActorRoot,
                                                  0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_burningSmokeModels[BURNING_SMOKE_HIGH].m_duration = -1.0f;
    g_goodIcons[0].Load("goldIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[1].Load("foodIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[2].Load("luxuriesIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[3].Load("goodsIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[4].Load("spiceIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[5].Load("sugarIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_goodIcons[6].Load("cannonIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapTownIcon.Load("mapTownIcon.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapCoinIcons[0].Load("mapCoinIcon01.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapCoinIcons[1].Load("mapCoinIcon02.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapCoinIcons[2].Load("mapCoinIcon03.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapCoinIcons[3].Load("mapCoinIcon04.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapCannonIcons[0].Load("mapCannonIcon01.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    g_mapCannonIcons[1].Load("mapCannonIcon02.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    g_mapCannonIcons[2].Load("mapCannonIcon03.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    g_mapCannonIcons[3].Load("mapCannonIcon04.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    g_mapHeartIcons[0].Load("mapHeartIcon01.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                            0);
    g_mapHeartIcons[1].Load("mapHeartIcon02.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                            0);
    g_mapHeartIcons[2].Load("mapHeartIcon03.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                            0);
    g_mapHeartIcons[3].Load("mapHeartIcon04.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                            0);
    g_compassRose.Load("compass.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_windArrow.Load("arrow.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_compassFrame.Load("compassFrame.tga", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_compassFrameLocalized.Load("compassFrame_Localized.tga", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                 MODEL_WHITE, 0, 0, 0, 0);
    g_battleCompassFrame.Load("compassFrame-ShipBattles.tga", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                              MODEL_WHITE, 0, 0, 0, 0);
    g_menuBulletModel.Load("bullet_up.nif", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_menuBulletDownModel.Load("bullet_down.nif", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadNav.Load("keypad_Nav.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadShipBattle.Load("keypad_ShipBattles.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadDuel.Load("keypad_duel.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadDance.Load("keypad_dance.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadLandBattleA.Load("keypad_landBattle_A.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                             0);
    g_keypadLandBattleB.Load("keypad_landBattle_B.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                             0);
    g_keypadLandParty.Load("keypad_landparty.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_keypadLandBattleC.Load("keypad_landBattle_C.tga", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                             0);
#ifdef PIRATES_MODERN
    LoadKeypadFacesWasd();
#endif
    g_sailDamageIcons[0].Load("sailDamage_level01.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_sailDamageIcons[1].Load("sailDamage_level02.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_sailDamageIcons[2].Load("sailDamage_level03.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_sailDamageIcons[3].Load("sailDamage_level04.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_hullDamageIcons[0].Load("hullDamage_level1.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_hullDamageIcons[1].Load("hullDamage_level2.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_hullDamageIcons[2].Load("hullDamage_level3.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_hullDamageIcons[3].Load("hullDamage_level4.dds", SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_continueButtonModel.Load("button_continueExit.kfm", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                               0, 0, 0, 0);
    g_foodIcons[0].Load("food_01.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_foodIcons[1].Load("food_02.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_foodIcons[2].Load("food_03.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_foodIcons[3].Load("food_04.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_moraleIcons[0].Load("moraleIcon_mutinous.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_moraleIcons[1].Load("moraleIcon_unhappy.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_moraleIcons[2].Load("moraleIcon_content.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_moraleIcons[3].Load("moraleIcon_happy.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
    g_keypadButtons[KPB_Dimmed].Load("button_dimmed.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                                     0, 0, 0, 0);
    g_keypadButtons[KPB_Highlight].Load("button_highlight.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                        MODEL_WHITE, 0, 0, 0, 0);
    g_keypadButtons[KPB_Up].Load("button_up.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                 0);
    g_keypadDanceButton.Load("button_dance_up.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    g_sailButtonModels[0][1].Load("sailsdown_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                  0, 0, 0);
    g_sailButtonModels[0][0].Load("sailsdown_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                  0, 0, 0);
    g_sailButtonModels[1][1].Load("sailsup_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                  0, 0);
    g_sailButtonModels[1][0].Load("sailsup_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                  0, 0, 0);
    g_statusPageButtons[1].Load("status_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                0);
    g_statusPageButtons[0].Load("status_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                0, 0);
    g_systemButtonModels[1].Load("system_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                 0);
    g_systemButtonModels[0].Load("system_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                 0, 0);
    g_treasureMapButtons[1].Load("treasuremap_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                 0, 0, 0);
    g_treasureMapButtons[0].Load("treasuremap_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                                 0, 0, 0, 0);
    g_worldMapButtons[1].Load("worldmap_up.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_worldMapButtons[0].Load("worldmap_down.nif", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                              0, 0);
    g_famePointsFrame.Load("famepointsframe.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                           0);
    g_loadBarModel.Load("loadBar.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_mapIcon.Load("mapIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_logIcon.Load("logIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_unusedMapIcon.Load("mapIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_nationFlagIcons[0].Load("flag_spanish.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_nationFlagIcons[1].Load("flag_english.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_nationFlagIcons[2].Load("flag_french.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_nationFlagIcons[3].Load("flag_dutch.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_nationFlagIcons[4].Load("flag.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_nationFlagIcons[5].Load("flag_indian.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    g_nationFlagIcons[6].Load("flag_mission.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
#ifdef PIRATES_DC
    // Venice is nation 7, the slot the original gave the fame marker: give Venice its small flag (Pak9) and keep the
    // fame marker in its own model for the log.
    g_nationFlagIcons[7].Load(IsDcEnabled(DC_Venice) ? "flag_venetian.dds" : "eventFlag_Fame.dds", SMF_BACKGROUND,
                              g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dcFameIcon.Load("eventFlag_Fame.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
#else
    g_nationFlagIcons[7].Load("eventFlag_Fame.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                              0, 0);
#endif
    g_questIcons[0].Load("sister_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[1].Load("uncle_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[2].Load("aunt_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[3].Load("father_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[4].Load("player_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[5].Load("morgan_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[6].Load("blackbeard_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[7].Load("kidd_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[8].Load("lafitte_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[9].Load("bonnet_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[10].Load("lollonois_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[11].Load("brasiliano_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
    g_questIcons[12].Load("roberts_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[13].Load("jackRackam_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
    g_pirateFlagIcons[0].Load("flag_morgan_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                              0, 0, 0);
    g_pirateFlagIcons[1].Load("flag_blackbeard_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_pirateFlagIcons[2].Load("flag_kidd_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                              0, 0);
    g_pirateFlagIcons[3].Load("flag_lafitte_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                              0, 0, 0);
    g_pirateFlagIcons[4].Load("flag_bonnet_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                              0, 0, 0);
    g_pirateFlagIcons[5].Load("flag_lolonnois_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_pirateFlagIcons[6].Load("flag_brasiliano_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                              0, 0, 0, 0);
    g_pirateFlagIcons[7].Load("flag_roberts_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                              0, 0, 0);
    g_pirateFlagIcons[8].Load("flag_Rackham_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                              0, 0, 0);
    g_questIcons[14].Load("Degenerate_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
    g_questIcons[15].Load("embezzler_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[16].Load("spy_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[17].Load("extortionist_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_questIcons[18].Load("Traitor_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[19].Load("evilForeigner_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_questIcons[20].Load("lostCity_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[21].Load("marquisFort_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
    g_questIcons[22].Load("PirateCaptain_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                          0, 0);
    g_questIcons[23].Load("treasuremapIcon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                          0);
#ifdef PIRATES_DC
    // Raymondo's and the kidnappers' icons: the generic one while they are pools of evil foreigners.
    const bool villainPools = IsDcEnabled(DC_VillainPools);
    g_questIcons[25].Load(villainPools ? "evilForeigner_Icon.dds" : "evilForeigner03_Icon.dds", SMF_BACKGROUND,
                          g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_questIcons[24].Load(villainPools ? "evilForeigner_Icon.dds" : "evilForeigner04_Icon.dds", SMF_BACKGROUND,
                          g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
#else
    g_questIcons[25].Load("evilForeigner03_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                          0, 0, 0);
    g_questIcons[24].Load("evilForeigner04_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                          0, 0, 0);
#endif
    g_questIcons[26].Load("marquis_Icon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dialogFrameModels[0].Load("TBB_UL.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dialogFrameModels[1].Load("TBB_UR.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dialogFrameModels[2].Load("TBB_LL.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dialogFrameModels[3].Load("TBB_LR.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_dialogFrameModels[4].Load("TBB_TopCenter.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                0, 0);
    g_dialogFrameModels[5].Load("TBB_RightSide.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                0, 0);
    g_dialogFrameModels[6].Load("TBB_BottomCenter.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                0, 0, 0);
    g_dialogFrameModels[7].Load("TBB_LeftSide.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                0, 0);
    g_dialogFrameModels[8].Load("TBB_Center.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                0);
    g_upgradeIconModels[0].Load("upgrade_copperPlating.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                MODEL_WHITE, 0, 0, 0, 0);
    g_upgradeIconModels[1].Load("upgrade_cottonSails.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                                0, 0, 0, 0);
    g_upgradeIconModels[2].Load("upgrade_tripleHammock.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                MODEL_WHITE, 0, 0, 0, 0);
    g_upgradeIconModels[3].Load("upgrade_ironScantlings.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                MODEL_WHITE, 0, 0, 0, 0);
    g_upgradeIconModels[4].Load("upgrade_chainShot.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                                0, 0, 0, 0);
    g_upgradeIconModels[5].Load("upgrade_grapeShot.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE,
                                0, 0, 0, 0);
    g_upgradeIconModels[6].Load("upgrade_fineGrainPowder.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                MODEL_WHITE, 0, 0, 0, 0);
    g_upgradeIconModels[7].Load("upgrade_bronzeCannon.dds", SMF_BACKGROUND, g_spInterfaceRoot, 0, 0, 0, 0,
                                MODEL_WHITE, 0, 0, 0, 0);
#ifdef PIRATES_DC
    g_upgradeIconModels[DC_UPGRADE_BOARDING_PLATFORM].Load("upgrade_boardingPlatform.dds", SMF_BACKGROUND,
                                                           g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
#endif
    LoadLocationModels();
}
