#include "scene/CrewModels.h"
#include "dc/DcVenice.h"

#include <stdlib.h>

#include <NiDynamicEffect.h>
#include <NiNode.h>

#include "core/String.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "scene/TownInterior.h"

bool g_bCrewModelHasPirateNation[CREW_MODEL_KINDS] = { false, true, true, true, true, false, true, false };

// A texture of a model and the one that replaces it in a scene: the tavern's light, the landing party's.
struct CrewTextureSwap {
    const char* texture;
    const char* replacement;
};

static const char* const s_duelCrewmen[4][4] = {
    { "duel_crew_2a.kfm", "duel_crew_3a.kfm", "duel_crew_6a.kfm", "duel_crew_4.kfm" },
    { "duel_crew_2b.kfm", "duel_crew_3b.kfm", "duel_crew_6b.kfm", "duel_crew_7.kfm" },
    { "duel_crew_Sa.kfm", "duel_crew_Sb.kfm", NULL, NULL },
    { "duel_crew_Ea.kfm", "duel_crew_Eb.kfm", NULL, NULL },
};
// The duel's rows: the player's crew, a pirate's or native's, a Spanish crew, any other nation's.
enum {
    DUEL_CREW_PLAYER = 0,
    DUEL_CREW_PIRATE = 1,
    DUEL_CREW_SPANISH = 2,
    DUEL_CREW_OTHER = 3,
};
static const char* const s_tavernCrewmen[4][2] = {
    { "tavern_crew_2b.kfm", "tavern_crew_7.kfm" },
    { "tavern_crew_2a.kfm", "tavern_crew_4.kfm" },
    { "tavern_crew_3b.kfm", "tavern_crew_6a.kfm" },
    { "tavern_crew_3a.kfm", "tavern_crew_6b.kfm" },
};
// The second model's plain texture is misspelt ("_dds") in every row, here and in s_dividePlunderTextures, so their
// tavern-lit textures (which the archives have) are never put on.
#ifdef PIRATES_BUGFIX
// Spelt as the models' .nif files name the texture, so the swap finds it.
#define CREW_SECOND_TEXTURE(name) name ".dds"
#else
#define CREW_SECOND_TEXTURE(name) name "_dds"
#endif
static const CrewTextureSwap s_tavernTextures[4][2] = {
    { { "crew_2b.dds", "crew_2b_tav.dds" }, { CREW_SECOND_TEXTURE("crew_7"), "crew_7_tav.dds" } },
    { { "crew_2a.dds", "crew_2a_tav.dds" }, { CREW_SECOND_TEXTURE("crew_4"), "crew_4_tav.dds" } },
    { { "crew_3b.dds", "crew_3b_tav.dds" }, { CREW_SECOND_TEXTURE("crew_6a"), "crew_6a_tav.dds" } },
    { { "crew_3a.dds", "crew_3a_tav.dds" }, { CREW_SECOND_TEXTURE("crew_6b"), "crew_6b_tav.dds" } },
};
static const char* const s_plunderShipCrewmen[2][4] = {
    { "plndr_screen_crew_2b.kfm", "plndr_screen_crew_3b.kfm", "plndr_screen_crew_4.kfm", "plndr_screen_crew_6b.kfm" },
    { "plndr_screen_crew_2a.kfm", "plndr_screen_crew_3a.kfm", "plndr_screen_crew_7.kfm", "plndr_screen_crew_6a.kfm" },
};
static const char* const s_plunderTreasureCrewmen[2][4] = {
    { "plndr_treasure_screen_crew_2b.kfm", "plndr_screen_crew_3b.kfm", "plndr_treasure_screen_crew_4.kfm",
      "plndr_treasure_screen_crew_6b.kfm" },
    { "plndr_treasure_screen_crew_2a.kfm", "plndr_screen_crew_3a.kfm", "plndr_treasure_screen_crew_7.kfm",
      "plndr_treasure_screen_crew_6a.kfm" },
};
static const char* const s_dividePlunderCrewmen[4][2] = {
    { "dv_plndr_crew_3b.kfm", "dv_plndr_crew_6a.kfm" },
    { "dv_plndr_crew_2b.kfm", "dv_plndr_crew_6b.kfm" },
    { "dv_plndr_crew_2a.kfm", "dv_plndr_crew_7.kfm" },
    { "dv_plndr_crew_4.kfm", "dv_plndr_crew_3a.kfm" },
};
static const CrewTextureSwap s_dividePlunderTextures[4][2] = {
    { { "crew_3b.dds", "crew_3b_tav.dds" }, { CREW_SECOND_TEXTURE("crew_6a"), "crew_6a_tav.dds" } },
    { { "crew_2b.dds", "crew_2b_tav.dds" }, { CREW_SECOND_TEXTURE("crew_6b"), "crew_6b_tav.dds" } },
    { { "crew_2a.dds", "crew_2a_tav.dds" }, { CREW_SECOND_TEXTURE("crew_7"), "crew_7_tav.dds" } },
    { { "crew_4.dds", "crew_4_tav.dds" }, { CREW_SECOND_TEXTURE("crew_3a"), "crew_3a_tav.dds" } },
};
static const char* const s_joiningCrewmen[3][2] = {
    { "rec_spec_crew_2b.kfm", "rec_spec_crew_7.kfm" },
    { "rec_spec_crew_3b.kfm", "rec_spec_crew_6a.kfm" },
    { "rec_spec_crew_2a.kfm", "rec_spec_crew_4.kfm" },
};
static const char* const s_recruitCrewmen[3] = { "rec_spec_crew_6b.kfm", "rec_spec_crew_Ea.kfm",
                                                 "rec_spec_crew_Sa.kfm" };
