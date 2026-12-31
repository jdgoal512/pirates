#include "audio/Sound.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioDriver.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "audio/AudioScripts.h"
#endif
#include "audio/AudioSystem.h"
#include "audio/SharedSoundData.h"
#include "core/MathUtil.h"
#include "game/GameGlobals.h"

#ifdef PIRATES_MODERN
#include <atomic>

// The last position Sound2D::Update wrote to m_startPosition (high half) and when, on ReportedPositionClock (low
// half): one word, so GetReportedPositionNowMs on the game's thread never reads one update's position with another's
// time.
static std::atomic<unsigned long long> s_reportedPosition;

// The clock in steps of 10 microseconds (it wraps after 11.9 hours; only differences of up to the hold are used), so
// the position runs on between reads by fractions of a ms (whole ms held the dancers' poses above 1000 frames a
// second).
static const double REPORTED_POSITION_CLOCK_STEPS_PER_MS = 100.0;

static unsigned int ReportedPositionClock() {
    static LARGE_INTEGER s_frequency;
    if (s_frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&s_frequency);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (unsigned int)(now.QuadPart / s_frequency.QuadPart * 100000 +
                          now.QuadPart % s_frequency.QuadPart * 100000 / s_frequency.QuadPart);
}

// Miles 9.x streams through a ring of 8 chunks and gives the position as the offset in the chunk playing plus that
// chunk's start in the file. A chunk played to its end is refilled at once, its start with it, but stays the one
// playing until the next mix: a read in between is a whole ring (about a second) ahead, and the next is right again.
// A read this far ahead of where the sound should be is not believed until the reads have said so for a while (a real
// move ahead).
static const double POSITION_JUMP_MS = 200.0;
static const double POSITION_JUMP_BELIEVED_MS = 250.0;
static const double POSITION_READ_GAP_MS = 100.0;  // no reads for longer (paused, another sound): nothing to expect

// The position to report for one just read. The audio thread's only.
static int CheckReportedPosition(int position, unsigned int clock) {
    static double s_expectedMs;
    static unsigned int s_readClock;
    static double s_jumpedMs;
    double elapsedMs = (unsigned int)(clock - s_readClock) / REPORTED_POSITION_CLOCK_STEPS_PER_MS;
    s_readClock = clock;
    s_expectedMs += elapsedMs;
    if (elapsedMs < POSITION_READ_GAP_MS && position > s_expectedMs + POSITION_JUMP_MS) {
        s_jumpedMs += elapsedMs;
        if (s_jumpedMs < POSITION_JUMP_BELIEVED_MS) {
            return (int)s_expectedMs;
        }
    }
    s_jumpedMs = 0.0;
    s_expectedMs = position;
    return position;
}
#endif

bool MusicPlayer::StopAll() {
    if (IsLive(&m_current)) {
        if (m_current.sound != NULL) {
            m_current.sound->Stop(true);
        }
        m_current.Reset();
    }
    if (IsLive(&m_next)) {
        if (m_next.sound != NULL) {
            m_next.sound->Stop(true);
        }
        m_next.Reset();
    }
    return true;
}

void MusicPlayer::Update() {
    float now = GetAudioSystem().GetTime();
    if (m_taperVolume != m_volume && m_taperEnd != 0.0f) {
        float remaining = m_taperEnd - now;
        if (m_taperEnd > now && remaining <= 1.0f) {
            if (remaining != 0.0f) {
                SetVolumeScale((1.0f - remaining) * (m_volume - m_taperVolume) + m_taperVolume);
            }
        } else if (m_taperEnd < now) {
            SetVolumeScale(m_volume);
            m_taperEnd = 0.0f;
        }
    }
}

