// bink_test <game folder>: plays the start of every movie in Assets/Bink the way the game does and checks the
// picture, the pacing and the sound; then decodes each to its end. Writes /tmp/bink_test_<movie>.ppm.
// The sound is checked where it comes out: in the mix of a Miles digital driver (linux/miles), first mixed by
// hand so the test reads exactly what the mixer produced, then through an SDL device in real time for the timing.
// Run with SDL_AUDIODRIVER=dummy where there is no sound card.
#include "../bink_internal.h"

#include <mss.h>

#include "miles_internal.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <strings.h>
#include <unistd.h>
#include <vector>

// The game's simulated clock (linux/winshim) is not linked here: no simulated clock, the machine's. (bink.cpp refers to
// this weakly, which Mach-O's linker does not accept without a definition.)
#ifdef __APPLE__
extern "C" bool PiratesSimClockNanoseconds(uint64_t*) {
    return false;
}
#endif

// The game's own (linux/winshim) also finds files whatever their letter case; the test uses the names on disk.
extern "C" const char* PiratesUnixPath(const char* windowsPath) {
    static std::string path;
    path = windowsPath;
    std::replace(path.begin(), path.end(), '\\', '/');
    return path.c_str();
}

// For the mixer's file decoders, which no movie uses.
extern "C" FILE* PiratesFopen(const char* path, const char* mode) {
    return fopen(PiratesUnixPath(path), mode);
}

static int s_failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        printf("  FAILED: %s\n", what);
        s_failures++;
    }
}

static const int kPadding = 16;       // bytes after each row that a copy must leave alone
static const U32 kPacedFrames = 60;
static const int kManualRate = 22050;  // of the driver mixed by hand: not the movies' rate, so they are resampled
static const int kDeviceRate = 44100;

// Mixes frames of the driver mixed by hand. -> the sum of the squares of what came out
static double MixEnergy(int frames) {
    double energy = 0.0;
    float block[512 * 2];
    while (frames > 0) {
        int count = frames < 512 ? frames : 512;
        memset(block, 0, sizeof(block));  // left as it is when no driver is open
        MilesMixForTest(block, count);
        for (int i = 0; i < count * 2; i++) {
            energy += block[i] * block[i];
        }
        frames -= count;
    }
    return energy;
}

// Largest difference between two pixels' green: 0 for a uniform picture.
static int Contrast(const std::vector<uint8_t>& pixels, const BINK* bink, int pitch) {
    int low = 255, high = 0;
    for (U32 y = 0; y < bink->Height; y++) {
        for (U32 x = 0; x < bink->Width; x++) {
            int green = pixels[(size_t)y * pitch + x * 4 + 1];
            low = std::min(low, green);
            high = std::max(high, green);
        }
    }
    return high - low;
}

static void WritePpm(const std::string& path, const std::vector<uint8_t>& pixels, const BINK* bink, int pitch) {
    FILE* file = fopen(path.c_str(), "wb");
    if (file == NULL) {
        return;
    }
    fprintf(file, "P6\n%u %u\n255\n", bink->Width, bink->Height);
    for (U32 y = 0; y < bink->Height; y++) {
        for (U32 x = 0; x < bink->Width; x++) {
            const uint8_t* pixel = &pixels[(size_t)y * pitch + x * 4];
            const uint8_t rgb[3] = {pixel[2], pixel[1], pixel[0]};
            fwrite(rgb, 1, 3, file);
        }
    }
    fclose(file);
}