static const char* const s_treasureDigCrewmen[5] = { "hidden_treasure_crew_2a.kfm", "hidden_treasure_crew_2b.kfm",
                                                     "hidden_treasure_crew_3a.kfm", "hidden_treasure_crew_4.kfm",
                                                     "hidden_treasure_crew_3b.kfm" };
static const char* const s_lostCityCrewmen[2][4] = {
    { "lost_city_crew_2a.kfm", "plndr_screen_crew_2b.kfm", "lost_city_crew_4.kfm", "lost_city_crew_7.kfm" },
    { "lost_city_crew_3a.kfm", "plndr_screen_crew_3b.kfm", "lost_city_crew_6a.kfm", "lost_city_crew_6b.kfm" },
};
static const char* const s_townSneakCrewmen[3][2] = {
    { "town_sneak_crew_2a.kfm", "town_sneak_crew_3a.kfm" },
    { "town_sneak_crew_2b.kfm", "town_sneak_crew_3b.kfm" },
    { "town_sneak_crew_6a.kfm", "town_sneak_crew_6b.kfm" },
};
static const int LANDING_PARTY_CREWMEN = 8;
static const char* const s_landingPartyCrewmen[LANDING_PARTY_CREWMEN] = {
    "land_party_crew_2a.kfm", "land_party_crew_2b.kfm", "land_party_crew_3a.kfm", "land_party_crew_3b.kfm",
    "land_party_crew_4.kfm", "land_party_crew_6a.kfm", "land_party_crew_6b.kfm", "land_party_crew_7.kfm",
};
static const CrewTextureSwap s_landingPartyTextures[LANDING_PARTY_CREWMEN] = {
    { "crew_2a.dds", "crew_2a_lp.dds" }, { "crew_2b.dds", "crew_2b_lp.dds" }, { "crew_3a.dds", "crew_3a_lp.dds" },
    { "crew_3b.dds", "crew_3b_lp.dds" }, { "crew_4.dds", "crew_4_lp.dds" }, { "crew_6a.dds", "crew_6a_lp.dds" },
    { "crew_6b.dds", "crew_6b_lp.dds" }, { "crew_7.dds", "crew_7_lp.dds" },
};