bool MusicPlayer::Play(int script, float volume, float pan, int pitch, bool loop, float fadeTime, bool fullFadeOut,
                       Sound2D** handle, int variant, bool prepare, bool reportStart) {
    Script2D* row = &g_audioSystem.m_scripts2D[script];
    if (m_current.soundId == row->soundId && variant == m_current.variant) {
        if (handle != NULL) {
            *handle = m_current.sound;
        }
        if (volume != -1.0f) {
            SetVolume(volume);
            return true;
        }
        SetVolume((RandomBelow(&g_audioRandomSeed, row->maxVolume - row->minVolume) + row->minVolume) * 0.01f);
        return true;
    }
    if (volume == -1.0f) {
        volume = (row->minVolume + RandomBelow(&g_audioRandomSeed, row->maxVolume - row->minVolume)) * 0.01f;
    }
    float fadeIn;
    if (fullFadeOut) {
        fadeIn = fadeTime * 0.5f;
    } else {
        fadeIn = fadeTime * 0.33f;
        fadeTime -= fadeIn;
    }
    if (IsLive(&m_next)) {
        if (m_next.sound != NULL) {
            m_next.sound->Stop(true);
        }
        m_next.Reset();
    }
    m_next = m_current;
    if (IsLive(&m_next)) {
        bool keepPosition = false;
        if (CanCrossFade()) {
            int cue = FindCue(row->soundId);
            if (cue == -1) {
                keepPosition = false;
            } else {
                keepPosition = m_cues[cue].keepPosition;
            }
        }
        m_current.sound = g_audioSystem.PlayScript2D(script, reportStart, true, 0.0f, pan, pitch, variant, prepare);
        m_current.soundId = row->soundId;
        m_current.variant = variant;
        if (m_current.sound == NULL) {
            m_current = m_next;
            if (m_next.sound != NULL) {
                m_next.sound->Stop(true);
            }
            m_next.Reset();
            return false;
        }
        if (keepPosition) {
            S32 total;
            S32 position;
            AIL_stream_ms_position(g_audioSystem.m_driver->m_streams[m_next.sound->GetStream()].handle, &total,
                                   &position);
            m_current.sound->SetPosition(position % total);
            m_current.sound->ServiceStream();
            m_positionCarried = true;
        }
        if (m_current.sound != NULL && m_current.sound->GetSoundId() == m_current.soundId && loop) {
            m_current.sound->SetLoop(true, -1);
        }
        m_next.sound->FadeOut(fadeTime, GetAudioSystem().GetTime(), 0.0f, -1.0f);
        m_current.sound->FadeIn(fadeIn, GetAudioSystem().GetTime(), 0.0f, volume);
    } else {
        m_current.sound = g_audioSystem.PlayScript2D(script, reportStart, true, volume, pan, pitch, variant, prepare);
        m_current.soundId = row->soundId;
        m_current.variant = variant;
        if (m_current.sound != NULL && m_current.sound->GetSoundId() == m_current.soundId && loop) {
            m_current.sound->SetLoop(true, -1);
        }
    }
    if (m_current.sound != NULL && m_current.sound->GetSoundId() == m_current.soundId) {
        if (handle != NULL) {
            *handle = m_current.sound;
        }
        return true;
    }
    if (handle != NULL) {
        *handle = NULL;
    }
    return false;
}

bool MusicPlayer::Stop(float fadeTime) {
    if (IsLive(&m_next)) {
        if (!(fadeTime > 0.0f)) {
            if (m_next.sound != NULL) {
                m_next.sound->Stop(true);
            }
            m_next.Reset();
        }
    } else {
        m_next.Reset();
    }
    if (IsLive(&m_current)) {
        if (fadeTime > 0.0f) {
            m_current.sound->FadeOut(fadeTime, GetAudioSystem().GetTime(), 0.0f, -1.0f);
            return true;
        }
        if (m_current.sound != NULL) {
            m_current.sound->Stop(true);
        }
    }
    m_current.Reset();
    return true;
}

void MusicPlayer::StopSound(int soundId, float fadeTime) {
    if (IsLive(&m_next) && m_next.soundId == soundId) {
        if (m_next.sound != NULL) {
            m_next.sound->Stop(true);
        }
        m_next.Reset();
    }
    if (IsLive(&m_current) && m_current.soundId == soundId) {
        Stop(fadeTime);
    }
    m_positionCarried = false;
}

bool MusicPlayer::IsPlaying() {
    if (IsLive(&m_current) && (m_current.sound->IsPlaying() || m_current.sound->IsPaused())) {
        return true;
    }
    if (IsLive(&m_next)) {
        return m_next.sound->IsPlaying() || m_next.sound->IsPaused();
    }
    return false;
}

bool MusicPlayer::CanCrossFade() {
    if (IsLive(&m_current) && IsLive(&m_next)) {
        if (FindCue(m_current.sound->GetSoundId()) == -1) {
            return false;
        }
        return FindCue(m_next.sound->GetSoundId()) != -1;
    }
    return false;
}

int MusicPlayer::FindCue(int soundId) {
    if (m_cues != NULL) {
        for (int i = 0; i < m_cueCount; i++) {
            if (m_cues[i].soundId == soundId) {
                return i;
            }
        }
    }
    return -1;
}

void MusicPlayer::SetVolumeScale(float scale) {
    if (IsLive(&m_current)) {
        m_current.sound->SetVolumeScale(scale);
    }
    if (IsLive(&m_next)) {
        m_next.sound->SetVolumeScale(scale);
    }
}

void MusicPlayer::SetVolume(float volume) {
    if (volume <= 0.0f) {
        return;
    }
    if (volume < 0.0f) {
        m_volume = 0.0f;
    } else if (volume > 1.0f) {
        m_volume = 1.0f;
    } else {
        m_volume = volume;
    }
    SetVolumeScale(m_volume);
}

void MusicPlayer::TaperFor(float seconds) {
    float now = GetAudioSystem().GetTime();
    float end = seconds + now;
    if (end > m_taperEnd) {
        m_taperEnd = end + 1.0f;
    }
    if (now < m_taperEnd) {
        SetVolumeScale(m_taperVolume);
    }
}

bool SoundScapeInstance::Reset() {
    for (int i = 0; i < SOUNDSCAPE_SCRIPT_COUNT; i++) {
        scripts[i] = -1;
    }
    position.x = -1.0f;
    position.y = -1.0f;
    sound = NULL;
    startNext = false;
    scriptType = SCRIPT_None;
    position.z = -1.0f;
    active = false;
    return true;
}

void SoundScapeInstance::Update() {
    if (!active || !startNext) {
        return;
    }
    startNext = false;
    int next = FirstScript();
    if (next != -1) {
        PlayScript(scriptType, scripts[next], position);
    }
}

