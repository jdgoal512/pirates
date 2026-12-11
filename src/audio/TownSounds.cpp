#include "audio/TownSounds.h"
#include "dc/DcVenice.h"

#include <NiCamera.h>

#include "audio/AudioControl.h"
#include "audio/AudioDefines.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"

enum {
    POOR_COLONY_WEALTH = 50,
    TOWN_MUSIC_CUE_COUNT = 5,
};

static const MusicCue s_townMusicCues[TOWN_MUSIC_CUE_COUNT] = {
    { S2D_Carib_Town_Main_Music, SND_Town_Main, true },
    { S2D_Carib_Town_GovMansion_Music, SND_Town_GovMansion, true },
    { S2D_Carib_Town_Tavern_Music, SND_Town_Tavern, true },
    { S2D_Carib_Town_Merchant_Music, SND_Town_Merchant, true },
    { S2D_Carib_Town_Shipwright_Music, SND_Town_Shipwright, true },
};

// The music playing stops at once and the town's music takes its place by the cues.
static __forceinline void SetTownMusicCues() {
    g_audioManager.QueueStopAllMusic(0.0f);
    g_audioManager.QueueMusicCues(s_townMusicCues, TOWN_MUSIC_CUE_COUNT);
}

static __forceinline void FadeOutTownMusic() {
    g_audioManager.QueueStopAllMusic(1.0f);
    g_audioManager.QueueClearMusicCues();
    QueueStopAllMusic(1.0f);
}

static __forceinline bool HasVillageAmbience() {
    return g_townMusicVariant == NAT_Indian || g_townMusicVariant == NAT_Jesuit;
}

void PickTownMusicVariant() {
    const CityStats& stats = g_cityStats[g_lastCityVisited];
    int type = stats.type;
    int variant = stats.nation;
    if (type < CT_PirateHaven && stats.wealthLevel / POOR_COLONY_WEALTH < 1) {
        g_townMusicVariant = variant + TOWN_MUSIC_POOR_COLONY;
#ifdef PIRATES_DC
        g_townMusicVariant = DcTownMusicVariant(g_townMusicVariant, stats.nation);
#endif
        return;
    }
    if (type == CT_Settlement) {
        variant += TOWN_MUSIC_SETTLEMENT;
    }
    g_townMusicVariant = variant;
#ifdef PIRATES_DC
    g_townMusicVariant = DcTownMusicVariant(g_townMusicVariant, stats.nation);
#endif
}

void StartTownSounds(bool keepMusic) {
    PickTownMusicVariant();
    ForgetSound2D(&g_merchantSpeech);
    if (!keepMusic) {
        SetTownMusicCues();
    }
    g_audioManager.PushScene(AS_Carib);
    g_audioManager.AttachListener(true, NiAVObjectPtr(g_spCamera));
    if (HasVillageAmbience()) {
        g_audioManager.QueueSoundGroup(SCAPE_Carib_IndianVillage, -1, &g_townAmbience, -1.0f);
    }
}

void StopTownSounds(bool keepMusic) {
    ReleaseSound2D(&g_merchantSpeech);
    if (HasVillageAmbience()) {
        g_audioManager.StopSoundGroup(true, &g_townAmbience, 1.0f);
    }
    if (!keepMusic) {
        FadeOutTownMusic();
    }
    g_audioManager.PopScene(AS_Carib);
    g_audioManager.AttachListener(true, NULL);
}

void UpdateTownListener() {
    if (g_spCamera != NULL) {
        NiPoint3 direction = g_spCamera->GetWorldDirection();
        NiPoint3 up = g_spCamera->GetWorldUpVector();
        g_audioManager.QueueListenerPosition(g_spCamera->GetWorldTranslate());
        g_audioManager.SetListenerTransform(true, direction, -up);
    }
}

void StartMansionSounds(int governorVariant, int daughterVariant, bool newMusic) {
    g_bWeddingMusicPlaying = false;
    StopTownSounds(true);
    ForgetSound2D(&g_governorSpeech);
    ForgetSound2D(&g_daughterSpeech);
    ForgetSound2D(&g_sceneSpeech);
    if (newMusic) {
        SetTownMusicCues();
        QueuePlayMusic(S2D_Carib_Town_GovMansion_Music, true, 2.0f, true, -1, -1, -1, NULL, g_townMusicVariant);
    }
    g_audioManager.PushScene(AS_Mansion);
    g_audioManager.LoadSoundContext(SC_MansionDau, daughterVariant);
    g_audioManager.LoadSoundContext(SC_MansionGov, governorVariant);
}

void StopMansionSounds(bool stopMusic) {
    StopTownDialogSounds();
    if (stopMusic) {
        FadeOutTownMusic();
    }
    g_audioManager.PopScene(AS_Mansion);
    StartTownSounds(true);
}

void StartTavernSounds(int speechVariant, int strangerVariant, bool newMusic, bool ambience) {
    StopTownSounds(true);
    ForgetSound2D(&g_tavernRecruitsSpeech);
    ForgetSound2D(&g_sceneSpeech);
    if (newMusic) {
        SetTownMusicCues();
        QueuePlayMusic(S2D_Carib_Town_Tavern_Music, true, 2.0f, true, -1, -1, -1, NULL, g_townMusicVariant);
    }
    g_audioManager.PushScene(AS_Tavern);
    g_audioManager.LoadSoundContext(SC_TavernSpeech, speechVariant);
    g_audioManager.LoadSoundContext(SC_TavernStrange, strangerVariant);
    if (ambience) {
        g_audioManager.QueueSoundGroup(SCAPE_Carib_Tavern, -1, &g_townAmbience, -1.0f);
    }
}

void StopTavernSounds(bool stopMusic, bool restartTown) {
    ReleaseSound2D(&g_tavernRecruitsSpeech);
    ReleaseSound2D(&g_sceneSpeech);
    if (stopMusic) {
        FadeOutTownMusic();
    }
    g_audioManager.StopSoundGroup(true, &g_townAmbience, 1.0f);
    g_audioManager.PopScene(AS_Tavern);
    if (restartTown) {
        StartTownSounds(true);
    }
}

void StartIntroTavernSounds() {
    ForgetSound2D(&g_introTavernSound);
    g_audioManager.PushScene(AS_Opening);
    g_audioManager.QueueSoundGroup(SCAPE_Opening, -1, &g_introTavernAmbience, -1.0f);
    g_audioManager.PlayMusic(true, S2D_Carib_Town_Main_Music, 100, 0, 0, true, 1.0f, false, NULL, NAT_Pirate);
}

void StopIntroTavernSounds() {
    ReleaseSound2D(&g_introTavernSound);
    g_audioManager.StopSoundGroup(true, &g_introTavernAmbience, 1.0f);
    QueueStopAllMusic(1.0f);
    g_audioManager.PopScene(AS_Opening);
}