// The model file of each CrewModelKind CreateCrewModel loads itself (format arguments: the nation letter; the
// foreigner's, his number).
static const char* s_crewModelPaths[CREW_MODEL_ANNOYING_CAPTAIN + 1] = {
    NULL, "barmaid.kfm", "barmaid_duel.kfm", "bartender.kfm", "shipw_e.kfm", NULL, "merchant_%c.kfm", NULL,
    "myster_stran_%1d.kfm", "cpt_grd_%c_tavern.kfm",
};
// The foreigner of a city with CF_SpecialStranger.
static const int FOREIGNER_OF_FLAGGED_CITY = 5;

void LightTavernCharacter(SceneModel* room, int character, SceneModel* model)
{
    NiDynamicEffect* light;
    NiDynamicEffect* crewLight = NULL;
    NiDynamicEffect* secondLight = NULL;
    switch (character) {
    case TSC_CREWMAN:
    case TSC_CAPTAIN:
    case TSC_CREWMAN2:
    case TSC_CREWMAN3:
        secondLight = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_interface05"));
        // fall through
    case TSC_PLAYER:
        light = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_interface04"));
        crewLight = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_crewmen01"));
        break;
    case TSC_BARMAID:
    case TSC_ANNOYING_CAPTAIN:
        light = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_interface02"));
        break;
    case TSC_FOREIGNER:
    case TSC_BOX:
        light = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_interface03"));
        break;
    case TSC_BARTENDER:
        light = static_cast<NiDynamicEffect*>(room->GetRoot()->GetObjectByName("cl_interface01"));
        break;
    default:
        goto shadow;
    }
    if (light != NULL) {
        light->AttachAffectedNode(model->GetRoot());
        light->DetachAffectedNode(g_spActorRoot);
    }
    if (crewLight != NULL) {
        crewLight->AttachAffectedNode(model->GetRoot());
        crewLight->DetachAffectedNode(g_spActorRoot);
    }
    if (secondLight != NULL) {
        secondLight->AttachAffectedNode(model->GetRoot());
        secondLight->DetachAffectedNode(g_spActorRoot);
    }
shadow:
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(room, "shadow_01");
    model->m_shadowPoint = shadowPoint;
    g_bUpdateEffects = 1;
}

// The crewman's texture variant in the tavern's light, or else the model's own tavern texture.
static __forceinline void PutOnTavernTextures(SceneModel* crewman, const CrewTextureSwap& swap, int crew2a, int crew3a,
                                              int crew6a, int crew6b)
{
    if (crew2a != 0) {
        String variant;
        variant.Format("crew_2a_var%1d_tav.dds", crew2a);
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_2a.dds", variant.m_chars);
    } else if (crew3a != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_3a.dds", "crew_3a_var1_tav.dds");
    } else if (crew6a != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_6a.dds", "crew_6a_var1_tav.dds");
    } else if (crew6b != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_6b.dds", "crew_6b_var1_tav.dds");
    } else {
        ReplaceTexture(crewman->GetRoot(), NULL, swap.texture, swap.replacement);
    }
}

static __forceinline SceneModel* NewCrewman(NiNode* parent, const char* path, unsigned int flags)
{
    return new SceneModel(parent, path, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0, flags);
}