bool SoundScapeInstance::PlayScript(int type, int script, NiPoint3 at) {
    if (type == SCRIPT_2D) {
        sound = g_audioSystem.PlayScript2D(script, false, false, -1.0f, -1.0f, -1, -1, false);
        return true;
    }
    if (type == SCRIPT_3D) {
        sound = g_audioSystem.PlayScript3D(script, false, NULL, at, -1.0f, -1, -1.0f, -1.0f, -1);
        return true;
    }
    return false;
}

bool SoundScapeSet::Reset() {
    for (int i = 0; i < SOUNDSCAPE_INSTANCE_COUNT; i++) {
        instances[i].Reset();
    }
    return true;
}

void SoundScapeSet::Clear() {
    for (int i = 0; i < SOUNDSCAPE_INSTANCE_COUNT; i++) {
        instances[i].Reset();
    }
}

bool AudioError(const char* format, ...) {
    char text[512];
    if (format != NULL) {
        va_list args;
        va_start(args, format);
        _vsnprintf(text, sizeof(text), format, args);
#ifdef PIRATES_BUGFIX
        // The text is a message, not a format: a '%' in a file name would make AudioReport read past its arguments.
        AudioReport("%s", text);
#else
        AudioReport(text);
#endif
        return false;
    }
    text[0] = '\0';
    AudioReport(text);
    return false;
}

void AudioReport(const char* format, ...) {
    char text[512];
    if (format == NULL) {
        text[0] = '\0';
    } else {
        va_list args;
        va_start(args, format);
        _vsnprintf(text, sizeof(text), format, args);
    }
    g_audioLog.push_back(std::string(text));
    if (g_audioLog.size() > 1000) {
        g_audioLog.pop_front();
    }
}

AudioListener::AudioListener() {
    m_params.Reset();
}

AudioListener::~AudioListener() {
    Shutdown();
}

bool AudioListener::Init(const AudioListenerParams* params) {
    m_params.position = params->position;
    m_params.front = params->front;
    m_params.up = params->up;
    m_params.node = params->node;
    return g_audioSystem.m_driver->InitListener();
}

void AudioListener::Shutdown() {
    g_audioSystem.m_driver->ShutdownListener();
    m_params.Reset();
}

void AudioListener::SetNode(NiAVObjectPtr spNode) {
    m_params.node = spNode;
}

NiAVObjectPtr AudioListener::GetNode() {
    return m_params.node;
}

void AudioListener::Update() {
    NiAVObject* node = m_params.node;
    if (node != NULL) {
        const NiMatrix3& rotate = node->GetWorldRotate();
        NiPoint3 front;
        NiPoint3 up;
        rotate.GetCol(0, front);
        rotate.GetCol(1, up);
        SetPosition(node->GetWorldTranslate());
        SetTransform(front, -up);
    }
}

bool AudioListener::Set(const AudioListenerParams* params) {
    SetPosition(params->position);
    SetTransform(params->front, params->up);
    return true;
}

void AudioListener::Get(AudioListenerParams* params) {
    params->position = m_params.position;
    params->front = m_params.front;
    params->up = m_params.up;
}

bool AudioListener::SetPosition(const NiPoint3& position) {
    if (m_params.position != position) {
        m_params.position = position;
        g_audioSystem.m_driver->SetListenerPosition(position.x, position.y, position.z);
    }
    return true;
}

void AudioListener::GetPosition(NiPoint3* position) {
    *position = m_params.position;
}

bool AudioListener::SetTransform(const NiPoint3& front, const NiPoint3& up) {
    m_params.front = front;
    m_params.up = up;
    g_audioSystem.m_driver->SetListenerOrientation(m_params.front.x, m_params.front.y, m_params.front.z, up.x, up.y,
                                                    up.z);
    return true;
}

void AudioListener::GetTransform(NiPoint3* front, NiPoint3* up) {
    *front = m_params.front;
    *up = m_params.up;
}

float SoundFade::Update(float time) {
    if (state == SFS_None || state == SFS_InDone || state == SFS_OutDone) {
        return -1.0f;
    }
    float elapsed = time - start - paused;
    if (elapsed < 0.0f) {
        if (sound != NULL && state == SFS_In && !sound->IsPaused()) {
            sound->Pause();
            sound->ServiceStream();
        }
        return from;
    }
    if (sound != NULL && state == SFS_In && !sound->IsPaused()) {
        sound->Play();
    }
    if (duration > elapsed) {
        current = (to - from) * (elapsed / duration) + from;
        return current;
    }
    state = (state == SFS_Out) + 1;
    return to;
}

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
// The headphone audio's ambience beds (macOS): 2D scripts of constant sound around the listener (wind, waves, rain, a
// room's tone) that a spatial back end renders as a bed turning with the head, instead of in the head. One-shots (the
// rumble's RumbleAmb) and anything the music path plays (Sound2D::SetHeadphoneDry) stay on the stereo bypass.
static const int s_ambienceScripts[] = {
    S2D_Sailing_SmoothWind,   S2D_Duel_SSWindRampart, S2D_Sailing_OceanWaves, S2D_Sailing_BeachWaves,
    S2D_Sailing_WindStream,   S2D_Sailing_RainStorm,  S2D_Sailing_Rumble,     S2D_Duel_ShipDuelSFXBed,
    S2D_Duel_DuelCourtAmb,    S2D_Duel_DuelTavernAmb, S2D_LandBattle_AmbientBed, S2D_Tavern_TavernAmbBed,
};

