#include "noise_assets_v2.h"
#include "asset_directory.h"
#include "noise_playback_v2.h"
#include "nxac.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *name, *filename;
} textures[RS_NOISE_V2_TYPES] = {
    {"Vinyl A", "990102_004_00_v700_Vinyl [ABC].nxac"},
    {"Vinyl B", "990102_012_00_v700_Vinyl X [ABC].nxac"},
    {"Vinyl C", "990102_024_00_v700_Staffan Vinyl 01 [ABC].nxac"},
    {"Vinyl D", "990102_025_00_v700_Staffan Vinyl 02 [ABC].nxac"},
    {"Vinyl E", "990102_026_00_v700_Staffan Vinyl 03 [ABC].nxac"},
    {"Vinyl F", "990102_027_00_v700_Staffan Vinyl 04 [ABC].nxac"},
    {"Vinyl G", "990102_028_00_v700_Staffan Vinyl 05 [ABC].nxac"},
    {"Tape Rolling", "990102_029_00_v700_Tandberg Rolling [ABC].nxac"},
    {"Tape Static", "990102_030_00_v700_Tandberg Static [ABC].nxac"},
    {"Tape 7.5 ips", "990102_005_00_v700_Tape75ips [ABC].nxac"},
    {"Tape 15 ips", "990102_006_00_v700_Tape15ips [ABC].nxac"},
    {"Tube U47", "990102_000_00_v700_TubeU47 [ABC].nxac"},
    {"DC Noise", "990102_002_00_v700_DCNoise [ABC].nxac"},
    {"Muff Stomp", "990102_003_00_v700_MuffStomp [ABC].nxac"},
    {"Static Radio", "990102_013_00_v700_Radio Scan [ABC].nxac"},
    {"VHS Machine", "990102_008_00_v700_VHS [ABC].nxac"},
    {"C90 Cassette", "990102_009_00_v700_Cassette [ABC].nxac"},
    {"8-bit", "990102_010_00_v700_C64 [ABC].nxac"},
    {"JP-8 White", "990102_001_00_v700_WhiteJ8 [ABC].nxac"},
    {"Pink", "990102_011_00_v700_Pink-ish [ABC].nxac"},
    {"Studio Amb. A", "990102_007_00_v700_Fairfax Studio Amb [ABC].nxac"},
    {"Studio Amb. B", "990102_014_00_v700_Studio Amb [ABC].nxac"},
    {"Apollo", "990102_015_00_v700_Spaceship [ABC].nxac"},
    {"Mechanical", "990102_016_00_v700_DB30 Mechanical [ABC].nxac"},
    {"Ocean", "990102_017_00_v700_DB30 Ocean [ABC].nxac"},
    {"Sand", "990102_018_00_v700_DB30 Sand [ABC].nxac"},
    {"Static", "990102_019_00_v700_DB30 Static [ABC].nxac"},
    {"Waterfall", "990102_020_00_v700_DB30 Waterfall [ABC].nxac"},
    {"Dial-Up", "990102_021_00_v700_Dial-Up [ABC].nxac"},
    {"Crowd A", "990102_031_00_v700_Crowd A [ABC].nxac"},
    {"Crowd B", "990102_032_00_v700_Crowd B [ABC].nxac"},
    {"Endless Up", "990102_023_00_v700_Endless Up [ABC].nxac"},
    {"Endless Down", "990102_022_00_v700_Endless Down [ABC].nxac"},
};

struct rs_noise_assets_v2 {
    rs_noise_pcm_v2 clips[RS_NOISE_V2_TYPES];
    char *directory;
    size_t references;
    struct rs_noise_assets_v2 *next;
};

static rs_noise_assets_v2 *banks;
static pthread_mutex_t bank_lock = PTHREAD_MUTEX_INITIALIZER;

const char *rs_noise_v2_type_name(unsigned type) {
    return type < RS_NOISE_V2_TYPES ? textures[type].name : NULL;
}

static FILE *open_texture(const char *base, unsigned type) {
    int length = snprintf(NULL, 0, "%s/%s", base, textures[type].filename);
    if (length < 0) return NULL;
    char *path = malloc((size_t)length + 1);
    if (!path) return NULL;
    snprintf(path, (size_t)length + 1, "%s/%s", base, textures[type].filename);
    FILE *file = fopen(path, "rb");
    free(path);
    return file;
}