SceneModel* CreateCrewmanModel(int kind, int index, unsigned int seed, int* crew2aVariant, int* crew6aVariant,
                               int* crew6bVariant, int nation, NiNode* parent)
{
    SceneModel* crewman = NULL;
    int model = 0;
    bool cutlass = false;
    bool shovel = false;
    // The texture variants: 0 none.
    int crew2a = 0;
    int crew3a = 0;
    int crew6a = 0;
    int crew6b = 0;
    switch (kind) {
    case CREWMAN_DUEL:
        if (index == 0) {
            model = rand() % 4;
            crewman = NewCrewman(parent, s_duelCrewmen[DUEL_CREW_PLAYER][model], SMF_BACKGROUND);
            if (model == 0) {
                if (crew2aVariant != NULL) {
                    *crew2aVariant = rand() % 4;
                }
            } else if (model == 2 && crew6aVariant != NULL) {
                *crew6aVariant = rand() % 2;
            }
        } else if (nation >= NAT_Pirate) {
            index = DUEL_CREW_PIRATE;
            model = rand() % 4;
            crewman = NewCrewman(parent, s_duelCrewmen[DUEL_CREW_PIRATE][model], SMF_BACKGROUND);
            if (model == 2 && crew6bVariant != NULL) {
                *crew6bVariant = rand() % 2;
            }
        } else if (nation == NAT_Spanish) {
            index = DUEL_CREW_SPANISH;
            model = rand() % 2;
            crewman = NewCrewman(parent, s_duelCrewmen[DUEL_CREW_SPANISH][model], SMF_BACKGROUND);
        } else {
            index = DUEL_CREW_OTHER;
            model = rand() % 2;
            crewman = NewCrewman(parent, s_duelCrewmen[DUEL_CREW_OTHER][model], SMF_BACKGROUND);
        }
        break;
    case CREWMAN_TAVERN:
        srand(seed);
        model = rand() % 2;
        crewman = NewCrewman(parent, s_tavernCrewmen[index][model], 0);
        if (index == 0) {
            cutlass = true;
        } else if (index == 1) {
            if (model == 0) {
                crew2a = rand() % 4;
            }
        } else if (index == 2) {
            if (model == 1) {
                crew6a = rand() % 2;
            }
        } else if (index == 3) {
            if (model == 1) {
                crew6b = rand() % 2;
            } else if (model == 0) {
                crew3a = rand() % 2;
            }
        }
#ifdef PIRATES_MODERN
        srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
        srand(GetElapsedTimeMs());
#endif
        break;
    case CREWMAN_PLUNDER_SHIP:
        model = rand() % 4;
        crewman = NewCrewman(parent, s_plunderShipCrewmen[index][model], 0);
        if (index == 0) {
            if (model == 3) {
                crew6b = rand() % 2;
            }
        } else if (index == 1) {
            if (model == 0) {
                crew2a = rand() % 4;
            } else if (model == 3) {
                crew6a = rand() % 2;
            } else if (model == 1) {
                crew3a = rand() % 2;
            }
        }
#ifdef PIRATES_MODERN
        srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
        srand(GetElapsedTimeMs());
#endif
        break;
    case CREWMAN_PLUNDER_TREASURE:
        model = rand() % 4;
        crewman = NewCrewman(parent, s_plunderTreasureCrewmen[index][model], 0);
        if (index == 0) {
            if (model == 3) {
                crew6b = rand() % 2;
            }
        } else if (index == 1) {
            if (model == 0) {
                crew2a = rand() % 4;
            } else if (model == 3) {
                crew6a = rand() % 2;
            } else if (model == 1) {
                crew3a = rand() % 2;
            }
        }
        break;
    case CREWMAN_DIVIDE_PLUNDER:
        model = rand() % 2;
        crewman = NewCrewman(parent, s_dividePlunderCrewmen[index][model], 0);
        if (index == 0) {
            if (model == 1) {
                crew6a = rand() % 2;
            }
        } else if (index == 1) {
            if (model == 1) {
                crew6b = rand() % 2;
            }
        } else if (index == 2) {
            if (model == 0) {
                crew2a = rand() % 4;
            }
        } else if (index == 3) {
            if (model == 1) {
                crew3a = rand() % 2;
            }
        }
        break;
    case CREWMAN_JOINING:
        model = rand() % 2;
        crewman = NewCrewman(parent, s_joiningCrewmen[index][model], 0);
        if (index == 1) {
            if (model == 1) {
                crew6a = rand() % 2;
            }
        } else if (index == 2) {
            if (model == 0) {
                crew2a = rand() % 4;
            }
        }
        cutlass = true;
        break;
    case CREWMAN_RECRUIT:
        crewman = NewCrewman(parent, s_recruitCrewmen[index], 0);
        break;
    case CREWMAN_TREASURE_DIG:
        crewman = NewCrewman(parent, s_treasureDigCrewmen[index], 0);
        if (index == 0) {
            crew2a = rand() % 3;
        } else if (index == 2) {
            crew3a = rand() % 2;
        }
        break;
    case CREWMAN_LOST_CITY:
        model = rand() % 4;
        crewman = NewCrewman(parent, s_lostCityCrewmen[index][model], 0);
        if (index == 0) {
            if (model == 0) {
                crew2a = rand() % 4;
            }
        } else if (index == 1) {
            if (model == 2) {
                crew6a = rand() % 2;
            } else if (model == 3) {
                crew6b = rand() % 2;
            } else if (model == 0) {
                crew3a = rand() % 2;
            }
        }
        break;
    case CREWMAN_TOWN_SNEAK:
        model = rand() % 2;
        crewman = NewCrewman(parent, s_townSneakCrewmen[index][model], 0);
        if (index == 0) {
            if (model == 0) {
                crew2a = rand() % 4;
            } else if (model == 1) {
                crew3a = rand() % 2;
            }
        } else if (index == 2) {
            if (model == 0) {
                crew6a = rand() % 2;
            } else if (model == 1) {
                crew6b = rand() % 2;
            }
        }
        break;
    case CREWMAN_LANDING_PARTY:
        model = rand() % LANDING_PARTY_CREWMEN;
        crewman = NewCrewman(parent, s_landingPartyCrewmen[model], 0);
        shovel = index > 0;
        ReplaceTexture(crewman->GetRoot(), NULL, s_landingPartyTextures[model].texture,
                       s_landingPartyTextures[model].replacement);
        break;
    default:
        goto textures;
    }
    if (crewman != NULL) {
        if (cutlass) {
            AttachNifAtNode(crewman, "bolt_on_right_hand", "crew_cutlass.nif", 1);
        }
        if (shovel) {
            AttachNifAtNode(crewman, "bolt_on_right_hand", "crew_shovel.nif", 1);
        }
    }
textures:
    // In the tavern's light (the tavern and the division of the plunder) a crewman wears its "_tav" textures.
    if (kind == CREWMAN_TAVERN) {
        PutOnTavernTextures(crewman, s_tavernTextures[index][model], crew2a, crew3a, crew6a, crew6b);
        return crewman;
    }
    if (kind == CREWMAN_DIVIDE_PLUNDER) {
        PutOnTavernTextures(crewman, s_dividePlunderTextures[index][model], crew2a, crew3a, crew6a, crew6b);
        return crewman;
    }
    if (crew2a != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_2a.dds",
                       crew2a == 1 ? "crew_2a_var1.dds" : "crew_2a_var2.dds");
    } else if (crew6a != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_6a.dds", "crew_6a_var1.dds");
    } else if (crew6b != 0) {
        ReplaceTexture(crewman->GetRoot(), NULL, "crew_6b.dds", "crew_6b_var1.dds");
    }
    return crewman;
}