// How much of a 2D sound goes to the scene's reverb, as a multiplier of the scene's amount (AudioManager.cpp): wet 1.0,
// light 0.4, and the dance's few at the weights of its table. A sound not here is dry. The first row that holds the
// script wins, so a single script is listed before the range it lies in. The tables of the 3D scripts are in
// Sound3D.cpp. Everything the music path plays is dry whatever it is here (SetHeadphoneDry).
static const float REVERB_WET = 1.0f;
static const float REVERB_LIGHT = 0.4f;

struct ScriptReverb {
    int first;  // eScript2D
    int last;
    float send;
};

static const ScriptReverb s_reverb2DScripts[] = {
    // The dance: the baton wet, the daughter's cheers and sighs half, the tuning and the outros a third. The tuning and
    // the outro rows are dead: the music path plays them and forces them dry (SetHeadphoneDry), kept at the dance's
    // weights in case that changes. The stumble footsteps (FootHard, FootNorm, FootSoft, FootSlide) were decided dry.
    {S2D_Dance_ConductBaton, S2D_Dance_ConductBaton, REVERB_WET},
    {S2D_Dance_FemaleNeg1, S2D_Dance_FemalePos3, 0.5f},
    {S2D_Dance_Tuning, S2D_Dance_Tuning, 0.33f},
    {S2D_Dance_DanceOutroGood, S2D_Dance_DanceOutroPoor, 0.33f},
    // The cannon salute (also played at sea, where the scene has no room).
    {S2D_Carib_ECannon, S2D_Carib_ECannon, REVERB_WET},
    {S2D_Sailing_ECannon, S2D_Sailing_ECannon, REVERB_WET},
    // The merchant's and shipwright's foley.
    {S2D_Carib_MShipBagCatch, S2D_Carib_MShipPencil3, REVERB_LIGHT},
    {S2D_Carib_MShipSWRepair, S2D_Carib_MShipSWUpgrade, REVERB_LIGHT},
    {S2D_Carib_MShipMerchFarsight, S2D_Carib_MShipMerchFarsight, REVERB_WET},
    {S2D_Carib_MShipMerchPCGives, S2D_Carib_MShipMerchPCRecvs, REVERB_WET},
    // The shops' room tones: light, and ordinary stereo (not in the bed list).
    {S2D_Carib_MerchantAmbBed, S2D_Carib_ShipwrightAmbBed, REVERB_LIGHT},
    // Decided dry (no row): the interface sounds (S2D_Generic_ IF*, PriceUp, Boing, Pencil), ShipBell, CoinLoop,
    // CoinsEnd, the fame sting, the Caribbean leaders' speeches (Chief, Monk, HavenMustache, HavenKnife), the opening
    // narration (OpenBart, OpenPC, OpenPoints, OpenChoice) and the dance stumble footsteps.
    // The courtyard and tavern duels: the room tones and the stage cues wet, the cheers and the ship's bed light.
    {S2D_Duel_TavDuelUpstairs, S2D_Duel_TavDuelEnemyFallsAlt, REVERB_WET},
    {S2D_Duel_ShipDuelSFXBed, S2D_Duel_ShipDuelSFXBed, REVERB_LIGHT},
    {S2D_Duel_CheerPirates, S2D_Duel_CheerSoldiers, REVERB_LIGHT},
    {S2D_Duel_DuelCourtAmb, S2D_Duel_DuelTavernAmb, REVERB_WET},
    {S2D_LandBattle_AmbientBed, S2D_LandBattle_AmbientBed, REVERB_LIGHT},
    // The governor's mansion: its foley wet, the voices light (his and the daughter's speech, the player's).
    {S2D_Mansion_GovPCButtVox, S2D_Mansion_GovPCButtVox, REVERB_LIGHT},
    {S2D_Mansion_GovBodyFallBut, S2D_Mansion_GovSwordOut, REVERB_WET},
    {S2D_Mansion_PCButtVox, S2D_MansionGov_GovWelcome, REVERB_LIGHT},
    // The tavern: the room tone and the foley (boots, hands, coins, maps, chairs, steps) wet, the speech light.
    {S2D_TavSpeech_TavBarmAdmire, S2D_Tavern_TavPCAYes, REVERB_LIGHT},
    {S2D_Tavern_TavBootRug1, S2D_Tavern_TavChair4, REVERB_WET},
    {S2D_Tavern_TavernAmbBed, S2D_Tavern_TavernAmbBed, REVERB_WET},
    {S2D_Tavern_Tav_CrewAccept, S2D_Tavern_Tav_CrewGreet, REVERB_LIGHT},
    {S2D_Tavern_PCFoot3, S2D_Tavern_GalFoot, REVERB_WET},
};

static float Reverb2DFor(int script) {
    for (const ScriptReverb& row : s_reverb2DScripts) {
        if (script >= row.first && script <= row.last) {
            return row.send;
        }
    }
    return 0.0f;
}

static bool IsAmbienceBed(int script) {
    for (int bed : s_ambienceScripts) {
        if (bed == script) {
            return true;
        }
    }
    return false;
}
#endif

Sound2D::~Sound2D() {
    Clear();
}

