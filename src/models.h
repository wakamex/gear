// The model files gear runs on, pinned by commit with their sizes and SHA-256 sums, and their
// download: each streamed to a .part beside its place, resumed where a broken download left off,
// hashed as it arrives, and moved into place only when its size and checksum match.
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

// The speech model has two voices, both downloaded, and the window switches between them.
typedef enum { GEAR_MODEL_HEAR, GEAR_MODEL_SAY, GEAR_MODEL_VOICE_ALBA, GEAR_MODEL_VOICE_MARY, GEAR_MODEL_VAD, GEAR_MODEL_DICT, GEAR_MODEL_READ, GEAR_MODEL_COUNT } gear_model;

typedef struct {
    const char *name;    // the file's name in the models folder
    const char *url;     // at a pinned commit
    long long bytes;
    const char *sha256;
    const char *about;   // what it is and its license, for the user
} gear_model_file;

const gear_model_file *gear_model_info(gear_model m);
// The folder the models are kept in: GEAR_MODELS when set, else a "models" folder in the user's data
// folder for gear. Made when missing. NULL when there is none.
const char *gear_models_dir(void);
void gear_model_path(const char *dir, gear_model m, char *out, size_t size);
// Whether every file is in place at its size. The checksum is checked when a file arrives.
bool gear_models_present(const char *dir);

// received and total in bytes over all the files; eta is the seconds left, or < 0 when not known yet.
typedef void gear_fetch_progress(void *user, long long received, long long total, double eta);
// Downloads what is missing. Waits for the network: call it from a worker or a command-line mode.
// Setting *stop gives it up. False with the reason in `error` ("stopped" after a stop).
bool gear_models_fetch(const char *dir, SDL_AtomicInt *stop, gear_fetch_progress *progress, void *user, char *error, size_t error_size);

// The recognition model that writes words as they are said where the one in use runs on the CPU, when
// it is in the models folder: it is not downloaded, as only a machine without a usable GPU needs it.
#define GEAR_DRAFT_MODEL "parakeet-tdt_ctc-110m-Q4_K_M.gguf"
// Recognition models: any Parakeet GGUF file in the models folder. Their file names, the default
// first and the rest in order; how many.
int gear_hear_models(const char *dir, char names[][128], int max);
// The recognition model to load: `choice` (a file name in the folder, or a path to any GGUF), else
// the one last chosen there, else the default. Its path goes in `out`, its file name in `name`.
void gear_hear_model_pick(const char *dir, const char *choice, char *out, size_t size, char *name, size_t name_size);
void gear_hear_model_remember(const char *dir, const char *name);  // kept in dir/hear-model.txt
// The countdown before a message is sent, in seconds, as last set in the window (dir/countdown.txt),
// else `fallback`.
double gear_countdown_remembered(const char *dir, double fallback);
void gear_countdown_remember(const char *dir, double seconds);
// The volume of what gear plays, 0 to 2, as last set in the window (dir/volume.txt), else `fallback`. At 3 the reply reached the
// microphone as loud as the user's voice, and the echo canceller took the voice out with it (README, Echo).
float gear_volume_remembered(const char *dir, float fallback);
void gear_volume_remember(const char *dir, float volume);
// The Pocket voice last chosen (dir/voice.txt): alba only when that is alba, else mary (owen's too).
gear_model gear_voice_remembered(const char *dir);
void gear_voice_remember(const char *dir, gear_model voice);
// The voice kept by name, "mary" or "owen" (kale-tts-1-nano's, which gear-kale speaks; an older "alba"
// is read as mary), and keeping one; gear_voice_remembered gives mary for owen.
void gear_voice_name(const char *dir, char *out, size_t size);
void gear_voice_name_remember(const char *dir, const char *name);
// The agent the window last sent to, and the host it ran on ("" for this machine), from
// dir/target.txt; false when there is none. Remembering an empty name forgets it.
bool gear_target_remembered(const char *dir, char *name, size_t name_size, char *host, size_t host_size);
void gear_target_remember(const char *dir, const char *name, const char *host);