// Plays the start of the movie with the driver mixed by hand, the test standing in for the audio device: it mixes
// as many frames as the time that has passed.
static void TestMovie(const std::string& name) {
    std::string windowsPath = "Assets\\Bink\\" + name;
    HBINK bink = BinkOpen(windowsPath.c_str(), 0);
    if (bink == NULL) {
        printf("%s: BinkOpen failed: %s\n", name.c_str(), BinkGetError());
        s_failures++;
        return;
    }
    const double fps = (double)bink->FrameRate / bink->FrameRateDiv;
    printf("%s: %ux%u, %u frames, %u/%u = %.3f fps (%.1f s), %d sound track(s)\n", name.c_str(), bink->Width,
           bink->Height, bink->Frames, bink->FrameRate, bink->FrameRateDiv, fps, bink->Frames / fps, bink->NumTracks);
    Check(bink->Width == 640 && bink->Height == 480, "640x480");
    Check(bink->Frames > kPacedFrames, "frame count");
    Check(fps > 5.0 && fps < 61.0, "frame rate");
    Check(bink->FrameNum == 1, "starts on frame 1");
    BinkSetVolume(bink, 0, 32768);

    const int pitch = bink->Width * 4 + kPadding;
    std::vector<uint8_t> pixels((size_t)pitch * bink->Height, 0xab);
    std::vector<uint8_t> best;
    int bestContrast = 0;
    U32 bestFrame = 0;

    // The game's loop (BinkMovie::ShowFrame), polling faster than its 20 ms to time the frames more exactly.
    uint64_t start = 0;
    int waits = 0;
    int mixedFrames = 0;
    double mixedEnergy = 0.0;
    for (;;) {
        if (start != 0) {
            int due = (int)((SDL_GetTicksNS() - start) * 1e-9 * kManualRate) - mixedFrames;
            mixedEnergy += MixEnergy(due);
            mixedFrames += due > 0 ? due : 0;
        }
        if (BinkWait(bink) != 0) {
            waits++;
            SDL_Delay(1);
            continue;
        }
        if (bink->FrameNum == 1) {
            start = SDL_GetTicksNS();
        } else if (bink->FrameNum == kPacedFrames + 1) {
            break;
        }
        Check(BinkDoFrame(bink) == 0, "BinkDoFrame");
        Check(bink->LastFrameNum == bink->FrameNum, "LastFrameNum");
        Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACE32) == 0,
              "BinkCopyToBuffer 32");
        int contrast = Contrast(pixels, bink, pitch);
        if (contrast >= bestContrast) {
            bestContrast = contrast;
            bestFrame = bink->FrameNum;
            best = pixels;
        }
        BinkNextFrame(bink);
    }
    const double took = (SDL_GetTicksNS() - start) * 1e-9;
    const double expected = kPacedFrames / fps;
    printf("  %u frames took %.3f s, expected %.3f s (%d waits)\n", kPacedFrames, took, expected, waits);
    Check(std::fabs(took - expected) < 0.05, "pacing");
    Check(waits > 0, "BinkWait waited");

    printf("  most contrast in frame %u: %d\n", bestFrame, bestContrast);
    Check(bestContrast > 64, "picture is not uniform");
    bool paddingKept = true, alphaOpaque = true;
    for (U32 y = 0; y < bink->Height; y++) {
        const uint8_t* row = &best[(size_t)y * pitch];
        for (int i = 0; i < kPadding; i++) {
            paddingKept = paddingKept && row[bink->Width * 4 + i] == 0xab;
        }
        for (U32 x = 0; x < bink->Width; x++) {
            alphaOpaque = alphaOpaque && row[x * 4 + 3] == 0xff;
        }
    }
    Check(paddingKept, "bytes past the row are untouched");
    Check(alphaOpaque, "alpha is 255");
    std::string ppm = "/tmp/bink_test_" + name.substr(0, name.size() - 4) + ".ppm";
    WritePpm(ppm, best, bink, pitch);
    printf("  wrote %s\n", ppm.c_str());

    // The other format the game asks for: luma in the even bytes, which must not be uniform either.
    std::vector<uint8_t> yuy2((size_t)bink->Width * 2 * bink->Height, 0);
    Check(BinkCopyToBuffer(bink, yuy2.data(), bink->Width * 2, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACEYUY2) == 0,
          "BinkCopyToBuffer YUY2");
    int lumaLow = 255, lumaHigh = 0;
    for (size_t i = 0; i < yuy2.size(); i += 2) {
        lumaLow = std::min<int>(lumaLow, yuy2[i]);
        lumaHigh = std::max<int>(lumaHigh, yuy2[i]);
    }
    printf("  YUY2 luma %d..%d\n", lumaLow, lumaHigh);
    Check(lumaHigh - lumaLow > 32, "YUY2 picture is not uniform");
    Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | 1) != 0,
          "a format that is not handled fails");
    // Clipped to the buffer's height: 10 rows down in a buffer of the movie's height must stay inside it.
    std::vector<uint8_t> clipped((size_t)pitch * (bink->Height + 1), 0xab);
    Check(BinkCopyToBuffer(bink, clipped.data(), pitch, bink->Height, 0, 10, BINKCOPYALL | BINKSURFACE32) == 0,
          "copy at an offset");
    bool inside = true;
    for (int i = 0; i < pitch; i++) {
        inside = inside && clipped[(size_t)pitch * bink->Height + i] == 0xab;
    }
    Check(inside, "copy is clipped to the buffer's height");

    uint64_t sampleFrames = 0;
    float peak = 0.0f;
    bool hasSound = BinkTestSoundStats(bink, &sampleFrames, &peak);
    printf("  sound after the paced part: %s, %llu sample frames decoded, peak %.3f\n", hasSound ? "playing" : "none",
           (unsigned long long)sampleFrames, peak);
    Check(hasSound, "sound plays");
    Check(sampleFrames > 0 && peak > 0.01f, "sound is not silent");
    double soundSeconds = 0.0, queuedSeconds = 0.0, clockSeconds = 0.0;
    BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds);
    printf("  mixer: %d frames mixed, energy %.3f; sound at %.3f s, %.3f s queued, clock %.3f s\n", mixedFrames,
           mixedEnergy, soundSeconds, queuedSeconds, clockSeconds);
    Check(mixedEnergy > 0.001, "the movie's sound is in the mix");
    Check(std::fabs(soundSeconds - (double)mixedFrames / kManualRate) < 0.01, "the mixer played what the test mixed");
    Check(queuedSeconds > 0.5 && queuedSeconds < 1.3, "about a second of sound is queued ahead");

    // The rest, as fast as it decodes: the last frame must be there.
    while (bink->FrameNum < bink->Frames) {
        BinkDoFrame(bink);
        BinkNextFrame(bink);
    }
    BinkDoFrame(bink);
    Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACE32) == 0,
          "last frame copies");
    BinkNextFrame(bink);
    printf("  decoded to frame %u of %u, ReadError %u\n", bink->LastFrameNum, bink->Frames, bink->ReadError);
    Check(bink->FrameNum == bink->Frames && bink->LastFrameNum == bink->Frames, "ends on the last frame");
    Check(bink->ReadError == 0, "no read error");
    BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds);
    Check(queuedSeconds < 1.3, "the queue stays bounded when nothing is mixed");
    BinkClose(bink);
    Check(MixEnergy(kManualRate / 10) == 0.0, "the mix is silent after BinkClose");
}