bool Sound2D::OpenSample(bool isMp3) {
    if (!GetAudioSystem().IsInitialised()) {
        return false;
    }
    if (m_data->GetData(m_params.variant) == NULL) {
        return false;
    }
    m_sample = g_audioSystem.m_driver->Open(AVT_Sample, m_data->GetData(m_params.variant),
                                            m_data->GetDataSize(m_params.variant), isMp3);
    return m_sample != -1;
}

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
void Sound2D::ApplyHeadphoneRouting() {
    if (g_headphoneAudio == HEADPHONE_AUDIO_Off || m_params.script == NULL) {
        return;
    }
    bool bed = !m_headphoneDry && IsAmbienceBed(m_params.script->id);
    float send = m_headphoneDry ? 0.0f : Reverb2DFor(m_params.script->id);
    g_audioSystem.m_driver->SetAmbience2D(GetDriverType(), GetDriverHandle(), bed);
    g_audioSystem.m_driver->SetReverbSend(GetDriverType(), GetDriverHandle(), send);
}

void Sound2D::SetHeadphoneDry() {
    m_headphoneDry = true;
    if (m_initialised) {
        ApplyHeadphoneRouting();
    }
}
#endif

void Sound2D::Update(float elapsed) {
    if (IsPaused()) {
        return;
    }
    if (m_params.reportStart) {
        if (m_params.streamed) {
            AIL_stream_ms_position(g_audioSystem.m_driver->m_streams[m_stream].handle, NULL, &m_params.position);
        } else {
            AIL_sample_ms_position(g_audioSystem.m_driver->GetSample(m_sample), NULL, &m_params.position);
        }
#ifdef PIRATES_MODERN
        unsigned int clock = ReportedPositionClock();
        if (m_params.streamed) {
            m_params.position = CheckReportedPosition(m_params.position, clock);
        }
#endif
        g_audioSystem.m_startPosition = m_params.position;
#ifdef PIRATES_MODERN
        s_reportedPosition.store(((unsigned long long)(unsigned int)m_params.position << 32) | clock,
                                 std::memory_order_release);
#endif
    }
    UpdateDelay();
    UpdateVolume();
}

#ifdef PIRATES_MODERN
double GetReportedPositionNowMs() {
    unsigned long long reported = s_reportedPosition.load(std::memory_order_acquire);
    int position = (int)(unsigned int)(reported >> 32);
    if (position < 0 || position != g_audioSystem.m_startPosition) {
        return g_audioSystem.m_startPosition;
    }
    double sinceMs =
        (unsigned int)(ReportedPositionClock() - (unsigned int)reported) / REPORTED_POSITION_CLOCK_STEPS_PER_MS;
    return position + (sinceMs < REPORTED_POSITION_HOLD_MS ? sinceMs : REPORTED_POSITION_HOLD_MS);
}

int GetDigitalOutputLatencyMs() {
    if (g_audioSystem.m_driver == NULL || g_audioSystem.m_driver->m_digitalDriver == NULL) {
        return 0;
    }
    // MSS 9.3's AIL_digital_latency divides by a fragment count it reads back from the driver, and on some driver
    // states that reads as zero -- the fault lands inside the DLL before a beat plays (the dance crashed at setup on
    // .16, 2026-12-29). The house already knows the buffering it asked for rather than needing to ask: Init sets
    // DIG_DS_MIX_FRAGMENT_CNT to 6 (audio/AudioDriver.cpp), each fragment rounded up to 256 sample frames at the
    // game's fixed 22050 Hz -- about 70 ms, the model the fragment-count workaround there relies on. The dance
    // judges steps against a constant offset, which is all it needs; g_danceAudioOffsetMs tunes it if it feels off.
    return 6 * 256 * 1000 / 22050;
}
#endif

bool Sound2D::SetParams(const void* params) {
    if (m_hasParams) {
        return AudioError("Sound object is already initialized");
    }
    m_params = *static_cast<const Sound2DParams*>(params);
    m_hasParams = true;
    return true;
}

void Sound2D::Clear() {
    Shutdown();
    m_sample = -1;
    m_stream = -1;
    m_hasParams = false;
    m_data = NULL;
    m_params.Reset();
    m_paused = false;
    m_playing = false;
    m_playTime = 0.0f;
    m_initialised = false;
}

void Sound2D::Destroy() {
    if (IsInitialised()) {
        Clear();
        g_sound2DPool.Release(this);
    }
}

bool Sound2D::Init(const char* name) {
    if (!GetAudioSystem().IsInitialised()) {
        return false;
    }
    if (IsInitialised()) {
        return true;
    }
    return Open(name);
}