SceneModel* CreateGovernorPropsModel(int cityIndex)
{
    const char* looks[3] = { "pln", "attr", "beau" };
    const char* heights[2] = { "short", "tall" };
    int nation = cityIndex != -1 ? g_cityStats[cityIndex].nation : -1;
    if (nation < NAT_Spanish) {
        nation = NAT_Spanish;
    } else if (nation > NAT_Dutch) {
        nation = NAT_Dutch;
    }
    String path;
    path.Format("gov_%s_%s_props.kfm", heights[nation == NAT_English || nation == NAT_Spanish ? 1 : 0],
                looks[g_cities[cityIndex].daughterBeauty & 3]);
    return new SceneModel(path.m_chars, 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
}

SceneModel* CreateGovernorModel(int cityIndex, int nation, const char* texture)
{
#ifdef PIRATES_DC
    if (nation == NAT_Venice && IsDcEnabled(DC_Venice)) {
        SceneModel* venetian = DcCreateVenetianGovernor(cityIndex, texture);
        SimplifyForSlowMachine(venetian->GetRoot());
        return venetian;
    }
#endif
    String path;
    String newTexture;
    String oldTexture;
    switch (nation) {
    case NAT_Spanish: {
        int variant = cityIndex % 3 + 1;
        path.Format("gov_s%1d_govm.kfm", variant);
        oldTexture.Format("gov_s%1d.dds", variant);
        break;
    }
    case NAT_English: {
        int variant = cityIndex % 3 + 1;
        path.Format("gov_e%1d_govm.kfm", variant);
        oldTexture.Format("gov_e%1d.dds", variant);
        break;
    }
    case NAT_French:
        path = "gov_f_govm.kfm";
        newTexture.Format("gov_f_%1d.dds", cityIndex % 3 + 1);
        oldTexture = "gov_f_1.dds";
        break;
    case NAT_Dutch: {
        int variant = cityIndex % 3 + 1;
        path.Format("gov_d%1d_govm.kfm", variant);
        oldTexture.Format("gov_d%1d.dds", variant);
        break;
    }
    }
    SceneModel* governor = new SceneModel(path.m_chars, SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                          MODEL_WHITE, 0, 0, 0, 0);
    if (texture != NULL) {
        ReplaceTexture(governor->GetRoot(), NULL, oldTexture.m_chars, texture);
    } else if (newTexture.Length() != 0) {
        ReplaceTexture(governor->GetRoot(), NULL, oldTexture.m_chars, newTexture.m_chars);
    }
    SimplifyForSlowMachine(governor->GetRoot());
    return governor;
}

SceneModel* CreateMayorModel(int cityIndex, int nation)
{
    int variant = cityIndex % 3 + 1;
    String texture;
    texture.Format("mayo_%c%1d.dds", DcNationLetter("sefd", nation), variant);
    String path;
    SceneModel* mayor;
    switch (nation) {
    case NAT_Spanish:
        path.Format("mayor_s%1d.kfm", variant);
        mayor = new SceneModel(g_spActorRoot, path.m_chars, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        break;
    case NAT_English:
        path.Format("mayor_e.kfm");
        mayor = new SceneModel(g_spActorRoot, path.m_chars, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        ReplaceTexture(mayor->GetRoot(), NULL, "mayo_e1.dds", texture.m_chars);
        break;
    default:
        // The French and Dutch mayors are their governors in a mayor's coat.
        mayor = CreateGovernorModel(cityIndex, nation, texture.m_chars);
        break;
    }
    SimplifyForSlowMachine(mayor->GetRoot());
    return mayor;
}

SceneModel* CreateShipwrightModel(int cityIndex, int nation)
{
    if (nation == NAT_Pirate) {
        SceneModel* shipwright = new SceneModel("shipw_p.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                                MODEL_WHITE, 0, 0, 0, 0);
        if (cityIndex & 1) {
            ReplaceTexture(shipwright->GetRoot(), NULL, "shipw_p_512.dds", "shipw_p_var1.dds");
        }
        return shipwright;
    }
    SceneModel* shipwright = new SceneModel("shipw_e.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                            MODEL_WHITE, 0, 0, 0, 0);
    String texture;
    texture.Format("shipw_%c.dds", DcNationLetter("sefdp", nation));
    ReplaceTexture(shipwright->GetRoot(), NULL, "shipw_e.dds", texture.m_chars);
    return shipwright;
}

SceneModel* CreateButlerModel(int nation)
{
    String path;
    String newTexture;
    String oldTexture;
    switch (nation) {
    case NAT_Spanish:
        path = "butler_s_d_govm.kfm";
        break;
    case NAT_Dutch:
        path = "butler_s_d_govm.kfm";
        newTexture = "butl_d_base.dds";
        oldTexture = "butl_s_base.dds";
        break;
    case NAT_French:
        path = "butler_govm.kfm";
        break;
    case NAT_English:
        path = "butler_govm.kfm";
        newTexture = "butl_e_base.dds";
        oldTexture = "butl_f_base.dds";
        break;
    }
    SceneModel* butler = new SceneModel(path.m_chars, SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                                        0, 0, 0, 0);
    if (newTexture.Length() != 0) {
        ReplaceTexture(butler->GetRoot(), NULL, oldTexture.m_chars, newTexture.m_chars);
    }
    SimplifyForSlowMachine(butler->GetRoot());
    return butler;
}

SceneModel* CreateBartenderModel(int cityIndex, int nation)
{
    String path;
    String texture;
    SceneModel* bartender;
    if (nation != NAT_Pirate) {
        path.Format(s_crewModelPaths[CREW_MODEL_BARTENDER], DcNationLetter("sefdp", nation));
        bartender = new SceneModel(path.m_chars, 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        texture.Format("bartender_%c.dds", DcNationLetter("sefdp", nation));
        ReplaceTexture(bartender->GetRoot(), NULL, "bartender_e.dds", texture.m_chars);
    } else {
        bartender = new SceneModel("bart_p.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        // The pirate haven's bartender is the same one at every visit.
        srand(cityIndex);
        if (rand() % 100 > 50) {
            ReplaceTexture(bartender->GetRoot(), NULL, "bartender_e.dds", "bart_p_var1.dds");
        }
#ifdef PIRATES_MODERN
        srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
        srand(GetElapsedTimeMs());
#endif
    }
    return bartender;
}

SceneModel* CreateCrewModel(int nation, int kind, int city)
{
    if (city != -1) {
        nation = g_cityStats[city].nation;
    }
#ifdef PIRATES_DC
    // Director's Cut: Venice skips the clamp (2004 'char_owner'); the scene tables have its letters.
    bool venice = nation == NAT_Venice && IsDcEnabled(DC_Venice);
    if (venice) {
        if (kind == CREW_MODEL_BUTLER) {
            nation = DC_VENICE_SCENES;
        }
    } else
#endif
#ifdef PIRATES_BUGFIX
    // The table has no entry for the foreigner and the annoying captain (kinds 8 and 9): no pirate model.
    if (kind < CREW_MODEL_KINDS && g_bCrewModelHasPirateNation[kind]) {
#else
    if (g_bCrewModelHasPirateNation[kind]) {
#endif
        if (nation < NAT_Spanish) {
            nation = NAT_Spanish;
        } else if (nation > NAT_Pirate) {
            nation = NAT_Pirate;
        }
    } else {
        if (nation < NAT_Spanish) {
            nation = NAT_Spanish;
        } else if (nation > NAT_Dutch) {
            nation = NAT_Dutch;
        }
    }
    switch (kind) {
    case CREW_MODEL_GOVERNOR:
        return CreateGovernorModel(city, nation, NULL);
    case CREW_MODEL_MAYOR:
        return CreateMayorModel(city, nation);
    case CREW_MODEL_SHIPWRIGHT:
        return CreateShipwrightModel(city, nation);
    case CREW_MODEL_BUTLER:
        return CreateButlerModel(nation);
    case CREW_MODEL_BARTENDER:
        return CreateBartenderModel(city, nation);
    }
    String path;
    if (kind == CREW_MODEL_FOREIGNER) {
        if (city != -1 && (g_cityStats[city].flags & CF_SpecialStranger)) {
            path.Format(s_crewModelPaths[CREW_MODEL_FOREIGNER], FOREIGNER_OF_FLAGGED_CITY);
        } else {
            path.Format(s_crewModelPaths[CREW_MODEL_FOREIGNER], city % 4 + 1);
        }
    } else {
        path.Format(s_crewModelPaths[kind], DcNationLetter("sefdp", nation));
    }
    SceneModel* person = new SceneModel(path.m_chars, SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                                        0, 0, 0, 0);
    String texture;
    switch (kind) {
    case CREW_MODEL_BARMAID:
    case CREW_MODEL_BARMAID_DUEL:
        texture.Format("barmaid_%c.dds", DcNationLetter("sefdp", nation));
        ReplaceTexture(person->GetRoot(), NULL, "barmaid_e.dds", texture.m_chars);
        break;
    case CREW_MODEL_MAYOR:
        texture.Format("mayo_%c%1d.dds", DcNationLetter("sefdp", nation), city % 3 + 1);
        ReplaceTexture(person->GetRoot(), NULL, "governor_french512.dds", texture.m_chars);
        break;
    case CREW_MODEL_MERCHANT:
        if (nation == NAT_Pirate && (city & 1)) {
            ReplaceTexture(person->GetRoot(), NULL, "merch_p_512.dds", "merch_p_var1.dds");
        }
        break;
    }
    SimplifyForSlowMachine(person->GetRoot());
    return person;
}