// Opens the movie, shows its first frame and mixes the half second after it. -> the mix's energy, which is the
// same every time: the first second of sound is queued whole before any of it is mixed.
static double FirstHalfSecond(const std::string& name, S32 volume, bool* hasSound) {
    HBINK bink = BinkOpen(("Assets\\Bink\\" + name).c_str(), 0);
    if (bink == NULL) {
        return 0.0;
    }
    BinkSetVolume(bink, 0, volume);
    BinkSetVolume(bink, 1, 0);  // not a track that plays: changes nothing
    BinkDoFrame(bink);
    uint64_t sampleFrames = 0;
    float peak = 0.0f;
    *hasSound = BinkTestSoundStats(bink, &sampleFrames, &peak);
    double energy = MixEnergy(kManualRate / 2);
    BinkClose(bink);
    return energy;
}

// -> false when the movie starts too quietly to measure
static bool TestVolume(const std::string& name) {
    bool hasSound = false;
    const double normal = FirstHalfSecond(name, 32768, &hasSound);
    if (normal < 0.01) {
        return false;
    }
    const double half = FirstHalfSecond(name, 16384, &hasSound);
    const double silent = FirstHalfSecond(name, 0, &hasSound);
    const double below = FirstHalfSecond(name, -5, &hasSound);
    const double twice = FirstHalfSecond(name, 65536, &hasSound);
    const double above = FirstHalfSecond(name, 1000000, &hasSound);
    printf("%s volume: energy %.4f at 32768, %.4f at 16384, %.4f at 0, %.4f at 65536, %.4f at 1000000\n",
           name.c_str(), normal, half, silent, twice, above);
    Check(std::fabs(half / normal - 0.25) < 0.001, "half the volume is a quarter of the energy");
    Check(silent == 0.0 && below == 0.0, "volume 0 and below is silent");
    // The mix is clipped at full scale, so not always four times.
    Check(twice > normal * 1.5 && twice <= normal * 4.001, "65536 is louder");
    Check(above == twice, "more than 65536 is 65536");
    return true;
}