bool Sound2D::Open(const char* name) {
    char fileName[MAX_PATH];
    if (g_audioSystem.m_stats.m_useAltVoiceLimit) {
        if (g_audioSystem.m_stats.m_count2D + g_audioSystem.m_stats.m_streams >=
            g_audioSystem.m_settings.m_altVoiceLimit) {
            g_audioSystem.StealVoice2D(this);
        }
    } else if (g_audioSystem.m_stats.m_count2D + g_audioSystem.m_stats.m_streams >=
               g_audioSystem.m_settings.m_voiceLimit) {
        g_audioSystem.StealVoice2D(this);
    }
    if (name == NULL) {
        strcpy(fileName, g_audioSystem.GetSoundDefine(m_params.soundId)->filename);
    } else {
        strcpy(fileName, name);
    }
    if (m_params.variant == -2) {
        m_params.variant = RandomBelow(&g_audioRandomSeed, CountSoundVariants(fileName));
    } else if (m_params.variant == -1) {
        m_params.variant = 0;
    }
    m_data = g_audioSystem.AcquireSoundData(m_params.soundId, &m_params.variant);
    if (m_data == NULL) {
        return false;
    }
    if (m_data->IsStreamed()) {
        m_stream = m_data->m_stream;
        m_params.streamed = true;
    } else {
        m_params.streamed = false;
    }
    bool isMp3 = false;
    if (_strnicmp(fileName + strlen(fileName) - 4, ".mp3", 4) == 0) {
        isMp3 = true;
    }
    if (!m_params.streamed && !OpenSample(isMp3)) {
        return false;
    }
    g_audioSystem.m_driver->GetPlaybackRate(GetDriverType(), GetDriverHandle(), &m_params.settings.baseRate);
    g_audioSystem.AddSound2D(this);
    ApplyScript();
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    m_headphoneDry = false;
    ApplyHeadphoneRouting();
#endif
    // The driver starts at volume 0; Update applies the volume.
    float volume = m_params.settings.volume;
    SetVolume(0.0f, false);
    m_params.settings.volume = volume;
    SetPitch(m_params.settings.pitch);
    m_initialised = true;
    return true;
}

bool Sound2D::Shutdown() {
    if (!GetAudioSystem().IsInitialised() || !m_initialised) {
        return false;
    }
    g_audioSystem.m_driver->Close(GetDriverType(), GetDriverHandle());
    g_audioSystem.ReleaseSoundData(m_params.soundId, m_data);
    m_sample = -1;
    m_stream = -1;
    m_data = NULL;
    m_params.soundId = -1;
    g_audioSystem.RemoveSound2D(this);
    m_initialised = false;
    return true;
}

bool Sound2D::Play() {
    m_playTime = GetAudioSystem().GetTime();
    if (IsPaused()) {
        g_audioSystem.m_driver->SetPaused(GetDriverType(), GetDriverHandle(), false);
        m_paused = false;
        m_playing = true;
        return true;
    }
    if (!IsInitialised()) {
        return Init(NULL);
    }
    if (m_data == NULL) {
        return AudioError("Cannot play sound, buffer and/or handle is NULL.");
    }
    if (!IsPlaying()) {
        if (m_params.loopCount != 0) {
            SetLoop(true, m_params.loopCount);
        }
        g_audioSystem.m_driver->Play(GetDriverType(), GetDriverHandle());
        m_paused = false;
        m_playing = true;
    }
    return true;
}

bool Sound2D::Halt() {
    if (IsPlaying() || IsPaused()) {
        if (m_data == NULL) {
            return AudioError("Cannot play sound, buffer and/or handle is NULL.");
        }
        g_audioSystem.m_driver->Pause(GetDriverType(), GetDriverHandle());
    }
    return true;
}

bool Sound2D::Pause() {
    if (!GetAudioSystem().IsInitialised() || !IsPlaying() || IsPaused()) {
        return false;
    }
    g_audioSystem.m_driver->SetPaused(GetDriverType(), GetDriverHandle(), true);
    m_paused = true;
    m_playing = false;
    return true;
}

bool Sound2D::ServiceStream() {
    if (m_params.streamed) {
        return g_audioSystem.m_driver->ServiceStream(AVT_Stream, m_stream);
    }
    return false;
}

bool Sound2D::Restart() {
    if (!GetAudioSystem().IsInitialised()) {
        return false;
    }
    g_audioSystem.m_driver->Restart(GetDriverType(), GetDriverHandle());
    m_paused = false;
    m_playing = true;
    return true;
}

void Sound2D::Stop(bool finished) {
    m_params.finished = finished;
    if (finished && m_params.streamed && m_data != NULL) {
        m_data->Release();
        m_data->m_memory.unloadPending = true;
    }
}

void Sound2D::OnEnd() {
    m_playing = false;
    m_params.endTime = GetAudioSystem().GetTime();
    if (!IsFinished() && (m_params.script == NULL || !m_params.script->looping)) {
        Stop(true);
    }
}

bool Sound2D::IsPlaying() {
    if ((!m_params.streamed && m_data != NULL && m_data->GetData(m_params.variant) != NULL && m_playing) ||
        (m_params.streamed && m_playing)) {
        return true;
    }
    return false;
}

bool Sound2D::IsPaused() {
    return m_paused;
}

bool Sound2D::SetLoop(bool loop, int count) {
    int loops = count;
    if (!loop || count == 0) {
        loops = 1;
    } else if (count == -1) {
        loops = 0;
    }
    m_params.loopCount = count;
    return g_audioSystem.m_driver->SetLoopCount(GetDriverType(), GetDriverHandle(), loops);
}

bool Sound2D::GetParams(void* params) {
    *static_cast<Sound2DParams*>(params) = m_params;
    return true;
}

bool Sound2D::SetSettings(const void* settings) {
    const Sound2DSettings* from = static_cast<const Sound2DSettings*>(settings);
    SetVolume(from->volume, false);
    SetPan(from->pan);
    SetPitch(from->pitch);
    return true;
}

bool Sound2D::GetSettings(void* settings) {
    *static_cast<Sound2DSettings*>(settings) = m_params.settings;
    return true;
}