static rs_noise_pcm_v2 load_texture(const char *directory, unsigned id) {
    FILE *file = open_texture(directory, id);
    if (!file)
        return (rs_noise_pcm_v2){0};

    /* The largest supplied texture has 1,234,752 stereo frames. Bound memory
       use when the user directory contains an unrelated or malformed file. */
    enum { MAX_FRAMES = 1500000, MAX_FILE_SIZE = 4 * 1024 * 1024 };
    unsigned char *encoded = NULL;
    size_t size = 0;
    if (!fseek(file, 0, SEEK_END)) {
        long length = ftell(file);
        if (length > 0 && length <= MAX_FILE_SIZE && !fseek(file, 0, SEEK_SET)) {
            size = (size_t)length;
            encoded = malloc(size);
            if (encoded && (fread(encoded, 1, size, file) != size || fgetc(file) != EOF)) {
                free(encoded);
                encoded = NULL;
            }
        }
    }
    fclose(file);

    rs_nxac sample;
    rs_noise_pcm_v2 result = {0};
    if (encoded && rs_nxac_open(&sample, encoded, size) && sample.frames <= MAX_FRAMES) {
        float *pcm = malloc((size_t)sample.frames * 2 * sizeof(*pcm));
        if (pcm && rs_nxac_decode_pcm(&sample, pcm, pcm + sample.frames, sample.frames))
            result = (rs_noise_pcm_v2){.pcm = pcm, .frames = sample.frames, .rate = sample.sample_rate};
        else
            free(pcm);
    }
    free(encoded);
    return result;
}

const rs_noise_assets_v2 *rs_noise_assets_v2_acquire(void) {
    char *directory;
    if (!rs_asset_directory("RETRO_STUDY_NOISE_V2_DIR", "NoiseV2", &directory) || !directory)
        return NULL;

    pthread_mutex_lock(&bank_lock);
    rs_noise_assets_v2 *bank = banks;
    while (bank && strcmp(bank->directory, directory) != 0)
        bank = bank->next;
    if (!bank) {
        bank = calloc(1, sizeof(*bank));
        if (bank) {
            bool any_clip = false;
            for (unsigned i = 0; i < RS_NOISE_V2_TYPES; ++i) {
                bank->clips[i] = load_texture(directory, i);
                any_clip |= bank->clips[i].pcm != NULL;
            }
            if (any_clip) {
                bank->directory = directory;
                directory = NULL;
                bank->next = banks;
                banks = bank;
            } else {
                free(bank);
                bank = NULL;
            }
        }
    }
    if (bank)
        ++bank->references;
    pthread_mutex_unlock(&bank_lock);
    free(directory);
    return bank;
}

void rs_noise_assets_v2_release(const rs_noise_assets_v2 *assets) {
    if (!assets)
        return;
    pthread_mutex_lock(&bank_lock);
    rs_noise_assets_v2 **link = &banks;
    while (*link != assets)
        link = &(*link)->next;
    rs_noise_assets_v2 *bank = *link;
    if (--bank->references == 0) {
        *link = bank->next;
        for (unsigned i = 0; i < RS_NOISE_V2_TYPES; ++i)
            free(bank->clips[i].pcm);
        free(bank->directory);
        free(bank);
    }
    pthread_mutex_unlock(&bank_lock);
}

static uint32_t seek_nxac(const void *context, uint32_t frame) {
    (void)context;
    return frame & ~63u;
}

bool rs_noise_assets_v2_prepare(const rs_noise_assets_v2 *assets, unsigned type, double rate,
                             int32_t seek_seed,
                             rs_noise_supplier_v2 *player) {
    if (!assets || type >= RS_NOISE_V2_TYPES ||
        !rs_noise_supplier_v2_prepare_looped(player, rate, &assets->clips[type]))
        return false;
    // The shipped model enables RandomSeekEnable for both Noise copies.
    uint32_t frame = rs_noise_seek_v2(seek_seed, player->scaled_frames);
    (void)rs_noise_supplier_v2_seek(player, frame, seek_nxac);
    return true;
}