// Without a sound system, or with one that is not Miles' open driver, the movie plays silent.
static void TestSilent(const std::string& name, const char* why) {
    bool hasSound = true;
    double energy = FirstHalfSecond(name, 32768, &hasSound);
    printf("%s: %s, energy %.4f\n", why, hasSound ? "sound" : "no sound", energy);
    Check(!hasSound && energy == 0.0, why);
}

struct Sync {
    double worst = 0.0;  // largest |sound - clock|, seconds
    double last = 0.0;   // sound - clock at the end
    double queuedLow = 1e9, queuedHigh = 0.0;
};

// The game's loop with its 20 ms sleep for the given time, with the driver playing through an SDL device. The
// sound's position (what the mixer has taken) is compared with the clock from settleSeconds on.
static Sync PlayRealTime(HBINK bink, double seconds, double settleSeconds) {
    Sync sync;
    const uint64_t start = SDL_GetTicksNS();
    for (;;) {
        double elapsed = (SDL_GetTicksNS() - start) * 1e-9;
        if (elapsed >= seconds) {
            break;
        }
        if (BinkWait(bink) == 0) {
            BinkDoFrame(bink);
            BinkNextFrame(bink);
        }
        double soundSeconds = 0.0, queuedSeconds = 0.0, clockSeconds = 0.0;
        if (elapsed >= settleSeconds && BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds)) {
            sync.last = soundSeconds - clockSeconds;
            sync.worst = std::max(sync.worst, std::fabs(sync.last));
            sync.queuedLow = std::min(sync.queuedLow, queuedSeconds);
            sync.queuedHigh = std::max(sync.queuedHigh, queuedSeconds);
        }
        SDL_Delay(20);
    }
    return sync;
}

// Through an SDL audio device, in real time: the sound stays with the picture, also after the game stalls.
static void TestRealTime(const std::string& name) {
    printf("-- %s through an SDL device (driver: %s)\n", name.c_str(), SDL_GetCurrentAudioDriver());
    HBINK bink = BinkOpen(("Assets\\Bink\\" + name).c_str(), 0);
    Check(bink != NULL, "opens");
    if (bink == NULL) {
        return;
    }
    const double fps = (double)bink->FrameRate / bink->FrameRateDiv;
    const uint64_t mixedBefore = MilesMixedFrames();
    Sync sync = PlayRealTime(bink, 5.0, 0.0);
    const double mixedSeconds = (double)(MilesMixedFrames() - mixedBefore) / kDeviceRate;
    double soundSeconds = 0.0, queuedSeconds = 0.0, clockSeconds = 0.0;
    Check(BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds), "sound plays");
    const double pictureSeconds = (bink->FrameNum - 1) / fps;
    printf("  after 5 s: clock %.3f s, picture %.3f s, sound %.3f s (worst %.0f ms from the clock), queued "
           "%.3f..%.3f s, device took %.3f s\n", clockSeconds, pictureSeconds, soundSeconds, sync.worst * 1000.0,
           sync.queuedLow, sync.queuedHigh, mixedSeconds);
    Check(sync.worst < 0.1, "sound within 100 ms of the clock for 5 s");
    Check(std::fabs(pictureSeconds - clockSeconds) < 0.1, "picture within 100 ms of the clock");
    Check(std::fabs(soundSeconds - pictureSeconds) < 0.1, "sound within 100 ms of the picture");
    Check(std::fabs(mixedSeconds - 5.0) < 0.2, "the device played 5 s");
    Check(sync.queuedLow > 0.5 && sync.queuedHigh < 1.3, "the queue stays about a second long");

    // The game stalls for longer than the sound is ahead: the voice runs dry, and afterwards the sound must go on
    // from where the clock is, not from where it stopped.
    SDL_Delay(2000);
    BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds);
    printf("  after a 2 s stall: clock %.3f s, sound %.3f s, queued %.3f s\n", clockSeconds, soundSeconds,
           queuedSeconds);
    Check(queuedSeconds == 0.0, "the voice ran dry in the stall");
    // The sound is back at the first poll. The picture is not: it catches up a frame a poll, as it does in the
    // game (no frame is skipped), which for 2 s of a 30 frames a second movie takes 3-4.5 s: the polls run at
    // whatever the machine's 20 ms delay plus the decode add up to (about 44 a second on a slow host), so the
    // net catch-up is only the difference to 30. Once caught up, BinkWait paces again and picture follows clock.
    sync = PlayRealTime(bink, 6.0, 0.1);
    BinkTestSoundClock(bink, &soundSeconds, &queuedSeconds, &clockSeconds);
    const double pictureAfter = (bink->FrameNum - 1) / fps;
    printf("  4 s later: clock %.3f s, picture %.3f s, sound %.3f s (worst %.0f ms from the clock since the "
           "stall), queued %.3f s\n", clockSeconds, pictureAfter, soundSeconds, sync.worst * 1000.0, queuedSeconds);
    Check(sync.worst < 0.1, "sound back within 100 ms of the clock after the stall");
    Check(std::fabs(pictureAfter - clockSeconds) < 0.1, "picture back with the clock");
    Check(queuedSeconds > 0.5 && queuedSeconds < 1.3, "a second queued ahead again");
    BinkClose(bink);
}