DWORD Sound2D::GetDataSize() {
    if (m_data == NULL) {
        return 0;
    }
    return m_data->GetDataSize(m_params.variant);
}

bool Sound2D::SetVolume(float volume, bool fix) {
    if (fix) {
        m_params.flags |= SPF_Volume;
    }
    if (volume < 0.0f) {
        m_params.settings.volume = 0.0f;
    } else if (volume > 1.0f) {
        m_params.settings.volume = 1.0f;
    } else {
        m_params.settings.volume = volume;
    }
    UpdateVolume();
    return true;
}

bool Sound2D::GetVolume(float* volume) {
    *volume = m_params.settings.volume;
    return true;
}

float Sound2D::GetMixVolume() {
    float volume = m_params.settings.volumeScale * m_params.settings.volume;
    if (m_params.script != NULL) {
        int channel = m_params.script->soundType;
        if (channel >= 0 && channel < g_audioSystem.m_channelCount) {
            VolumeChannel* level = &g_audioSystem.m_channels[channel];
            if (level != NULL) {
                return volume * level->GetVolume();
            }
        }
    }
    return volume * 1.0f;
}

void Sound2D::UpdateVolume() {
    g_audioSystem.m_driver->SetVolume(GetDriverType(), GetDriverHandle(), GetMixVolume(), m_params.volumeFlag);
}

bool Sound2D::SetPan(float pan) {
    if (pan < 0.0f) {
        m_params.settings.pan = 0.0f;
    } else if (pan > 1.0f) {
        m_params.settings.pan = 1.0f;
    } else {
        m_params.settings.pan = pan;
    }
    // The system volume is read and not used.
    float volume;
    GetAudioSystem().GetVolume(&volume);
    g_audioSystem.m_driver->SetPan(GetDriverType(), GetDriverHandle(), m_params.settings.pan, false);
    return true;
}

bool Sound2D::GetPan(float* pan) {
    *pan = m_params.settings.pan;
    return true;
}

bool Sound2D::SetLocation(NiPoint3 position) {
    g_audioSystem.m_driver->SetPosition3D(GetDriverType(), GetDriverHandle(), position);
    return true;
}

void Sound2D::SetScript2D(Script2D* script) {
    m_params.script = script;
}

Script2D* Sound2D::GetScript2D() {
    return m_params.script;
}

void Sound2D::ApplyScript() {
    if (m_params.script != NULL) {
        RandomizeVolume();
        RandomizePitch();
        RandomizePan();
    }
}

void Sound2D::UpdateDelay() {
    if (m_params.script == NULL || IsFinished()) {
        return;
    }
    if (m_params.endTime != 0.0f) {
        g_audioSystem.m_driver->Close(GetDriverType(), GetDriverHandle());
        m_params.variant = RandomBelow(&g_audioRandomSeed, m_data->m_memory.variantCount);
        if (m_params.streamed) {
            m_stream = g_audioSystem.m_driver->Open(AVT_Stream, m_data->GetData(m_params.variant),
                                                    m_data->GetDataSize(m_params.variant), false);
        } else {
            m_sample = g_audioSystem.m_driver->Open(AVT_Sample, m_data->GetData(m_params.variant),
                                                    m_data->GetDataSize(m_params.variant), false);
        }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        // The loaded voice starts with no bed mark and no send.
        ApplyHeadphoneRouting();
#endif
        Script2D* script = m_params.script;
        if (script->maxTimeDelay != -1 && script->minTimeDelay != -1) {
            m_params.nextPlayTime =
                ((float)RandomBelow(&g_audioRandomSeed, script->maxTimeDelay - script->minTimeDelay) +
                 script->minTimeDelay) * 0.001f + m_params.endTime;
            ApplyScript();
        } else {
            m_params.nextPlayTime = m_params.endTime;
        }
#ifdef PIRATES_MODERN
        // Miles 9.x's AIL_set_sample_file runs AIL_init_sample (full volume, centred); 6.6's kept the voice's
        // settings. The sound's own before Play below, as Sound3D::UpdateDelay.
        SetPitch(m_params.settings.pitch);
        SetPan(m_params.settings.pan);
        UpdateVolume();
#endif
        m_params.endTime = 0.0f;
    }
    if (m_params.nextPlayTime != 0.0f && GetAudioSystem().GetTime() > m_params.nextPlayTime) {
        m_params.nextPlayTime = 0.0f;
        if (!g_audioSystem.m_settings.m_paused) {
            Play();
        }
    }
}

void Sound2D::RandomizeVolume() {
    if (!HasFlags(SPF_Volume)) {
        Script2D* script = m_params.script;
        m_params.settings.volume =
            (script->minVolume + RandomBelow(&g_audioRandomSeed, script->maxVolume - script->minVolume)) * 0.01f;
    }
}

void Sound2D::RandomizePitch() {
    if (!HasFlags(SPF_Pitch)) {
        Script2D* script = m_params.script;
        SetPitch(script->pitchChangeDown +
                 RandomBelow(&g_audioRandomSeed, script->pitchChangeUp - script->pitchChangeDown));
    }
}