int main(int argc, char** argv) {
    if (argc < 2 || chdir(argv[1]) != 0) {
        printf("usage: bink_test <game folder>\n");
        return 2;
    }
    Check(BinkOpen("Assets\\Bink\\no_such_movie.bik", 0) == NULL, "a missing file does not open");
    printf("missing file: \"%s\"\n", BinkGetError());

    std::vector<std::string> names;
    DIR* folder = opendir("Assets/Bink");
    if (folder != NULL) {
        while (dirent* entry = readdir(folder)) {
            std::string name = entry->d_name;
            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".bik") == 0) {
                names.push_back(name);
            }
        }
        closedir(folder);
    }
    std::sort(names.begin(), names.end());
    Check(!names.empty(), "movies found in Assets/Bink");
    if (names.empty()) {
        printf("%d FAILED\n", s_failures);
        return 1;
    }

    AIL_startup();
    MilesSetManualMixing(true);
    HDIGDRIVER dig = AIL_open_digital_driver(kManualRate, 16, 2, 0);
    Check(dig != NULL, "Miles driver opened for mixing by hand");
    TestSilent(names[0], "no sound system chosen: silent");
    BinkSoundUseMiles(NULL);
    TestSilent(names[0], "Miles without a driver: silent");
    BinkSoundUseDirectSound(dig);
    TestSilent(names[0], "DirectSound: silent");

    BinkSoundUseMiles(dig);
    for (const std::string& name : names) {
        TestMovie(name);
    }
    int volumeTests = 0;
    for (const std::string& name : names) {
        volumeTests += TestVolume(name);
    }
    Check(volumeTests > 0, "a movie loud enough at its start to test the volume with");

    // The driver goes while a movie plays (the game does not do this): the movie goes on, silent.
    HBINK orphan = BinkOpen(("Assets\\Bink\\" + names[0]).c_str(), 0);
    BinkDoFrame(orphan);
    AIL_close_digital_driver(dig);
    BinkNextFrame(orphan);
    BinkDoFrame(orphan);
    BinkSetVolume(orphan, 0, 1000);
    BinkClose(orphan);
    TestSilent(names[0], "a driver that has been closed: silent");

    // The longest movie, for one that is sure to last the test.
    MilesSetManualMixing(false);
    dig = AIL_open_digital_driver(kDeviceRate, 16, 2, 0);
    Check(dig != NULL, "Miles driver opened on an SDL device");
    if (dig != NULL) {
        BinkSoundUseMiles(dig);
        std::string longest;
        double longestSeconds = 0.0;
        for (const std::string& name : names) {
            HBINK bink = BinkOpen(("Assets\\Bink\\" + name).c_str(), 0);
            if (bink != NULL) {
                double seconds = (double)bink->Frames * bink->FrameRateDiv / bink->FrameRate;
                if (bink->NumTracks > 0 && seconds > longestSeconds) {
                    longestSeconds = seconds;
                    longest = name;
                }
                BinkClose(bink);
            }
        }
        Check(longestSeconds > 10.0, "a movie with sound of more than 10 s");
        TestRealTime(longest);
        AIL_close_digital_driver(dig);
    }
    AIL_shutdown();
    printf(s_failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", s_failures);
    return s_failures != 0;
}