// The script's pans are percent: left 0..100 is 0.5 .. 0, right 0..100 is 0.5 .. 1. With both, either side.
void Sound2D::RandomizePan() {
    if (HasFlags(SPF_Position)) {
        return;
    }
    Script2D* script = m_params.script;
    bool left = true;
    bool right = true;
    if (script->minLeftPan == -1 || script->maxLeftPan == -1 || script->maxLeftPan - script->minLeftPan < 0) {
        left = false;
    }
    if (script->minRightPan == -1 || script->maxRightPan == -1 || script->maxRightPan - script->minRightPan < 0) {
        right = false;
    }
    float leftPan;
    float rightPan;
    if (left) {
        leftPan = ((float)RandomBelow(&g_audioRandomSeed, script->maxLeftPan - script->minLeftPan) +
                   -script->maxLeftPan + 100.0f) * 0.005f;
    }
    if (right) {
        rightPan = (script->maxRightPan -
                    (float)RandomBelow(&g_audioRandomSeed, script->maxRightPan - script->minRightPan) + 100.0f) *
                   0.005f;
    }
    if (left) {
        if (right && RandomBelow(&g_audioRandomSeed, 2) != 0) {
            m_params.settings.pan = rightPan;
        } else {
            m_params.settings.pan = leftPan;
        }
    } else if (right) {
        m_params.settings.pan = rightPan;
    } else {
        m_params.settings.pan = 0.5f;
    }
}

bool Sound2D::FadeOut(float time, float start, float paused, float level) {
    SoundFade& fade = m_params.settings.fade;
    if (level == -1.0f) {
        level = m_params.settings.volume;
    }
    if (start == -1.0f) {
        start = GetAudioSystem().GetTime();
    }
    fade.start = start;
    fade.duration = time;
    fade.paused = paused;
    fade.state = SoundFade::SFS_Out;
    fade.current = level;
    fade.from = level;
    fade.to = 0.0f;
    fade.sound = this;
    return true;
}

bool Sound2D::FadeIn(float time, float start, float paused, float level) {
    SoundFade& fade = m_params.settings.fade;
    if (level == -1.0f) {
        level = m_params.settings.volume;
    }
    if (start == -1.0f) {
        start = GetAudioSystem().GetTime();
    }
    fade.start = start;
    fade.duration = time;
    fade.current = 0.0f;
    fade.from = 0.0f;
    fade.state = SoundFade::SFS_In;
    fade.to = level;
    fade.paused = paused;
    fade.sound = this;
    return true;
}

float Sound2D::UpdateFade(float time) {
    return m_params.settings.fade.Update(time);
}

bool Sound2D::SetPitch(int pitch) {
    int rate = m_params.settings.baseRate + pitch;
    m_params.settings.pitch = pitch;
    if (rate < 0) {
        rate = 0;
    }
    g_audioSystem.m_driver->SetPlaybackRate(GetDriverType(), GetDriverHandle(), rate);
    return true;
}

bool Sound2D::GetPitch(int* pitch) {
    *pitch = m_params.settings.pitch;
    return true;
}

bool Sound2D::GetBaseRate(int* rate) {
    *rate = m_params.settings.baseRate;
    return true;
}

float Sound2D::GetVolumeScale() {
    return m_params.settings.volumeScale;
}

void Sound2D::SetVolumeScale(float scale) {
    m_params.settings.volumeScale = scale;
}

int Sound2D::GetPosition() {
    U32 position;
    g_audioSystem.m_driver->GetPosition(GetDriverType(), GetDriverHandle(), &position);
    return position;
}

bool Sound2D::SetPosition(int position) {
    return g_audioSystem.m_driver->SetPosition(GetDriverType(), GetDriverHandle(), position);
}

bool Sound2D::GetVolumeFlag() {
    return m_params.volumeFlag;
}

void Sound2D::SetVolumeFlag(bool value) {
    m_params.volumeFlag = value;
}

bool Sound2D::HasFlags(int flags) {
    return (m_params.flags & flags) != 0;
}

void Sound2D::AddFlags(int flags) {
    m_params.flags |= flags;
}

void Sound2D::RemoveFlags(int flags) {
    m_params.flags &= ~flags;
}

float Sound2D::GetPriority() {
    if (IsPlaying()) {
        return 0.0f;
    }
    return m_playTime;
}

bool Sound2DLess::operator()(Sound2D* a, Sound2D* b) const {
    int order = 0;
    if (a->m_params.priority < b->m_params.priority) {
        order = -1;
    } else if (a->m_params.priority > b->m_params.priority) {
        order = 1;
    }
    if (a->IsPlaying()) {
        order++;
    }
    if (b->IsPlaying()) {
        order--;
    }
    if (a->GetPriority() < b->GetPriority()) {
        order--;
    } else if (a->GetPriority() > b->GetPriority()) {
        order++;
    }
    return order < 0;
}

bool Sound2D::IsStreamed() {
    return m_params.streamed;
}

bool Sound2D::IsFinished() {
    return m_params.finished;
}

bool Sound2D::IsInitialised() {
    return m_initialised;
}

bool Sound2D::HasParams() {
    return m_hasParams;
}

int Sound2D::GetFadeState() {
    return m_params.settings.fade.state;
}

int Sound2D::GetSoundId() {
    return m_params.soundId;
}

int Sound2D::GetSample() {
    return m_sample;
}

int Sound2D::GetStream() {
    return m_stream;
}

bool Sound2D::IsLooping() {
    return m_params.loopCount != 0;
}
