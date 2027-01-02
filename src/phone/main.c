// gear on a phone: a character to hold while talking. Held, it listens and what is said goes to gear on
// the computer over SSH; let go, it is sent to the agent, and the agent's reply is spoken back. The
// computer does the hearing, the agent and the speech (src/serve.c); the phone records, plays and draws.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <string.h>
#include "gs_draw.h"
#include "gs_background.h"
#include "gs_image.h"
#include "gs_jobs.h"
#include "gs_movie.h"
#include "gs_sound.h"
#include "gs_json.h"
#include "gs_notify.h"
#include "gs_mix.h"
#include "gs_secret.h"
#include "gs_stream.h"
#include "gs_text.h"
#include "gs_ui.h"
#include "gs_update.h"
#ifdef SDL_PLATFORM_ANDROID
#include "gs_android.h"
#endif
#include "key.h"
#include "link.h"
#include "rich.h"

#define TEXT_LEAST 0.5f  // (the text sizes to choose from, the platform's own in their middle)
#define TEXT_MOST 1.5f
enum { MIX_RATE = 48000, MIC_RATE = 16000, SPEECH_RATE = 24000, MAX_AGENTS = 200 };

static SDL_FColor hex(Uint32 c) { return (SDL_FColor){ (float)(c >> 16 & 255) / 255, (float)(c >> 8 & 255) / 255, (float)(c & 255) / 255, 1 }; }
#define BACKGROUND hex(0x040506)
#define PANEL hex(0x0a0908)
#define RAISED hex(0x121110)
#define BORDER hex(0x3d3428)
#define TEXT hex(0xb6aa99)
#define BRIGHT hex(0xe0e0e0)
#define DIM hex(0x948672)  // (5.7:1 on BACKGROUND, past the 4.5:1 WCAG asks of small text)
#define ACCENT hex(0xc4862c)
#define OK hex(0x6b8f5e)
#define OVER hex(0xb84a3a)

typedef enum { IDLE, LISTENING, THINKING, SPEAKING } mood;

// Which new messages are read aloud: the replies to what was sent (the computer speaks those), and
// besides those every new message in the open conversation, or in every conversation.
enum { READ_REPLIES, READ_OPEN, READ_ALL };
static const char *const read_names[] = { "replies to me", "this conversation", "all conversations" };

// The conversations, both sides, kept on the phone in history.jsonl so they outlast a restart: what was
// sent and what each agent replied, with when, newest last. A conversation is one agent's, named by
// the title of its tab (`who`), as Telegram has one topic for each.
// quiet: Panetone's own receipt or notice, shown folded to its first line; unfolded: opened by a tap
// run_open, run_h: for the first of several delivery receipts in a row, shown as one line: whether a
// tap has opened that line, and the line's height when last laid out
// laid_w, laid_h, laid_unfolded: its height when last laid out at that width and folding, kept so
// that a long conversation lays out only what is near the screen
// actions: a question's answers, pressed as its Telegram buttons are, "ID\tLABEL\n" each, or NULL;
// chose: the one pressed, from 1, or 0 for none yet
// speaker, harness: in a room, the member that posted it and its agent's harness ("claude"), or ""
// files: its pictures, "PATH\tNAME\n" each with PATH where the computer keeps it (asked for with 'I'), or NULL
typedef struct { char *text, *actions, *files; char who[128]; char at[8]; bool mine, quiet, unfolded, laid_unfolded, run_open; float laid_w, laid_h, run_h; int chose; char speaker[128], harness[32]; Uint64 place; } entry;
enum { HISTORY = 2000, CONVERSATIONS = 64 };
typedef struct { char who[128]; int n; } unread;  // the replies in a conversation not yet seen
#include "../characters.h"
#define avatars gear_characters
enum { AVATARS = GEAR_CHARACTERS };
static struct { char who[128]; int character; } cast[256];  // each conversation's character, from the computer ('U')
static int cast_count;
typedef struct { int start, end; double at; } spoken_line;  // a sentence spoken ('L')

typedef struct {
    // Where gear runs, kept in settings.txt; the phone's key, kept with gs_secret.
    char host[256], user[64], port[8], host_key[128];
    bool always;          // always on: listening without holding, the computer finding the messages
    int read;             // which new messages are read aloud: READ_REPLIES, READ_OPEN or READ_ALL
    float volume;         // of what the app plays, 0 to 2 (kept here, for this device)
    float text_size;      // the text's size against the platform's own, TEXT_LEAST to TEXT_MOST (kept here, for this device)
    bool debug;           // every touch, key, keyboard call and the box's text sent to phone-debug.log as they come
                          // ("debug=1" in settings.txt, for finding a fault: they cost the phone's processor)
    bool compact;         // the character tucked away, small at the left of the box to type in
    char *viewing;        // a table shown at its full size over the rest (its Markdown), or NULL
    bool viewing_picture; // `viewing` is a picture's path instead, shown whole
    bool viewing_video;   // or a video's, played (the_video)
    char viewing_name[256]; // that picture's file name, offered when it is saved
    // Files to send with the next message, picked with the system's file dialog: where each is, and its name
    char attached[8][1100], attached_name[8][128];
    bool attached_made[8];  // a file the app made (a pasted image), removed once sent or taken off
    int attached_count;
    float view_x, view_y; // how far it is moved, across and down
    // The computer's settings, as its greeting ('H') gives them, changed with 'S': the recognition model,
    // how many there are, where it runs, whether its echo canceller is built in, always-on's countdown
    char hear[128], device[32];
    int hears;
    bool echo;
    double countdown;
    Uint64 countdown_at;  // when it was last changed here: the greetings answering taps before then are older
    char avatar[16];      // the character drawn: fox, tomato, girl or robot
    char pem[1024], key_line[400];
    char dir[1024];
    gp_link *link;
    bool setup;           // the settings screen is showing
    char status[300];     // the connection's state, or why it failed
    // The conversations: the one shown, the agent sent to (its name, and its tab's title naming its
    // conversation), and the agent last asked for, once per conversation opened.
    char open[128], target[128], tab[128], asked[128], voice[16], note[300];
    char note_for[128];   // the conversation the note is about ("waiting for X", a failure), or "" for any
    unread unread[CONVERSATIONS];
    long long seen;       // the newest message's number in the computer's log, kept in seen.txt
    int session;          // the link's connection the computer last greeted the app on ('H')
    int unread_count;
    // Conversations muted on this device (muted.txt): F1 and F2 pass them by, their unseen replies are
    // not in the count at the top, and a tap on that count does not go to them.
    char muted[CONVERSATIONS][128];
    int muted_count;
    char typed[65536];    // the message being typed, in the open conversation (the others' kept as drafts)
    bool draft_changed;   // typed and attached were swapped for another conversation's: the box is told
    char *said, *reply;   // what is being said now (always-on's live words), and the reply being spoken
    entry history[HISTORY];
    int count;
    bool fresh;           // a message came: the conversation scrolls to its start
    mood mood;
    bool holding, pressing;  // a hold under way; a press on the character not yet a hold
    Uint64 held_at;
    bool always_sent;     // the computer has been told always-on is on, on this connection
    double left;          // always-on: seconds before what is said is sent, or < 0
    float level;          // the microphone's level while held, 0 to 1
    SDL_AudioStream *mic;
    bool mic_allowed;
    // The reply's speech: 24 kHz mono from the computer, to the mix's rate in stereo, and played.
    SDL_AudioStream *conv;
    gs_stream *play;
    bool reply_done;
    Uint64 audio_at;      // when the last of the reply's speech came
    // The sentences of what is being spoken ('L'): the bytes of the message each was read from, and
    // where in its speech it starts; the one heard now is marked, and the conversation follows it
    // until a finger moves it.
    spoken_line lines[512];
    int line_count;
    const char *lines_of;  // the message (a history entry's text) those sentences are of
    double lines_base;     // where its speech starts in the player's count of seconds
    // Replies whose speech came while another's still played, in order: each, with its sentences, is
    // what is being spoken once the player reaches where its speech starts.
    struct { const char *text; double base; spoken_line lines[512]; int line_count; } coming[4];
    int coming_count;
    bool lines_coming;  // the sentences coming now are the last of those's
    bool following;
    // New messages waiting to be read aloud (the history's texts), each once nothing else is.
    const char *to_read[32];
    int to_read_count;
    float mark_y;         // where the sentence heard now was drawn, or < 0
    const char *saying;   // the text of the message being spoken (a history entry's), or NULL
    double reply_base;    // where the reply being played starts in the player's count of seconds
    // Words taught to be said rightly (pronunciation_panel): the word, as it is said, CMUdict's way, and the
    // words taught, from the computer.
    bool teaching;
    char word[64], say_as[128], dictionary[128], looked_up[64];
    Uint64 word_typed;
    bool say_as_came;     // the computer filled "say it as" in: the field told so when it is next drawn
    char taught[200][2][128];
    int taught_count;
    // The agents to pick from.
    bool picking;
    char agents[MAX_AGENTS][2][128];  // name, and the tab's title
    bool busy[MAX_AGENTS];            // in the middle of a turn
    int agent_count;
    Uint64 asked_agents;              // when the list was last asked for, to keep it current while shown
} app;

// ---- Settings ----

static void settings_path(app *a, char *out, size_t size, const char *name) { SDL_snprintf(out, size, "%s%s", a->dir, name); }

static void load_settings(app *a) {
    char path[1100];
    settings_path(a, path, sizeof path, "settings.txt");
    char *text = SDL_LoadFile(path, NULL);
    SDL_strlcpy(a->port, "22", sizeof a->port);
    SDL_strlcpy(a->avatar, "each", sizeof a->avatar);
    a->volume = 1, a->text_size = 1;
    char *save = NULL;
    for (char *line = text ? SDL_strtok_r(text, "\n", &save) : NULL; line; line = SDL_strtok_r(NULL, "\n", &save)) {
        char *eq = SDL_strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *v = eq + 1;
        if (!SDL_strcmp(line, "host")) SDL_strlcpy(a->host, v, sizeof a->host);
        else if (!SDL_strcmp(line, "user")) SDL_strlcpy(a->user, v, sizeof a->user);
        else if (!SDL_strcmp(line, "port")) SDL_strlcpy(a->port, v, sizeof a->port);
        else if (!SDL_strcmp(line, "host_key")) SDL_strlcpy(a->host_key, v, sizeof a->host_key);
        else if (!SDL_strcmp(line, "always")) a->always = *v == '1';
        else if (!SDL_strcmp(line, "read")) a->read = SDL_clamp(SDL_atoi(v), 0, 2);
        else if (!SDL_strcmp(line, "volume")) a->volume = SDL_clamp((float)SDL_atof(v), 0, 2);
        else if (!SDL_strcmp(line, "text_size")) a->text_size = SDL_clamp((float)SDL_atof(v), TEXT_LEAST, TEXT_MOST);
        else if (!SDL_strcmp(line, "debug")) a->debug = *v == '1';
        else if (!SDL_strcmp(line, "compact")) a->compact = *v == '1';
        else if (!SDL_strcmp(line, "avatar")) SDL_strlcpy(a->avatar, v, sizeof a->avatar);
        else if (!SDL_strcmp(line, "open")) SDL_strlcpy(a->open, v, sizeof a->open);
    }
    SDL_free(text);
}

static void save_settings(app *a) {
    char path[1100], text[920];
    settings_path(a, path, sizeof path, "settings.txt");
    SDL_snprintf(text, sizeof text, "host=%s\nuser=%s\nport=%s\nhost_key=%s\nalways=%d\navatar=%s\nopen=%s\nread=%d\nvolume=%.2f\ncompact=%d\ntext_size=%.2f\n%s", a->host, a->user, a->port, a->host_key, a->always, a->avatar, a->open, a->read, a->volume, a->compact, a->text_size, a->debug ? "debug=1\n" : "");
    SDL_SaveFile(path, text, SDL_strlen(text));
}

static void trim_unread(app *a);

static void remember(app *a, const char *text, const char *who, const char *at, bool mine) {
    // (the oldest going, a count may now be more than its conversation's replies kept)
    bool full = a->count == HISTORY;
    if (full) SDL_free(a->history[0].text), SDL_free(a->history[0].actions), SDL_free(a->history[0].files), SDL_memmove(a->history, a->history + 1, (HISTORY - 1) * sizeof *a->history), a->count--;
    if (full && a->unread_count) trim_unread(a);
    entry *e = &a->history[a->count++];
    *e = (entry){ 0 };  // (a slot taken again after the oldest went holds a copy of the one before it)
    static Uint64 places;
    e->place = ++places;  // (its order down the page, which stays as the oldest go: gp_rich_order)
    e->text = SDL_strdup(text), e->mine = mine;
    SDL_strlcpy(e->who, who, sizeof e->who), SDL_strlcpy(e->at, at, sizeof e->at);
}

// A message's answers from its JSON's "actions", as "ID\tLABEL\n" each; NULL for none.
static char *actions_of(gs_jv o) {
    gs_jv list = gs_json_get(o, "actions");
    if (!gs_json_count(list)) return NULL;
    size_t cap = 1;
    for (gs_jv x = gs_json_first(list); x; x = gs_json_next(x)) cap += SDL_strlen(gs_json_str(gs_json_get(x, "id"), "")) + SDL_strlen(gs_json_str(gs_json_get(x, "label"), "")) + 2;
    char *out = SDL_calloc(1, cap);
    for (gs_jv x = gs_json_first(list); x; x = gs_json_next(x))
        SDL_strlcat(out, gs_json_str(gs_json_get(x, "id"), ""), cap), SDL_strlcat(out, "\t", cap), SDL_strlcat(out, gs_json_str(gs_json_get(x, "label"), ""), cap), SDL_strlcat(out, "\n", cap);
    return out;
}

// A message's pictures from its JSON's "files", as "PATH\tNAME\n" each; NULL for none.
static char *files_of(gs_jv o) {
    gs_jv list = gs_json_get(o, "files");
    if (!gs_json_count(list)) return NULL;
    size_t cap = 1;
    for (gs_jv x = gs_json_first(list); x; x = gs_json_next(x)) cap += SDL_strlen(gs_json_str(gs_json_get(x, "path"), "")) + SDL_strlen(gs_json_str(gs_json_get(x, "name"), "")) + 2;
    char *out = SDL_calloc(1, cap);
    for (gs_jv x = gs_json_first(list); x; x = gs_json_next(x))
        SDL_strlcat(out, gs_json_str(gs_json_get(x, "path"), ""), cap), SDL_strlcat(out, "\t", cap), SDL_strlcat(out, gs_json_str(gs_json_get(x, "name"), ""), cap), SDL_strlcat(out, "\n", cap);
    return out;
}

// Whether a question form's action, the id [id, end), closes the form (submit, chat or cancel, as
// "wakf:REQUEST:submit"), rather than choosing an option ("wakf:REQUEST:QUESTION:OPTION").
static bool form_closes(const char *id, const char *end) {
    int colons = 0;
    for (const char *c = id; c < end; c++) colons += *c == ':';
    return colons < 3;
}

// The newest kept message of `who` with `text`, or NULL.
static entry *kept_message(app *a, const char *who, const char *text, bool mine) {
    for (int i = a->count - 1; i >= 0; i--)
        if (a->history[i].mine == mine && !SDL_strcmp(a->history[i].who, who) && !SDL_strcmp(a->history[i].text, text)) return &a->history[i];
    return NULL;
}

// Lines for the history file and the newest message's number, written together once the frames that have
// come are taken (save_come): on connecting after hours away the computer gives up to 1,000 messages at
// once, and opening both files for each held up the window.
static SDL_IOStream *history_lines;
static char newest_seen[32];

static void add_history_line(const char *line) {
    if (!history_lines) history_lines = SDL_IOFromDynamicMem();
    if (history_lines && line) SDL_WriteIO(history_lines, line, SDL_strlen(line)), SDL_WriteIO(history_lines, "\n", 1);
}

// (the messages before the number, so one lost between the two is given again rather than missed)
static void save_come(app *a) {
    char path[1100];
    if (history_lines) {
        settings_path(a, path, sizeof path, "history.jsonl");
        void *lines = SDL_GetPointerProperty(SDL_GetIOProperties(history_lines), SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, NULL);
        SDL_IOStream *io = lines ? SDL_IOFromFile(path, "ab") : NULL;
        if (io) SDL_WriteIO(io, lines, (size_t)SDL_TellIO(history_lines)), SDL_CloseIO(io);
        SDL_CloseIO(history_lines), history_lines = NULL;
    }
    if (*newest_seen) settings_path(a, path, sizeof path, "seen.txt"), SDL_SaveFile(path, newest_seen, SDL_strlen(newest_seen)), *newest_seen = 0;
}

// A kept message's answers and the one pressed, written again to the history file as an update to it.
static void save_answers(app *a, const entry *e) {
    gs_jval *o = gs_jval_object(), *list = gs_jval_array();
    gs_jval_set(o, "update", gs_jval_bool(true));
    gs_jval_set(o, "who", gs_jval_str(e->who));
    gs_jval_set(o, "text", gs_jval_str(e->text));
    for (const char *x = e->actions; x && *x;) {
        const char *tab = SDL_strchr(x, '\t'), *end = SDL_strchr(x, '\n');
        if (!tab || !end) break;
        char id[600], label[600];
        SDL_snprintf(id, sizeof id, "%.*s", (int)(tab - x), x), SDL_snprintf(label, sizeof label, "%.*s", (int)(end - tab - 1), tab + 1);
        gs_jval *one = gs_jval_object();
        gs_jval_set(one, "id", gs_jval_str(id)), gs_jval_set(one, "label", gs_jval_str(label));
        gs_jval_push(list, one);
        x = end + 1;
    }
    gs_jval_set(o, "actions", list);
    gs_jval_set(o, "chose", gs_jval_num(e->chose));
    if (e->files) {
        gs_jval *files = gs_jval_array();
        for (const char *x = e->files, *tab, *end; (tab = SDL_strchr(x, '\t')) && (end = SDL_strchr(tab, '\n')); x = end + 1) {
            char path[1100], name[1100];
            SDL_snprintf(path, sizeof path, "%.*s", (int)(tab - x), x), SDL_snprintf(name, sizeof name, "%.*s", (int)(end - tab - 1), tab + 1);
            gs_jval *one = gs_jval_object();
            gs_jval_set(one, "path", gs_jval_str(path)), gs_jval_set(one, "name", gs_jval_str(name));
            gs_jval_push(files, one);
        }
        gs_jval_set(o, "files", files);
    }
    char *line = gs_jval_write(o, false);
    gs_jval_free(o);
    add_history_line(line);
    SDL_free(line);
}

static void load_history(app *a) {
    char path[1100];
    settings_path(a, path, sizeof path, "history.jsonl");
    size_t n = 0;
    char *all = SDL_LoadFile(path, &n);
    // (only the newest HISTORY messages are kept, so only the lines from the HISTORY-th message from the
    // end are read, with the answers saved after it; the file, appended to as messages come, is written
    // again as those lines alone once it holds as many again before them)
    char *from = all;
    int messages = 0, before = 0;
    for (char *c = all ? all + n : NULL; c && c-- > all;) {
        if ((c != all && c[-1] != '\n') || *c == '\n' || !SDL_strncmp(c, "{\"update\"", 9)) continue;  // (a message's line starts at c)
        if (messages < HISTORY) messages++, from = c;
        else before++;
    }
    if (before >= HISTORY) SDL_SaveFile(path, from, n - (size_t)(from - all));
    for (char *line = from, *end; line && line < all + n; line = end + 1) {
        if (!(end = SDL_strchr(line, '\n'))) end = all + n;
        gs_json *doc = gs_json_parse(line, (size_t)(end - line));
        if (!doc) continue;
        gs_jv o = gs_json_root(doc);
        const char *text = gs_json_str(gs_json_get(o, "text"), NULL);
        entry *e = NULL;
        if (text && gs_json_bool(gs_json_get(o, "update"), false)) {  // (a kept message's answers, or the one pressed)
            if ((e = kept_message(a, gs_json_str(gs_json_get(o, "who"), ""), text, false))) {
                char *x = actions_of(o), *f = files_of(o);
                if (x) SDL_free(e->actions), e->actions = x;
                if (f) SDL_free(e->files), e->files = f;
                e->chose = (int)gs_json_num(gs_json_get(o, "chose"), e->chose);
            }
        } else if (text) {
            remember(a, text, gs_json_str(gs_json_get(o, "who"), ""), gs_json_str(gs_json_get(o, "at"), ""), gs_json_bool(gs_json_get(o, "mine"), false));
            e = &a->history[a->count - 1];
            e->quiet = gs_json_bool(gs_json_get(o, "quiet"), false), e->actions = actions_of(o), e->files = files_of(o);
            SDL_strlcpy(e->speaker, gs_json_str(gs_json_get(o, "speaker"), ""), sizeof e->speaker);
            SDL_strlcpy(e->harness, gs_json_str(gs_json_get(o, "harness"), ""), sizeof e->harness);
        }
        gs_json_free(doc);
    }
    SDL_free(all);
}

// ---- Conversations ----

// The conversation the picker's "all" opens: every conversation's messages together, each under its
// agent's name, to read; a name opens its own conversation, to answer there.
static const char ALL[] = "*";
static bool is_all(const char *key) { return !SDL_strcmp(key, ALL); }

// The conversation of the agent sent to now.
static const char *here(app *a) { return a->tab[0] ? a->tab : a->target[0] ? a->target : "read back"; }

// The count of a conversation's unseen replies, kept in unread.txt as "COUNT WHO" lines.
static int *unread_of(app *a, const char *who, bool make) {
    for (int i = 0; i < a->unread_count; i++)
        if (!SDL_strcmp(a->unread[i].who, who)) return &a->unread[i].n;
    if (!make || a->unread_count == CONVERSATIONS) return NULL;
    unread *u = &a->unread[a->unread_count++];
    SDL_strlcpy(u->who, who, sizeof u->who), u->n = 0;
    return &u->n;
}

static void save_unread(app *a) {
    char path[1100], text[CONVERSATIONS * 140] = "";
    settings_path(a, path, sizeof path, "unread.txt");
    for (int i = 0; i < a->unread_count; i++)
        if (a->unread[i].n) SDL_snprintf(text + SDL_strlen(text), sizeof text - SDL_strlen(text), "%d %s\n", a->unread[i].n, a->unread[i].who);
    SDL_SaveFile(path, text, SDL_strlen(text));
}

// Each count no larger than the conversation's replies still kept: one whose replies have all gone out
// of the history (its last HISTORY messages) was counted and could not be opened from the list or
// gone to with the count.
static void trim_unread(app *a) {
    bool changed = false;
    for (int u = 0; u < a->unread_count; u++) {
        int kept = 0;
        for (int i = 0; i < a->count && kept < a->unread[u].n; i++)
            if (!a->history[i].mine && !a->history[i].quiet && !SDL_strcmp(a->history[i].who, a->unread[u].who)) kept++;
        if (kept < a->unread[u].n) a->unread[u].n = kept, changed = true;
    }
    if (changed) save_unread(a);
}

static void load_unread(app *a) {
    char path[1100], *save = NULL;
    settings_path(a, path, sizeof path, "unread.txt");
    char *text = SDL_LoadFile(path, NULL);
    for (char *line = text ? SDL_strtok_r(text, "\n", &save) : NULL; line; line = SDL_strtok_r(NULL, "\n", &save)) {
        char *space = SDL_strchr(line, ' ');
        int *n = space ? unread_of(a, space + 1, true) : NULL;
        if (n) *n = SDL_atoi(line);
    }
    SDL_free(text);
    trim_unread(a);
}

// ---- Muted conversations ----

static bool is_muted(app *a, const char *who) {
    for (int i = 0; i < a->muted_count; i++)
        if (!SDL_strcmp(a->muted[i], who)) return true;
    return false;
}

// Whether the conversation shown as `key` shows `who`'s messages: its own, or with "all" every one
// not muted (checked as each frame is drawn, so one muted with "all" open leaves it at once).
static bool shows(app *a, const char *key, const char *who) { return is_all(key) ? !is_muted(a, who) : !SDL_strcmp(who, key); }

static SDL_Mutex *who_lock;
static char muted_now[CONVERSATIONS * 130];  // the muted conversations, a line each, for notifications (heard)

static void save_muted(app *a) {
    char path[1100], text[CONVERSATIONS * 130] = "";
    settings_path(a, path, sizeof path, "muted.txt");
    for (int i = 0; i < a->muted_count; i++) SDL_strlcat(text, a->muted[i], sizeof text), SDL_strlcat(text, "\n", sizeof text);
    SDL_SaveFile(path, text, SDL_strlen(text));
    SDL_LockMutex(who_lock);
    SDL_strlcpy(muted_now, text, sizeof muted_now);
    SDL_UnlockMutex(who_lock);
}

static void load_muted(app *a) {
    char path[1100], *save = NULL;
    settings_path(a, path, sizeof path, "muted.txt");
    char *text = SDL_LoadFile(path, NULL);
    for (char *line = text ? SDL_strtok_r(text, "\n", &save) : NULL; line && a->muted_count < CONVERSATIONS; line = SDL_strtok_r(NULL, "\n", &save))
        SDL_strlcpy(a->muted[a->muted_count++], line, sizeof a->muted[0]);
    SDL_free(text);
    save_muted(a);  // (and for notifications)
}

// Tells the computer, which tells every client ('G', answered with 'U').
static void tell_shared(app *a, const char *key, const char *who, int on) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    gs_jval *o = gs_jval_object();
    gs_jval_set(o, key, gs_jval_str(who));
    if (on >= 0) gs_jval_set(o, "on", gs_jval_bool(on));
    char *json = gs_jval_write(o, false);
    gs_jval_free(o);
    if (json) gp_link_send(a->link, 'G', json, (uint32_t)SDL_strlen(json));
    SDL_free(json);
}

static void toggle_muted(app *a, const char *who) {
    for (int i = 0; i < a->muted_count; i++)
        if (!SDL_strcmp(a->muted[i], who)) {
            SDL_memmove(a->muted[i], a->muted[i + 1], (size_t)(a->muted_count - i - 1) * sizeof a->muted[0]);
            a->muted_count--, save_muted(a), tell_shared(a, "muted", who, false);
            return;
        }
    if (a->muted_count < CONVERSATIONS) SDL_strlcpy(a->muted[a->muted_count++], who, sizeof a->muted[0]), save_muted(a), tell_shared(a, "muted", who, true);
}

// The conversation not muted with the newest unseen reply (`newest`), or with the oldest one still
// unseen, as wakterm's F1 and F2 go to the tabs needing attention; false when none has one.
static bool unseen_conversation(app *a, bool newest, char *out, size_t size) {
    int best = -1;
    for (int u = 0; u < a->unread_count; u++) {
        if (!a->unread[u].n || is_muted(a, a->unread[u].who) || !SDL_strcmp(a->unread[u].who, a->open)) continue;
        // (its unseen replies are its last n replies; where the newest or the oldest of them is)
        int left = a->unread[u].n, at = -1;
        for (int i = a->count - 1; i >= 0 && left > 0; i--) {
            const entry *e = &a->history[i];
            if (e->mine || e->quiet || SDL_strcmp(e->who, a->unread[u].who)) continue;
            if (at < 0 || !newest) at = i;
            left--;
        }
        if (at >= 0 && (best < 0 || (newest ? at > best : at < best))) best = at, SDL_strlcpy(out, a->unread[u].who, size);
    }
    return best >= 0;
}

// The desktop's window minimized or not the one in use: replies are not seen on it meanwhile, so they stay
// unseen, and notify, on the phone (told to the computer as 'G' {"away"}).
static bool away;
static void tell_away(app *a) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    const char *json = away ? "{\"away\":true}" : "{\"away\":false}";
    gp_link_send(a->link, 'G', json, (uint32_t)SDL_strlen(json));
}

static void tell_all(app *a) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    const char *json = is_all(a->open) ? "{\"all\":true}" : "{\"all\":false}";
    gp_link_send(a->link, 'G', json, (uint32_t)SDL_strlen(json));
}

// What is being typed, and the files picked to send with it, kept for each conversation while another
// is open, as chat apps keep drafts: text typed in one goes to that one's agent however the
// conversation is changed (a swipe, the list, the count of unseen replies).
typedef struct { char who[128]; char *typed; char attached[8][1100], attached_name[8][128]; int attached_count; } draft;
static draft *drafts[CONVERSATIONS];

static draft *draft_of(const char *who, bool make) {
    for (int i = 0; i < CONVERSATIONS; i++)
        if (drafts[i] && !SDL_strcmp(drafts[i]->who, who)) return drafts[i];
    for (int i = 0; make && i < CONVERSATIONS; i++)
        if (!drafts[i]) {
            drafts[i] = SDL_calloc(1, sizeof *drafts[i]);
            if (drafts[i]) SDL_strlcpy(drafts[i]->who, who, sizeof drafts[i]->who);
            return drafts[i];
        }
    return NULL;
}

// The open conversation's draft put away and `who`'s taken out, into the box to type in.
static void swap_draft(app *a, const char *who) {
    if (!SDL_strcmp(a->open, who)) return;
    draft *out = (a->typed[0] || a->attached_count) ? draft_of(a->open, true) : draft_of(a->open, false);
    if (out) {
        SDL_free(out->typed), out->typed = SDL_strdup(a->typed);
        SDL_memcpy(out->attached, a->attached, sizeof out->attached), SDL_memcpy(out->attached_name, a->attached_name, sizeof out->attached_name);
        out->attached_count = a->attached_count;
    }
    draft *in = draft_of(who, false);
    SDL_strlcpy(a->typed, in && in->typed ? in->typed : "", sizeof a->typed);
    a->attached_count = in ? in->attached_count : 0;
    if (in) SDL_memcpy(a->attached, in->attached, sizeof a->attached), SDL_memcpy(a->attached_name, in->attached_name, sizeof a->attached_name);
    a->draft_changed = true;
}

// Shows the conversation `who`, its replies seen and its notification taken back, and sends to its
// agent from now on (asked of the computer when connected, and again on connecting).
static void open_conversation(app *a, const char *who) {
    bool was_all = is_all(a->open);
    swap_draft(a, who);
    SDL_strlcpy(a->open, who, sizeof a->open);
    // (every conversation together: the computer counts the replies coming meanwhile as seen; none is
    // seen by opening it, nor is anything else told)
    if (is_all(who) != was_all) tell_all(a);
    if (is_all(who)) { save_settings(a); return; }
    int *n = unread_of(a, who, false);
    if (n && *n) *n = 0, save_unread(a);
    gs_notify_close(who);
    tell_shared(a, "seen", who, -1);
    save_settings(a);
    a->asked[0] = 0;
    if (a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN && SDL_strcmp(who, here(a)) && SDL_strcmp(who, "read back"))
        gp_link_send(a->link, 'T', who, (uint32_t)SDL_strlen(who)), SDL_strlcpy(a->asked, who, sizeof a->asked);
}

// A message of a conversation, kept and shown: what the user sent (to `who`), or an agent's reply.
// (The computer counts the replies unseen, for every client alike: 'U'.)
static void add_message_at(app *a, const char *text, const char *who, const char *at, bool mine, bool quiet, const char *speaker, const char *harness) {
    remember(a, text, who, at, mine);
    a->history[a->count - 1].quiet = quiet;
    SDL_strlcpy(a->history[a->count - 1].speaker, speaker, sizeof a->history[a->count - 1].speaker);
    SDL_strlcpy(a->history[a->count - 1].harness, harness, sizeof a->history[a->count - 1].harness);
    // (an answer in the conversation the note is about ends its "waiting for")
    if (!mine && !quiet && *a->note_for && !SDL_strcmp(who, a->note_for)) a->note[0] = 0;
    if (shows(a, a->open, who)) a->fresh = true;
    gs_jval *o = gs_jval_object();
    gs_jval_set(o, "at", gs_jval_str(at));
    gs_jval_set(o, "who", gs_jval_str(who));
    gs_jval_set(o, "mine", gs_jval_bool(mine));
    if (quiet) gs_jval_set(o, "quiet", gs_jval_bool(true));
    if (*speaker) gs_jval_set(o, "speaker", gs_jval_str(speaker));
    if (*harness) gs_jval_set(o, "harness", gs_jval_str(harness));
    gs_jval_set(o, "text", gs_jval_str(text));
    char *line = gs_jval_write(o, false);
    gs_jval_free(o);
    add_history_line(line);
    SDL_free(line);
}

static void add_message(app *a, const char *text, const char *who, bool mine) {
    SDL_Time now;
    SDL_DateTime d;
    char at[8] = "";
    if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &d, true)) SDL_snprintf(at, sizeof at, "%02d:%02d", d.hour, d.minute);
    add_message_at(a, text, who, at, mine, false, "", "");
}

// ---- Notifications ----

// While the app is behind others its loop is paused, so the link's own thread tells of a reply, or of
// what an agent posted, with a notification; a tap brings the app back.
static SDL_AtomicInt behind;
static char who_now[128];  // the conversation sent to now, for a reply's notification
static char tapped[128];   // the conversation of a notification tapped, for the app to open

// While behind other apps, what came and what was notified, said in phone-debug.log on coming back: the
// frames come, the messages, the notifications shown and failed, and those left out as the user's own or
// Panetone's, or as of a muted conversation.
static SDL_AtomicInt behind_frames, behind_messages, behind_shown, behind_failed, behind_own, behind_muted;
static char behind_note[600];  // that, until it reaches the computer

// Processor time by thread, for finding what spends the battery: each thread's user and system time
// since the last look (from /proc/self/task, on Linux and Android), the busiest first, and the total.
typedef struct { int n; int tid[128]; unsigned long long ticks[128]; Uint64 at; } cpu_mark;

#if defined(SDL_PLATFORM_LINUX) || defined(SDL_PLATFORM_ANDROID)
#include <dirent.h>
#include <unistd.h>
static void cpu_since(cpu_mark *m, char *out, size_t size) {
    struct { char name[32]; unsigned long long d; } t[128];
    int n = 0, tid[128];
    unsigned long long now[128], total = 0;
    DIR *dir = opendir("/proc/self/task");
    for (struct dirent *e; dir && n < 128 && (e = readdir(dir));) {
        if (e->d_name[0] == '.') continue;
        char path[64], stat[512];
        SDL_snprintf(path, sizeof path, "/proc/self/task/%s/stat", e->d_name);
        FILE *f = fopen(path, "r");
        size_t got = f ? fread(stat, 1, sizeof stat - 1, f) : 0;
        if (f) fclose(f);
        stat[got] = 0;
        char *open = SDL_strchr(stat, '('), *close = SDL_strrchr(stat, ')');
        unsigned long long utime = 0, stime = 0;
        if (!open || !close || SDL_sscanf(close + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &utime, &stime) != 2) continue;
        tid[n] = SDL_atoi(e->d_name), now[n] = utime + stime;
        unsigned long long before = 0;
        for (int k = 0; k < m->n; k++)
            if (m->tid[k] == tid[n]) before = m->ticks[k];
        SDL_snprintf(t[n].name, sizeof t[n].name, "%.*s", (int)(close - open - 1), open + 1);
        t[n].d = now[n] >= before ? now[n] - before : 0, total += t[n].d;
        n++;
    }
    if (dir) closedir(dir);
    double tick = 1.0 / (double)sysconf(_SC_CLK_TCK);
    Uint64 at = SDL_GetTicks();
    int len = SDL_snprintf(out, size, "processor %.2f s in %.0f s:", (double)total * tick, m->at ? (double)(at - m->at) / 1000 : 0);
    for (int shown = 0; shown < 5; shown++) {  // (the five busiest)
        int best = -1;
        for (int k = 0; k < n; k++)
            if (t[k].d && (best < 0 || t[k].d > t[best].d)) best = k;
        if (best < 0) break;
        if (len > 0 && (size_t)len < size) len += SDL_snprintf(out + len, size - (size_t)len, " %s %.2f", t[best].name, (double)t[best].d * tick);
        t[best].d = 0;
    }
    m->n = n, m->at = at;
    SDL_memcpy(m->tid, tid, sizeof(int) * (size_t)n), SDL_memcpy(m->ticks, now, sizeof(unsigned long long) * (size_t)n);
}
#else
static void cpu_since(cpu_mark *m, char *out, size_t size) { (void)m; SDL_strlcpy(out, "", size); }
#endif
static cpu_mark minute_cpu, behind_cpu;

// A frame come: the app's loop, which may be waiting long while nothing moves, is woken for it, once
// until it has run (an event, posted from the link's thread).
static SDL_AtomicInt woken;
static Uint32 wake_event;

// Android's word that the network changed (GearActivity, on its own thread): the link is made again on
// the new network at once.
static SDL_AtomicInt network_changed;
#ifdef SDL_PLATFORM_ANDROID
#include <jni.h>
JNIEXPORT void JNICALL Java_org_wakamex_gear_GearActivity_nativeNetworkChanged(JNIEnv *env, jclass c) {
    (void)env, (void)c;
    SDL_SetAtomicInt(&network_changed, 1);
    if (wake_event) {  // (the loop may be waiting seconds while nothing moves)
        SDL_Event e = { .type = wake_event };
        SDL_PushEvent(&e);
    }
}
#endif


static void heard(char type, const char *data, uint32_t len, void *user) {
    (void)user;
    if (wake_event && SDL_CompareAndSwapAtomicInt(&woken, 0, 1)) {
        SDL_Event e = { .type = wake_event };
        SDL_PushEvent(&e);
    }
    if (SDL_GetAtomicInt(&behind)) SDL_AddAtomicInt(&behind_frames, 1);
    if (!SDL_GetAtomicInt(&behind) || (type != 'R' && type != 'Z')) return;
    SDL_AddAtomicInt(&behind_messages, 1);
    char title[160], body[300];
    if (type == 'R') {
        SDL_LockMutex(who_lock);
        SDL_strlcpy(title, who_now[0] ? who_now : "gear", sizeof title);
        SDL_UnlockMutex(who_lock);
        SDL_strlcpy(body, data, sizeof body);
    } else {
        gs_json *doc = gs_json_parse(data, len);
        if (!doc) return;
        gs_jv o = gs_json_root(doc);
        bool shown = !gs_json_bool(gs_json_get(o, "mine"), false) && !gs_json_bool(gs_json_get(o, "quiet"), false);  // (not the user's, nor Panetone's notice)
        SDL_strlcpy(title, gs_json_str(gs_json_get(o, "who"), "gear"), sizeof title);
        SDL_strlcpy(body, gs_json_str(gs_json_get(o, "text"), ""), sizeof body);
        gs_json_free(doc);
        if (!shown) { SDL_AddAtomicInt(&behind_own, 1); return; }
    }
    // (none for a muted conversation: a line of muted_now)
    bool quiet = false;
    size_t n = SDL_strlen(title);
    SDL_LockMutex(who_lock);
    for (const char *x = muted_now; *x && !quiet; x = SDL_strchr(x, '\n') + 1) quiet = !SDL_strncmp(x, title, n) && x[n] == '\n';
    SDL_UnlockMutex(who_lock);
    if (quiet) { SDL_AddAtomicInt(&behind_muted, 1); return; }
    SDL_AddAtomicInt(gs_notify_show(title, title, body) ? &behind_shown : &behind_failed, 1);  // (one for each conversation, its newest message)
}

static void notification_clicked(const char *tag) {
    SDL_LockMutex(who_lock);
    SDL_strlcpy(tapped, tag, sizeof tapped);
    SDL_UnlockMutex(who_lock);
}

// The phone's key: made the first time, then kept where the system keeps secrets.
static bool load_key(app *a) {
    char path[1100];
    settings_path(a, path, sizeof path, "key");
    char *pem = gs_secret_load(path, NULL);
    if (pem) SDL_strlcpy(a->pem, pem, sizeof a->pem), SDL_free(pem);
    else if (!gp_key_new(a->pem, sizeof a->pem) || !gs_secret_save(path, a->pem, SDL_strlen(a->pem))) return false;
    char pub[300];
    if (!gp_key_public(a->pem, "gear-phone", pub, sizeof pub)) return false;
    // As it goes in authorized_keys: the key can run gear's server mode and nothing else.
    SDL_snprintf(a->key_line, sizeof a->key_line, "command=\"gear serve\",restrict %s", pub);
    // The same line in a plain file, for reading it off the phone (adb's run-as) instead of copying it.
    settings_path(a, path, sizeof path, "key.pub");
    SDL_SaveFile(path, a->key_line, SDL_strlen(a->key_line));
    return true;
}

// ---- The connection ----

static void connect_link(app *a) {
    gp_link_close(a->link);
    a->link = NULL;
    if (!a->host[0] || !a->user[0]) return;
    gp_link_config c = { 0 };
    SDL_strlcpy(c.host, a->host, sizeof c.host);
    c.port = SDL_atoi(a->port) > 0 ? SDL_atoi(a->port) : 22;
    SDL_strlcpy(c.user, a->user, sizeof c.user);
    char pub[300];
    gp_key_public(a->pem, "gear-phone", pub, sizeof pub);
    c.key_pem = a->pem, c.key_public = pub;
    SDL_strlcpy(c.host_key, a->host_key, sizeof c.host_key);
    c.seen = a->seen;
    a->link = gp_link_open(&c);
    a->session = 0;  // (a new link counts its connections from 1)
    gp_link_on_frame(a->link, heard, NULL);
    // Online behind other apps too, as gink is (asked while in front, as Android wants).
    static bool kept;
    if (!kept) kept = gs_background_keep("gear", "Connected to your agents");
    a->mood = IDLE;
    a->always_sent = false;
}

static void set_text(char **slot, const char *text) { SDL_free(*slot), *slot = SDL_strdup(text); }

static void parse_agents(app *a, const char *json) {
    gs_json *doc = gs_json_parse(json, SDL_strlen(json));
    a->agent_count = 0;
    for (gs_jv x = doc ? gs_json_first(gs_json_root(doc)) : NULL; x && a->agent_count < MAX_AGENTS; x = gs_json_next(x)) {
        SDL_strlcpy(a->agents[a->agent_count][0], gs_json_str(gs_json_get(x, "name"), ""), 128);
        SDL_strlcpy(a->agents[a->agent_count][1], gs_json_str(gs_json_get(x, "tab"), ""), 128);
        a->busy[a->agent_count] = !SDL_strcmp(gs_json_str(gs_json_get(x, "status"), ""), "busy");
        a->agent_count++;
    }
    gs_json_free(doc);
}

// A text's identity, FNV-1a over its bytes, as the computer names the message it speaks ('L').
static Uint32 text_id(const char *t) {
    Uint32 h = 2166136261u;
    for (; *t; t++) h = (h ^ (Uint8)*t) * 16777619u;
    return h;
}

// The reply's speech comes far faster than it plays (a minute of it in two seconds), and with no end
// to how long a reply is read: it waits as it came, 16-bit at 24 kHz, and goes to the player a few
// seconds ahead of what is heard.
static void feed_speech(app *a) {
    float buf[4096];
    for (int got; gs_stream_buffered(a->play) < 4 && (got = SDL_GetAudioStreamData(a->conv, buf, sizeof buf)) > 0;)
        gs_stream_write(a->play, buf, got / (int)(2 * sizeof(float)));
}

// Seconds of the reply's speech still to be heard.
static double speech_left(app *a) { return gs_stream_buffered(a->play) + SDL_GetAudioStreamQueued(a->conv) / (2.0 * SPEECH_RATE); }

static bool chat_at_end = true;  // the open conversation's page is at its end (not read further back)
static int unseen_below;  // messages come in it while it was read further back
static bool to_newest;    // asked to go to the page's end

// What speech is about to be heard, to the computer's phone-debug.log: why (`how`), and the message it
// is of, its conversation, whether it is folded and how it starts; for finding what was read when it
// should not have been.
static void speech_note(app *a, const char *how, const char *text) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    const entry *e = NULL;
    for (int i = a->count - 1; i >= 0 && !e; i--)
        if (text && (a->history[i].text == text || !SDL_strcmp(a->history[i].text, text))) e = &a->history[i];
    char start[61] = "";
    if (text) SDL_strlcpy(start, text, sizeof start);
    for (char *c = start; *c; c++)
        if (*c == '\n') *c = ' ';
    char line[400];
    int n = SDL_snprintf(line, sizeof line, "speech: %s, open %s, of %s%s%s, \"%s\"", how, a->open, e ? e->who : "no message",
                         e && e->quiet ? " (folded)" : "", e && e->mine ? " (mine)" : "", start);
    gp_link_send(a->link, 'D', line, (uint32_t)SDL_min(n, (int)sizeof line - 1));
}

static void stop_speaking(app *a) {
    gs_stream_flush(a->play);
    SDL_ClearAudioStream(a->conv);
    a->saying = NULL, a->line_count = 0, a->lines_of = NULL, a->coming_count = 0, a->lines_coming = false;
}

// A reply whose speech comes while another's still plays, from `base` in the player's count of seconds:
// queued, or its start updated when it is already; false when the queue is full.
static bool speak_after(app *a, const char *text, double base) {
    int i = 0;
    while (i < a->coming_count && a->coming[i].text != text) i++;
    if (i == a->coming_count) {
        if (i == (int)SDL_arraysize(a->coming)) return false;
        a->coming[i].text = text, a->coming[i].line_count = 0, a->coming_count++;
    }
    a->coming[i].base = base;
    return true;
}

// A message's speaker tapped: the message spoken, in place of what was; tapped while it is spoken, stopped.
static void say_again(app *a, const entry *e) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    bool same = a->saying == e->text;
    if (a->saying || a->mood == SPEAKING) gp_link_send(a->link, 'X', NULL, 0), stop_speaking(a), a->mood = IDLE;
    if (same) return;
    speech_note(a, e->who[0] ? "tapped" : "read as it came", e->text);
    gp_link_send(a->link, 'U', e->text, (uint32_t)SDL_strlen(e->text));
    a->saying = e->text, a->reply_done = false, a->audio_at = SDL_GetTicks();  // (its speech has 2 s to start)
    a->following = true;
    a->reply_base = gs_stream_position(a->play) + speech_left(a);
}

// ---- Pictures ----

static float px, small;  // (the text's sizes, given below with the platform's own)

static SDL_Window *main_window;  // (for the file dialogs)

// The pictures attached to messages, asked of the computer ('I') the first time one is drawn, come in
// pieces ('B', the last 'A'), and kept compressed in gesso's image cache by their path there.
static gs_images *pictures;
static Uint32 asked_pictures[1024];  // the paths asked for, by hash, in this run
static int asked_count;
// (and those come, put in the cache: one is looked up there only once come, since the cache takes a
// name it does not have for an address to download, which fails and is then what it finds by that name)
static Uint32 had_pictures[1024];
static int had_count;

static bool have_picture(const char *path) {
    Uint32 h = SDL_murmur3_32(path, SDL_strlen(path), 0);
    for (int i = 0; i < had_count; i++)
        if (had_pictures[i] == h) return true;
    return false;
}
static char *coming;                 // the picture coming in pieces: its path, a zero byte, its bytes
static size_t coming_len;

static void ask_picture(app *a, const char *path) {
    Uint32 h = SDL_murmur3_32(path, SDL_strlen(path), 0);
    for (int i = 0; i < asked_count; i++)
        if (asked_pictures[i] == h) return;
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN || asked_count == (int)SDL_arraysize(asked_pictures)) return;
    asked_pictures[asked_count++] = h;
    gp_link_send(a->link, 'I', path, (uint32_t)SDL_strlen(path));
}

// A message's file is a video (an MP4, played with gesso's movie player) rather than a picture.
static bool is_video(const char *name) {
    const char *dot = SDL_strrchr(name, '.');
    return dot && !SDL_strcasecmp(dot, ".mp4");
}

// The one video being watched: asked of the computer only when its row is tapped, since a video can
// be tens of MB on a phone's data, its bytes kept while its view is open and let go when it closes.
static struct {
    char path[1100], name[256];
    void *bytes;
    size_t len;
    gs_movie *movie;
    bool sounding, failed;
} the_video;

static void close_video(void) {
    if (the_video.sounding) gs_mix_remove(gs_movie_render, the_video.movie);
    if (the_video.movie) gs_movie_free(the_video.movie);
    SDL_free(the_video.bytes);
    SDL_zero(the_video);
}

static void watch_video(app *a, const char *path, const char *name) {
    close_video();
    SDL_strlcpy(the_video.path, path, sizeof the_video.path), SDL_strlcpy(the_video.name, name, sizeof the_video.name);
    if (a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN) gp_link_send(a->link, 'I', path, (uint32_t)SDL_strlen(path));
    SDL_free(a->viewing), a->viewing = SDL_strdup(path), a->viewing_video = true, a->viewing_picture = false;
}

// A message's file is a sound gesso plays, by its name.
static bool is_sound(const char *name) {
    static const char *const kinds[] = { ".mp3", ".m4a", ".aac", ".ogg", ".opus" };
    const char *dot = SDL_strrchr(name, '.');
    for (size_t i = 0; dot && i < SDL_arraysize(kinds); i++)
        if (!SDL_strcasecmp(dot, kinds[i])) return true;
    return false;
}

// The one sound being played, under its message: asked of the computer when its row is first tapped,
// and kept until another is.
static struct {
    char path[1100];
    void *bytes;
    size_t len;
    gs_sound *sound;
    bool failed;
} the_sound;

static bool sound_playing(void) { return the_sound.sound && gs_sound_playing(the_sound.sound); }
static void stop_speaking(app *a);

static void play_sound(app *a, const char *path) {
    // (what is being read aloud stops, not to be heard over it)
    if (a->saying || a->mood == SPEAKING) gp_link_send(a->link, 'X', NULL, 0), stop_speaking(a), a->mood = IDLE;
    if (!SDL_strcmp(the_sound.path, path) && the_sound.sound) { gs_sound_play(the_sound.sound, !gs_sound_playing(the_sound.sound)); return; }
    if (the_sound.sound) gs_mix_remove(gs_sound_render, the_sound.sound), gs_sound_free(the_sound.sound);
    SDL_free(the_sound.bytes);
    SDL_zero(the_sound);
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    SDL_strlcpy(the_sound.path, path, sizeof the_sound.path);
    gp_link_send(a->link, 'I', path, (uint32_t)SDL_strlen(path));
}

// The sound asked for has come: played at once, its bytes kept for gesso to read.
static void sound_come(const void *data, size_t len) {
    the_sound.bytes = SDL_malloc(len ? len : 1), the_sound.len = len;
    if (the_sound.bytes) SDL_memcpy(the_sound.bytes, data, len);
    the_sound.sound = the_sound.bytes ? gs_sound_open(the_sound.bytes, len, MIX_RATE) : NULL;
    the_sound.failed = !the_sound.sound;
    if (the_sound.sound) gs_mix_add(gs_sound_render, the_sound.sound), gs_sound_play(the_sound.sound, true);
}

// A sound's row under its message: a tap plays and pauses it, and once it has come, a slider under its
// name shows how far it is and moves it. Returns its height.
static float sound_row(gs_ui *ui, app *a, const char *path, const char *name, float x, float y, float w, bool draw, bool live_controls) {
    gs_sound *s = SDL_strcmp(the_sound.path, path) ? NULL : the_sound.sound;
    bool asked = !SDL_strcmp(the_sound.path, path);
    gs_rect r = { x, y, w, px * (s ? 3.8f : 2.2f) };
    if (!draw) return r.h;
    gs_rect top = { r.x, r.y, r.w, px * 2.2f };
    gs_ui_round(ui, r, 6, RAISED);
    gs_ui_outline(ui, r, 6, 1, live_controls && gs_ui_hovered(ui, top) ? ACCENT : BORDER);
    char time[64] = "";
    bool playing = s && gs_sound_playing(s);
    if (s) {
        int now = (int)gs_sound_position(s), all = (int)(gs_sound_length(s) + 0.5);
        SDL_snprintf(time, sizeof time, "%d:%02d / %d:%02d", now / 60, now % 60, all / 60, all % 60);
    } else if (asked) SDL_strlcpy(time, the_sound.failed ? "cannot play it" : "loading", sizeof time);
    gs_rect line = gs_inset(top, 8);
    float time_w = *time ? gs_ui_text(ui, line, time, small, the_sound.failed && asked ? OVER : DIM, 1) + 10 : 0;
    // (the pause sign drawn, as fonts have it as a coloured emoji)
    float bar_w = px * 0.22f, bar_h = px * 0.8f, bar_y = line.y + (line.h - bar_h) / 2;
    if (playing) gs_ui_fill(ui, (gs_rect){ line.x + 1, bar_y, bar_w, bar_h }, TEXT), gs_ui_fill(ui, (gs_rect){ line.x + 1 + bar_w * 2, bar_y, bar_w, bar_h }, TEXT);
    else gs_ui_text(ui, line, "\u25b6", px, TEXT, -1);
    gs_ui_text(ui, (gs_rect){ line.x + px * 1.6f, line.y, line.w - time_w - px * 1.6f, line.h }, name, px, TEXT, -1);
    if (live_controls && gs_ui_clicked(ui, top)) play_sound(a, path);
    if (s) {
        float at = (float)gs_sound_position(s), all = (float)gs_sound_length(s);
        gs_rect bar = { r.x + 10, r.y + px * 2.1f, r.w - 20, px * 1.4f };
        if (!live_controls) gs_ui_progress(ui, (gs_rect){ bar.x, bar.y + bar.h / 2 - 2, bar.w, 4 }, all > 0 ? at / all : 0);
        else if (gs_ui_slider(ui, bar, path, &at, 0, all)) gs_sound_seek(s, at);
        if (playing) gs_ui_wake(ui, 100);
    }
    return r.h;
}

static SDL_Renderer *avatar_ren;

// A piece of a picture come: kept until the last, which puts it in the cache.
static void picture_piece(app *a, const char *data, uint32_t len, bool last) {
    size_t name = SDL_strnlen(data, len);
    if (name == len) return;
    if (coming && SDL_strcmp(coming, data)) SDL_free(coming), coming = NULL, coming_len = 0;  // (another's: the one before was cut off)
    if (!coming) coming = SDL_malloc(name + 1), SDL_memcpy(coming, data, name + 1), coming_len = name + 1;
    char *more = SDL_realloc(coming, coming_len + len - name - 1);
    if (!more) return;
    coming = more, SDL_memcpy(coming + coming_len, data + name + 1, len - name - 1), coming_len += len - name - 1;
    if (!last) return;
    // (the video asked for: opened to play, its bytes kept for the movie to read)
    if (!SDL_strcmp(coming, the_video.path) && !the_video.bytes) {
        the_video.len = coming_len - name - 1, the_video.bytes = SDL_malloc(the_video.len ? the_video.len : 1);
        if (the_video.bytes) SDL_memcpy(the_video.bytes, coming + name + 1, the_video.len);
        the_video.movie = the_video.bytes ? gs_movie_open(the_video.bytes, the_video.len, avatar_ren, gs_mix_rate()) : NULL;
        the_video.failed = !the_video.movie;
        SDL_free(coming), coming = NULL, coming_len = 0;
        return;
    }
    if (!SDL_strcmp(coming, the_sound.path) && !the_sound.bytes) {
        sound_come(coming + name + 1, coming_len - name - 1);
        SDL_free(coming), coming = NULL, coming_len = 0;
        return;
    }
    if (pictures && had_count < (int)SDL_arraysize(had_pictures) && gs_images_put(pictures, coming, coming + name + 1, coming_len - name - 1))
        had_pictures[had_count++] = SDL_murmur3_32(coming, name, 0);
    // (the messages with it laid out again, now at its size)
    for (int i = 0; i < a->count; i++)
        if (a->history[i].files && SDL_strstr(a->history[i].files, coming)) a->history[i].laid_w = 0;
    SDL_free(coming), coming = NULL, coming_len = 0;
}

// A message's pictures under its text, each as wide as the message at most and 400 points tall at
// most: their height, with `draw` drawn at `x, y` (a tap shows one whole). One not come yet is asked
// for and takes no room until it comes.
static float message_pictures(gs_ui *ui, app *a, const entry *e, float x, float y, float w, bool draw, bool live_controls) {
    float h = 0;
    for (const char *f = e->files, *tab, *end; f && (tab = SDL_strchr(f, '\t')) && (end = SDL_strchr(tab, '\n')); f = end + 1) {
        char path[1100];
        SDL_snprintf(path, sizeof path, "%.*s", (int)(tab - f), f);
        // A video: a row to tap, which fetches and plays it.
        char name[256];
        SDL_snprintf(name, sizeof name, "%.*s", (int)(end - tab - 1), tab + 1);
        if (is_video(name)) {
            gs_rect r = { x, y + h, w, px * 2.2f };
            if (draw) {
                gs_ui_round(ui, r, 6, RAISED);
                gs_ui_outline(ui, r, 6, 1, live_controls && gs_ui_hovered(ui, r) ? ACCENT : BORDER);
                char label[300];
                SDL_snprintf(label, sizeof label, "\u25b6  play %s", name);
                gs_ui_text(ui, gs_inset(r, 8), label, px, TEXT, -1);
                if (live_controls && gs_ui_clicked(ui, r)) watch_video(a, path, name);
            }
            h += r.h + 6;
            continue;
        }
        if (is_sound(name)) { h += sound_row(ui, a, path, name, x, y + h, w, draw, live_controls) + 6; continue; }
        int pw, ph;
        if (!pictures || !have_picture(path)) {
            if (pictures) ask_picture(a, path);
            continue;
        }
        if (!gs_images_size(pictures, path, &pw, &ph) || pw <= 0 || ph <= 0) continue;
        float scale = SDL_min(SDL_min(1.0f, w / pw), 400.0f / ph);
        gs_rect r = { x, y + h, pw * scale, ph * scale };
        if (draw) {
            float s = gs_ui_scale(ui);
            SDL_Texture *t = gs_images_get(pictures, path, (int)(r.w * s), (int)(r.h * s));
            if (t) gs_ui_texture(ui, r, t, NULL);
            else gs_ui_fill(ui, r, RAISED);
            if (live_controls && gs_ui_clicked(ui, r)) {
                SDL_free(a->viewing), a->viewing = SDL_strdup(path), a->viewing_picture = true, a->view_x = a->view_y = 0;
                SDL_snprintf(a->viewing_name, sizeof a->viewing_name, "%.*s", (int)(end - tab - 1), tab + 1);
            }
        }
        h += r.h + 6;
    }
    return h;
}

// A picture saved where the system's save dialog says (a file, or on Android a document), from a copy
// of its bytes taken when the dialog opened; how it went shows in the picture's view.
typedef struct { void *bytes; size_t len; } picture_copy;
static SDL_AtomicInt picture_saved;  // 0 nothing yet, 1 saved, 2 not saved, 3 not opened, 4 copied, 5 not copied

static void save_picture(void *user, const char *const *files, int filter) {
    (void)filter;
    picture_copy *c = user;
    if (files && files[0]) {
        SDL_IOStream *io = SDL_IOFromFile(files[0], "wb");
        bool ok = io && SDL_WriteIO(io, c->bytes, c->len) == c->len;
        if (io && !SDL_CloseIO(io)) ok = false;
        SDL_SetAtomicInt(&picture_saved, ok ? 1 : 2);
    }
    SDL_free(c->bytes), SDL_free(c);
}

#ifndef SDL_PLATFORM_ANDROID
// Hands a copy of a picture or video, kept under opened/ in the app's folder until the next start, to the
// program the system opens such files with. The copy's ending is the one its bytes show, never the
// name's, since the system runs some kinds of file rather than showing them.
static void open_copy(app *a, const char *from, const char *name, const void *bytes, size_t len) {
    const unsigned char *b = bytes;
    const char *kind = len > 8 && !SDL_memcmp(b, "\x89PNG", 4) ? "png" : len > 3 && !SDL_memcmp(b, "\xff\xd8\xff", 3) ? "jpg"
                     : len > 6 && !SDL_memcmp(b, "GIF8", 4) ? "gif" : len > 12 && !SDL_memcmp(b, "RIFF", 4) && !SDL_memcmp(b + 8, "WEBP", 4) ? "webp"
                     : len > 12 && !SDL_memcmp(b + 4, "ftyp", 4) ? "mp4" : NULL;
    char path[1600], plain[128];
    SDL_utf8strlcpy(plain, name, sizeof plain);
    char *dot = SDL_strrchr(plain, '.');
    if (dot) *dot = 0;
    for (char *c = plain; *c; c++)
        if ((unsigned char)*c < 32 || SDL_strchr("/\\:*?\"<>|", *c)) *c = '_';
    settings_path(a, path, sizeof path, "opened");
    SDL_CreateDirectory(path);
    size_t n = SDL_strlen(path);
    SDL_snprintf(path + n, sizeof path - n, "/%08x-%s.%s", (unsigned)SDL_murmur3_32(from, SDL_strlen(from), 0), plain, kind ? kind : "");
    // (one opened before is there already, and may be held by the program showing it)
    SDL_PathInfo there;
    bool ok = kind && ((SDL_GetPathInfo(path, &there) && there.size == len) || SDL_SaveFile(path, bytes, len)) && SDL_OpenURL(path);
    if (!ok) SDL_Log("could not open %s: %s", path, kind ? SDL_GetError() : "not a kind of file it knows");
    SDL_SetAtomicInt(&picture_saved, ok ? 0 : 3);
}

// The copies opened in earlier runs, removed; one a program still holds stays until a later start.
static void clear_opened(app *a) {
    char folder[1100], path[1600];
    settings_path(a, folder, sizeof folder, "opened");
    int count = 0;
    char **old = SDL_GlobDirectory(folder, "*", 0, &count);
    for (int i = 0; i < count; i++) SDL_snprintf(path, sizeof path, "%s/%s", folder, old[i]), SDL_RemovePath(path);
    SDL_free(old);
}
#endif

// One frame from the computer, handled.
static void take_frame(app *a, char type, char *data, uint32_t len) {
    switch (type) {
    case 'H': {
        // (a new connection's greeting: what was told on the one before, the conversation open and
        // always-on, is told again, since a computer started again has none of it)
        if (gp_link_session(a->link) != a->session) a->session = gp_link_session(a->link), a->asked[0] = 0, a->always_sent = false, tell_all(a), tell_away(a);
        gs_json *doc = gs_json_parse(data, len);
        if (doc) {
            SDL_strlcpy(a->target, gs_json_str(gs_json_get(gs_json_root(doc), "target"), ""), sizeof a->target);
            SDL_strlcpy(a->tab, gs_json_str(gs_json_get(gs_json_root(doc), "tab"), ""), sizeof a->tab);
            const char *voice = gs_json_str(gs_json_get(gs_json_root(doc), "voice"), "mary");
            // (each voice has its own words taught: the list shown, and the word looked up, for the new one)
            if (SDL_strcmp(voice, a->voice) && a->teaching) gp_link_send(a->link, 'Y', "", 0), a->looked_up[0] = 0;
            SDL_strlcpy(a->voice, voice, sizeof a->voice);
            gs_jv o = gs_json_root(doc);
            SDL_strlcpy(a->hear, gs_json_str(gs_json_get(o, "hear"), ""), sizeof a->hear);
            SDL_strlcpy(a->device, gs_json_str(gs_json_get(o, "device"), ""), sizeof a->device);
            a->hears = (int)gs_json_num(gs_json_get(o, "hears"), 0);
            a->echo = gs_json_bool(gs_json_get(o, "echo"), false);
            // (not while taps here are still being answered, whose greetings would set it back a step)
            if (SDL_GetTicks() - a->countdown_at > 2000) a->countdown = gs_json_num(gs_json_get(o, "countdown"), -1);
        }
        gs_json_free(doc);
        if (a->always && !a->always_sent) gp_link_send(a->link, 'O', "1", 1), a->always_sent = true;
        // The conversation open sends to its agent, asked for once; with none open, the agent's.
        if (!a->open[0]) open_conversation(a, here(a));
        else if (SDL_strcmp(a->open, here(a)) && SDL_strcmp(a->open, "read back") && !is_all(a->open) && SDL_strcmp(a->asked, a->open)) {
            gp_link_send(a->link, 'T', a->open, (uint32_t)SDL_strlen(a->open)), SDL_strlcpy(a->asked, a->open, sizeof a->asked);
            char line[300];  // (to phone-debug.log: which conversation a greeting was answered with)
            int n = SDL_snprintf(line, sizeof line, "greeted on connection %d as %s: sending to %s, which is open", a->session, here(a), a->open);
            gp_link_send(a->link, 'D', line, (uint32_t)SDL_min(n, (int)sizeof line - 1));
        }
        SDL_LockMutex(who_lock);
        SDL_strlcpy(who_now, here(a), sizeof who_now);
        SDL_UnlockMutex(who_lock);
        break;
    }
    case 'Z': {  // a message to show and not speak: an agent's post, a reply from an agent before, one missed
        gs_json *doc = gs_json_parse(data, len);
        if (doc) {
            gs_jv o = gs_json_root(doc);
            const char *text = gs_json_str(gs_json_get(o, "text"), ""), *who = gs_json_str(gs_json_get(o, "who"), "");
            bool mine = gs_json_bool(gs_json_get(o, "mine"), false), quiet = gs_json_bool(gs_json_get(o, "quiet"), false);
            // (one shown already, its number lost with a connection that broke before it came or come
            // before the phone kept numbers, is not shown twice)
            bool had = false;
            for (int i = a->count - 1; i >= 0 && i >= a->count - 200; i--)
                if (a->history[i].mine == mine && !SDL_strcmp(a->history[i].who, who) && !SDL_strcmp(a->history[i].text, text)) had = true;
            if (!had)
                add_message_at(a, text, who, gs_json_str(gs_json_get(o, "at"), ""), mine, quiet,
                               gs_json_str(gs_json_get(o, "speaker"), ""), gs_json_str(gs_json_get(o, "harness"), ""));
            // (its answers to press, on it as new or on the one had, such as a reply come as 'R')
            entry *with = gs_json_count(gs_json_get(o, "actions")) ? kept_message(a, who, text, mine) : NULL;
            if (with && !with->actions) with->actions = actions_of(o), with->laid_w = 0, save_answers(a, with);
            // (and its pictures, the same way)
            entry *pictured = gs_json_count(gs_json_get(o, "files")) ? kept_message(a, who, text, mine) : NULL;
            if (pictured && !pictured->files) pictured->files = files_of(o), pictured->laid_w = 0, save_answers(a, pictured);
            // (read aloud when new, as the setting asks: not one given again on connecting)
            // (with "all" open, "this conversation" is every one)
            bool wanted = a->read == READ_ALL || (a->read == READ_OPEN && shows(a, a->open, who));
            if (!had && !mine && !quiet && wanted && !gs_json_bool(gs_json_get(o, "again"), false) && !SDL_GetAtomicInt(&behind) &&
                a->to_read_count < (int)SDL_arraysize(a->to_read))
                a->to_read[a->to_read_count++] = a->history[a->count - 1].text;
        }
        gs_json_free(doc);
        break;
    }
    case 'B':  // a piece of a picture asked for, more to come
    case 'A':  // a picture asked for, or its last piece
        picture_piece(a, data, len, type == 'A');
        break;
    case 'K': {  // the number of the message just come, kept for asking for what follows it
        long long seq = SDL_strtoll(data, NULL, 10);
        if (seq > a->seen) {
            a->seen = seq;
            SDL_strlcpy(newest_seen, data, sizeof newest_seen);
        }
        break;
    }
    case 'W': {  // always-on: what is being said, and the countdown
        gs_json *doc = gs_json_parse(data, len);
        if (doc) {
            gs_jv o = gs_json_root(doc);
            const char *text = gs_json_str(gs_json_get(o, "text"), ""), *draft = gs_json_str(gs_json_get(o, "draft"), "");
            char *both = SDL_malloc(SDL_strlen(text) + SDL_strlen(draft) + 2);
            SDL_snprintf(both, SDL_strlen(text) + SDL_strlen(draft) + 2, "%s%s%s", text, *text && *draft ? " " : "", draft);
            if (*both) set_text(&a->said, both);
            SDL_free(both);
            a->left = gs_json_num(gs_json_get(o, "left"), -1);
        }
        gs_json_free(doc);
        break;
    }
    case 'M':
        add_message(a, data, here(a), true);
        SDL_free(a->said), a->said = NULL, a->note[0] = 0, a->left = -1;
        if (a->always && a->mood != SPEAKING) a->mood = THINKING;  // (what is being spoken goes on)
        break;
    case 'R':
        set_text(&a->reply, data), a->reply_done = false, a->note[0] = 0, a->audio_at = SDL_GetTicks();
        add_message(a, data, here(a), false);
        speech_note(a, "the reply, spoken by the computer", a->history[a->count - 1].text);
        a->reply_base = gs_stream_position(a->play) + speech_left(a);
        // (spoken as it comes, or after what still plays; followed unless the page is being read
        // further back)
        if (!SDL_GetAtomicInt(&behind)) {
            if (a->saying && speech_left(a) > 0.05) speak_after(a, a->history[a->count - 1].text, a->reply_base);
            else a->saying = a->history[a->count - 1].text, a->following = chat_at_end;
        }
        break;
    case 'I': stop_speaking(a), a->mood = IDLE; break;  // talked over: the computer stopped it
    // (what is happening in the conversation sent to; what failed in the one open)
    case 'S': SDL_strlcpy(a->note, data, sizeof a->note), SDL_strlcpy(a->note_for, here(a), sizeof a->note_for); break;
    case 'F': SDL_strlcpy(a->note, data, sizeof a->note), SDL_strlcpy(a->note_for, a->open, sizeof a->note_for), a->mood = IDLE; break;
    case 'G': parse_agents(a, data); break;
    case 'L': {  // a sentence of what is being spoken, before its speech
        gs_json *doc = gs_json_parse(data, len);
        if (doc && gs_json_num(gs_json_get(gs_json_root(doc), "at"), 0) < 0.001) {
            // A speech's first sentence: of the message whose text it names, its speech starting
            // after what the player holds now. (Its reply may have come while another still played.)
            Uint32 of = (Uint32)gs_json_num(gs_json_get(gs_json_root(doc), "of"), 0);
            const char *text = NULL;
            for (int i = a->count - 1; i >= 0 && !text; i--)
                if (text_id(a->history[i].text) == of) text = a->history[i].text;
            // (behind another's speech still playing: marked once that has been heard)
            a->lines_coming = text && a->saying && a->saying != text && speech_left(a) > 0.05 && speak_after(a, text, gs_stream_position(a->play) + speech_left(a));
            if (!a->lines_coming) {
                a->lines_of = text, a->line_count = 0;
                // (and not queued as well: a reply whose text came while another played was queued then, and
                // its speech, coming once that had played out, starts now; the queued one would later put back
                // its stale start and none of its sentences)
                for (int i = a->coming_count - 1; i >= 0; i--)
                    if (a->coming[i].text == text) SDL_memmove(a->coming + i, a->coming + i + 1, (size_t)(--a->coming_count - i) * sizeof *a->coming);
                a->lines_base = gs_stream_position(a->play) + speech_left(a);
                if (text) a->saying = text;  // (its square, to stop it)
            }
            if (!text) {
                char why[64];
                SDL_snprintf(why, sizeof why, "first sentence of no message here (%u)", (unsigned)of);
                speech_note(a, why, NULL);
            }
        }
        spoken_line *lines = a->lines_coming ? a->coming[a->coming_count - 1].lines : a->lines;
        int *count = a->lines_coming ? &a->coming[a->coming_count - 1].line_count : &a->line_count;
        if (doc && (a->lines_coming || a->lines_of) && *count < (int)SDL_arraysize(a->lines)) {
            gs_jv o = gs_json_root(doc);
            lines[*count].start = (int)gs_json_num(gs_json_get(o, "start"), 0);
            lines[*count].end = (int)gs_json_num(gs_json_get(o, "end"), 0);
            lines[*count].at = gs_json_num(gs_json_get(o, "at"), 0);
            ++*count;
        }
        gs_json_free(doc);
        break;
    }
    case 'J': {  // how a word is said: as taught, and CMUdict's way
        gs_json *doc = gs_json_parse(data, len);
        if (doc && !SDL_strcasecmp(gs_json_str(gs_json_get(gs_json_root(doc), "word"), ""), a->word)) {
            gs_jv o = gs_json_root(doc);
            SDL_strlcpy(a->dictionary, gs_json_str(gs_json_get(o, "dictionary"), ""), sizeof a->dictionary);
            const char *said = gs_json_str(gs_json_get(o, "say"), "");
            if (*said) SDL_strlcpy(a->say_as, said, sizeof a->say_as), a->say_as_came = true;
        }
        gs_json_free(doc);
        break;
    }
    case 'Y': {  // the words taught
        gs_json *doc = gs_json_parse(data, len);
        a->taught_count = 0;
        for (gs_jv x = doc ? gs_json_first(gs_json_root(doc)) : NULL; x && a->taught_count < 200; x = gs_json_next(x), a->taught_count++) {
            SDL_strlcpy(a->taught[a->taught_count][0], gs_json_str(gs_json_get(x, "word"), ""), 128);
            SDL_strlcpy(a->taught[a->taught_count][1], gs_json_str(gs_json_get(x, "say"), ""), 128);
        }
        gs_json_free(doc);
        break;
    }
    case 'U': {  // what is unseen and muted, the same on every client
        gs_json *doc = gs_json_parse(data, len);
        gs_jv o = doc ? gs_json_root(doc) : NULL;
        if (o) {
            int had[CONVERSATIONS];
            for (int i = 0; i < a->unread_count; i++) had[i] = a->unread[i].n, a->unread[i].n = 0;
            int before = a->unread_count;
            for (gs_jv x = gs_json_first(gs_json_get(o, "unseen")); x; x = gs_json_next(x)) {
                int *n = unread_of(a, gs_json_key(x), true);
                if (n) *n = (int)gs_json_num(x, 0);
            }
            // (a conversation's notification taken back once its replies were seen on another client:
            // only where some were unseen, not each that had none, whose new reply's notification it was)
            for (int i = 0; i < before; i++)
                if (had[i] && !a->unread[i].n) gs_notify_close(a->unread[i].who);
            save_unread(a), trim_unread(a);
            cast_count = 0;
            for (gs_jv x = gs_json_first(gs_json_get(o, "characters")); x && cast_count < (int)SDL_arraysize(cast); x = gs_json_next(x)) {
                const char *name = gs_json_str(x, "");
                for (int k = 0; k < AVATARS; k++)
                    if (!SDL_strcmp(avatars[k], name)) SDL_strlcpy(cast[cast_count].who, gs_json_key(x), sizeof cast[0].who), cast[cast_count++].character = k;
            }
            a->muted_count = 0;
            for (gs_jv x = gs_json_first(gs_json_get(o, "muted")); x && a->muted_count < CONVERSATIONS; x = gs_json_next(x))
                SDL_strlcpy(a->muted[a->muted_count++], gs_json_str(x, ""), sizeof a->muted[0]);
            save_muted(a);
        }
        gs_json_free(doc);
        break;
    }
    case 'C': {  // a question form's answers after one was pressed, here or on another client
        gs_json *doc = gs_json_parse(data, len);
        gs_jv o = doc ? gs_json_root(doc) : NULL;
        char pressed[620];
        SDL_snprintf(pressed, sizeof pressed, "%s\t", o ? gs_json_str(gs_json_get(o, "action"), "") : "");
        for (int i = a->count - 1; o && i >= 0; i--) {
            entry *e = &a->history[i];
            const char *at = e->actions ? SDL_strstr(e->actions, pressed) : NULL;
            if (!at || (at != e->actions && at[-1] != '\n')) continue;
            char *now = actions_of(o);
            if (now) SDL_free(e->actions), e->actions = now;
            else {  // (closed: the button that closed it lit, the rest dimmed)
                int k = 1;
                for (const char *x = e->actions; x < at; x++) k += *x == '\n';
                e->chose = k;
            }
            e->laid_w = 0, save_answers(a, e);
            break;
        }
        gs_json_free(doc);
        break;
    }
    case 'D': a->reply_done = true, SDL_FlushAudioStream(a->conv); break;  // (the resampler gives up the last it held back)
    case 'P': {
        SDL_PutAudioStreamData(a->conv, data, (int)len);  // (handed to the player as it plays: feed_speech)
        a->audio_at = SDL_GetTicks();
        if (!a->holding) a->mood = SPEAKING;
        break;
    }
    }
}

static void take_frames(app *a) {
    char type, *data;
    uint32_t len;
    while (a->link && gp_link_take(a->link, &type, &data, &len)) {
        take_frame(a, type, data, len);
        SDL_free(data);
    }
    save_come(a);
    // With no "done" ('D') for 2 s after the last speech, the resampler gives up what it held back, which
    // would otherwise count as speech still to play.
    if (!a->reply_done && a->audio_at && SDL_GetTicks() - a->audio_at > 2000 && SDL_GetAudioStreamQueued(a->conv) > 0) SDL_FlushAudioStream(a->conv);
    feed_speech(a);
    // A reply queued behind another's speech: what is being spoken once the player reaches its start.
    while (a->coming_count && gs_stream_position(a->play) >= a->coming[0].base) {
        a->saying = a->lines_of = a->coming[0].text, a->lines_base = a->coming[0].base, a->following = chat_at_end;
        a->line_count = a->coming[0].line_count;
        SDL_memcpy(a->lines, a->coming[0].lines, (size_t)a->line_count * sizeof *a->lines);
        SDL_memmove(a->coming, a->coming + 1, (size_t)--a->coming_count * sizeof *a->coming);
        if (!a->coming_count) a->lines_coming = false;  // (its sentences still to come are now the current's)
    }
    // Played out, and the computer has said it is done, or sent nothing for 2 s: it makes speech far
    // faster than it plays, so its silence means the reply is over, even when its "done" ('D') never
    // came (a connection that broke while the app was behind others).
    if (speech_left(a) <= 0 && (a->reply_done || SDL_GetTicks() - a->audio_at > 2000)) {
        if (a->mood == SPEAKING) a->mood = IDLE;
        a->saying = NULL, a->coming_count = 0, a->lines_coming = false;
    }
    if (a->mood == THINKING && a->reply && a->reply_done) a->mood = IDLE;
    // The next new message to read, once nothing is being said or heard.
    if (a->to_read_count && !a->saying && a->mood == IDLE && !a->holding && speech_left(a) <= 0) {
        entry e = { .text = (char *)a->to_read[0] };
        SDL_memmove(a->to_read, a->to_read + 1, (size_t)--a->to_read_count * sizeof *a->to_read);
        say_again(a, &e);
        a->following = chat_at_end;  // (not pulled away from what is being read further back)
    }
}

// ---- Talking ----

static bool open_mic(app *a);
static void close_mic(app *a);

// A press on the character records at once, kept on the phone; only once it has been held still for
// HOLD_MS is it a hold, which stops a reply being spoken and sends what was recorded. A drag (scrolling)
// or a press let go sooner drops the recording and changes nothing.
enum { HOLD_MS = 250 };
static bool touch_taken;     // Android took the touch from the app since the press, rather than the finger lifting
static Uint64 talk_samples;  // sent of what the microphone heard since the press

static void begin_press(app *a) {
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    // (the microphone is opened for each press, and closed again when it is let go)
    if (!open_mic(a)) return;
    SDL_ClearAudioStream(a->mic);
    SDL_ResumeAudioStreamDevice(a->mic);
    a->pressing = true;
    a->held_at = SDL_GetTicks();
    touch_taken = false, talk_samples = 0;
}

static void drop_press(app *a) {
    a->pressing = false;
    if (!a->always) close_mic(a);
}

static void start_holding(app *a) {
    a->pressing = false;
    if (a->mood == SPEAKING) gp_link_send(a->link, 'X', NULL, 0), stop_speaking(a);
    a->holding = true;
    a->mood = LISTENING;
    a->note[0] = 0;
}

// What the microphone has: to the computer as it comes, and its level for the character.
static void send_audio(app *a) {
    Sint16 buf[1600];
    for (int got; (got = SDL_GetAudioStreamData(a->mic, buf, sizeof buf)) > 0;) {
        int n = got / 2;
        double sum = 0;
        for (int i = 0; i < n; i++) sum += (double)buf[i] * buf[i];
        float rms = (float)SDL_sqrt(sum / (n ? n : 1)) / 32768.0f;
        a->level = SDL_max(a->level * 0.7f, SDL_min(rms * 8, 1));
        gp_link_send(a->link, 'A', buf, (uint32_t)got);
        talk_samples += (Uint64)n;
    }
}

// Always-on: the microphone streams while nothing is being spoken, so the reply is not heard as the user.
// The microphone is open only while listening: Android counts a paused one as in use, which kept it
// from other apps (a screen recorder said so) and showed it in use.
static void close_mic(app *a) {
    if (a->mic) SDL_DestroyAudioStream(a->mic), a->mic = NULL;
    a->level = 0;
}

static bool open_mic(app *a) {
    if (a->mic) return true;
    const SDL_AudioSpec spec = { SDL_AUDIO_S16, 1, MIC_RATE };
    if (!(a->mic = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, NULL, NULL))) {
        SDL_snprintf(a->note, sizeof a->note, "no microphone: %s", SDL_GetError()), a->note_for[0] = 0;
        return false;
    }
    return true;
}

static void always_listen(app *a) {
    bool open = a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN && a->always_sent;
    // (while a reply plays too: the computer cancels its echo, by the playback reported with each piece,
    // and stops the reply when the user talks over it, as the window does)
    bool listen = a->always && open && !SDL_GetAtomicInt(&behind) && open_mic(a);
    if (!a->mic) return;
    if (listen && SDL_AudioStreamDevicePaused(a->mic)) SDL_ClearAudioStream(a->mic), SDL_ResumeAudioStreamDevice(a->mic);
    if (!listen && !a->holding && !a->pressing) { close_mic(a); return; }
    if (listen) {
        char at[48];
        bool playing = a->mood == SPEAKING && speech_left(a) > 0;
        if (playing) SDL_snprintf(at, sizeof at, "1 %.3f", gs_stream_position(a->play) - a->reply_base);
        else SDL_strlcpy(at, "0", sizeof at);
        gp_link_send(a->link, 'Q', at, (uint32_t)SDL_strlen(at));
        send_audio(a);
    }
}

static void set_always(app *a, bool on) {
    a->always = on;
    save_settings(a);
    if (a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN) gp_link_send(a->link, 'O', on ? "1" : "0", 1), a->always_sent = on;
    a->left = -1;
    if (!on) a->mood = a->mood == SPEAKING ? SPEAKING : IDLE;
}

// Always-on: a tap stops the reply, or sends what has been said without waiting for the countdown.
static void tap_always(app *a) {
    if (a->mood == SPEAKING) gp_link_send(a->link, 'X', NULL, 0), stop_speaking(a), a->mood = IDLE;
    else if (a->left >= 0) gp_link_send(a->link, 'N', NULL, 0), a->left = -1;
}

static void stop_holding(app *a, const char *why) {
    if (!a->holding) return;
    send_audio(a);
    // (to phone-debug.log, for finding why a message was cut off)
    char line[120];
    int len = SDL_snprintf(line, sizeof line, "talk: held %d ms, %d ms of sound, ended by %s", (int)(SDL_GetTicks() - a->held_at), (int)(talk_samples * 1000 / MIC_RATE), why);
    gp_link_send(a->link, 'D', line, (uint32_t)SDL_min(len, (int)sizeof line - 1));
    if (!a->always) close_mic(a);
    a->holding = false;
    a->level = 0;
    // A tap is not speech: under half a second is dropped there too, and said here.
    if (SDL_GetTicks() - a->held_at < 400) { gp_link_send(a->link, 'X', NULL, 0); SDL_strlcpy(a->note, "hold to talk", sizeof a->note), a->note_for[0] = 0; a->mood = IDLE; return; }
    gp_link_send(a->link, 'E', NULL, 0);
    a->mood = THINKING;
}

// ---- Drawing ----

// The agent's character: a round body that breathes, blinks, listens with rings, thinks with its eyes
// up and dots going round, and talks with its mouth.
// Nothing has happened for a while and nothing moves: the character keeps still but for its blink, and
// the busy dot does not pulse, so the screen is drawn only now and then (battery).
static bool resting;

static void character(gs_ui *ui, float cx, float cy, float r, mood m, float t, float level) {
    SDL_FColor body = m == LISTENING ? ACCENT : m == SPEAKING ? OK : m == THINKING ? hex(0x8a7a62) : hex(0x9a8a72);
    float breathe = resting ? 1 : 1 + 0.025f * SDL_sinf(t * 2.2f);
    if (m == LISTENING) {
        // Rings going out, faster and wider with the voice.
        for (int i = 0; i < 3; i++) {
            float phase = SDL_fmodf(t * 1.2f + (float)i / 3, 1);
            gs_ui_opacity(ui, (1 - phase) * 0.5f);
            gs_ui_circle(ui, cx, cy, r * (1.05f + phase * (0.4f + level * 0.5f)), ACCENT);
            gs_ui_circle(ui, cx, cy, r * (1.03f + phase * (0.4f + level * 0.5f)), BACKGROUND);
        }
        gs_ui_opacity(ui, 1);
        breathe = 1 + 0.06f * level + 0.02f * SDL_sinf(t * 9);
    }
    float br = r * breathe;
    gs_ui_circle(ui, cx, cy + br * 0.06f, br, hex(0x1a1612));  // its shadow
    gs_ui_circle(ui, cx, cy, br, body);
    gs_ui_circle(ui, cx - br * 0.45f, cy - br * 0.5f, br * 0.16f, (SDL_FColor){ 1, 1, 1, 0.1f });  // a highlight
    // Eyes: looking up and aside while thinking, wide while listening, shut a moment every few seconds.
    float ex = br * 0.3f, ey = -br * 0.12f, ew = br * 0.13f, eh = br * 0.2f;
    float lookx = 0, looky = 0;
    if (m == THINKING) lookx = br * 0.08f * SDL_sinf(t * 1.3f), looky = -br * 0.08f;
    if (m == LISTENING) eh *= 1.15f;
    float blink = SDL_fmodf(t, 4.1f);
    if (blink < 0.14f) eh = br * 0.03f;
    for (int side = -1; side <= 1; side += 2) {
        gs_rect e = { cx + side * ex - ew / 2 + lookx, cy + ey - eh / 2 + looky, ew, eh };
        gs_ui_round(ui, e, ew / 2, hex(0x161210));
    }
    // The mouth: a smile at rest, an "o" listening, moving while it talks.
    float mw = br * 0.34f, mh = br * 0.07f, my = cy + br * 0.3f;
    if (m == LISTENING) mw = br * 0.16f, mh = br * (0.1f + 0.12f * level);
    if (m == SPEAKING) mh = br * (0.06f + 0.14f * (0.5f + 0.5f * SDL_sinf(t * 13) * SDL_sinf(t * 5.3f)));
    if (m == THINKING) mw = br * 0.2f;
    gs_ui_round(ui, (gs_rect){ cx - mw / 2, my - mh / 2, mw, mh }, SDL_min(mw, mh) / 2, hex(0x161210));
    if (m == THINKING) {
        for (int i = 0; i < 3; i++) {
            float a = t * 3 + (float)i * 2.094f;
            gs_ui_circle(ui, cx + SDL_cosf(a) * br * 1.25f, cy + SDL_sinf(a) * br * 1.25f, br * 0.05f, DIM);
        }
    }
}

// ---- The characters ----

// The drawn characters (assets/avatars, named in characters.h), each four
// frames of the same size and place: at rest, blinking, speaking and listening; and four of thinking.
// (frame 4 to 7 are the thinking ones, THINK + 0 to 3)
enum { REST = 0, BLINK, SPEAK, LISTEN, THINK, FRAMES = 8 };
static SDL_Texture *frames[AVATARS][FRAMES];
static bool tried[AVATARS][FRAMES];
// The agent harnesses' logos (assets/harness), beside a room member's messages.
// (and "muted", the struck-through bell beside a muted conversation, kept with them)
static const char *const harnesses[] = { "claude", "codex", "gemini", "agy", "opencode", "devin", "zcode", "muse", "endchat", "muted" };
enum { HARNESSES = 10 };
static SDL_Texture *logos[HARNESSES];

static SDL_Texture *logo_of(const char *harness) {
    for (int i = 0; i < HARNESSES; i++)
        if (!SDL_strcmp(harnesses[i], harness)) return logos[i];
    return NULL;
}

// Each frame of a character is loaded the first time it is drawn (frame_of), not all on starting: with
// dozens of characters, every frame at once would take some 200 MB of a phone's graphics memory, and
// the settings' grid of characters, which draws only their resting frames, would wait for all of them.

static SDL_Texture *frame_of(int i, int k) {
    if (i < 0 || i >= AVATARS || !avatar_ren) return NULL;
    if (!tried[i][k]) {
        tried[i][k] = true;
        static const char *const states[] = { "rest", "blink", "speak", "listen", "think1", "think2", "think3", "think4" };
        char path[1100];
        // (in a folder beside the program, or beside it, as an update to the desktop's app puts them)
        SDL_snprintf(path, sizeof path, "%savatars/%s-%s.png", SDL_GetBasePath(), avatars[i], states[k]);
        SDL_Surface *img = SDL_LoadPNG(path);
        if (!img) SDL_snprintf(path, sizeof path, "%s%s-%s.png", SDL_GetBasePath(), avatars[i], states[k]), img = SDL_LoadPNG(path);
        if (img) {
            frames[i][k] = SDL_CreateTextureFromSurface(avatar_ren, img);
            SDL_SetTextureScaleMode(frames[i][k], SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(img);
        }
    }
    return frames[i][k];
}

static void load_avatars(SDL_Renderer *ren) {
    avatar_ren = ren;
    for (int i = 0; i < HARNESSES; i++) {
        char path[1100];
        SDL_snprintf(path, sizeof path, "%savatars/harness-%s.png", SDL_GetBasePath(), harnesses[i]);
        SDL_Surface *img = SDL_LoadPNG(path);
        if (!img) SDL_snprintf(path, sizeof path, "%sharness-%s.png", SDL_GetBasePath(), harnesses[i]), img = SDL_LoadPNG(path);
        if (!img) continue;
        logos[i] = SDL_CreateTextureFromSurface(ren, img);
        SDL_SetTextureScaleMode(logos[i], SDL_SCALEMODE_LINEAR);
        SDL_DestroySurface(img);
    }
}

static int avatar_index(const char *name) {
    for (int i = 0; i < AVATARS; i++) if (!SDL_strcmp(avatars[i], name)) return i;
    return 0;
}

// The character a conversation is shown with: with "each" chosen in the settings, its own, as the
// computer gave it ('U' "characters": no two alike while there are enough), or before that, picked from
// its name (FNV-1a); otherwise the one chosen.
static bool each_agent(const app *a) { return !SDL_strcmp(a->avatar, "each"); }
static int character_of(const app *a, const char *who) {
    if (!each_agent(a)) return avatar_index(a->avatar);
    for (int i = 0; i < cast_count; i++)
        if (!SDL_strcmp(cast[i].who, who)) return cast[i].character;
    Uint32 h = 2166136261u;
    for (const char *c = who; *c; c++) h = (h ^ (Uint8)*c) * 16777619u;
    return (int)(h % AVATARS);
}

// The chosen character in its frame for the mood: listening while it listens, the mouth opening and
// closing while it speaks, blinking every few seconds otherwise; rings out from it while listening,
// dots round it while thinking, and breathing all the time. False when its frames are not there, for
// the drawn face instead.
static bool avatar(gs_ui *ui, int which, float cx, float cy, float r, mood m, float t, float level) {
    if (!frame_of(which, REST)) return false;
    float breathe = resting ? 1 : 1 + 0.02f * SDL_sinf(t * 2.2f);
    if (m == LISTENING) {
        for (int i = 0; i < 3; i++) {
            float phase = SDL_fmodf(t * 1.2f + (float)i / 3, 1);
            gs_ui_opacity(ui, (1 - phase) * 0.45f);
            gs_ui_circle(ui, cx, cy, r * (0.95f + phase * (0.45f + level * 0.5f)), ACCENT);
            gs_ui_circle(ui, cx, cy, r * (0.93f + phase * (0.45f + level * 0.5f)), BACKGROUND);
        }
        gs_ui_opacity(ui, 1);
        breathe = 1 + 0.05f * level + 0.015f * SDL_sinf(t * 9);
    }
    bool blinking = SDL_fmodf(t, 4.1f) < 0.14f;
    int k = REST;
    if (m == LISTENING) k = LISTEN;
    else if (m == SPEAKING && SDL_sinf(t * 13) * SDL_sinf(t * 5.3f) > 0.05f) k = SPEAK;
    else if (blinking) k = BLINK;
    float bob = m == THINKING ? r * 0.03f * SDL_sinf(t * 3) : 0, size = 2 * r * breathe;
    // Thinking, with its frames: looking up one way and the other, eyes closed, about to speak, in turn.
    // (only the frames shown are loaded: a conversation swiped in, at rest, needs one)
    bool poses = m == THINKING && frame_of(which, THINK) && frame_of(which, THINK + 1) && frame_of(which, THINK + 2) && frame_of(which, THINK + 3);
    SDL_Texture *shown = frame_of(which, k) ? frame_of(which, k) : frame_of(which, REST);
    if (m == THINKING && poses) {
        static const int order[] = { 0, 1, 0, 1, 2, 2, 3, 0 };
        shown = frame_of(which, THINK + order[(int)(t / 0.5f) % 8]);
    }
    gs_ui_texture(ui, (gs_rect){ cx - size / 2, cy - size / 2 + bob, size, size }, shown, NULL);
    if (m == THINKING && !poses)
        for (int i = 0; i < 3; i++) {
            float ang = t * 3 + (float)i * 2.094f;
            gs_ui_circle(ui, cx + SDL_cosf(ang) * r * 1.15f, cy + SDL_sinf(ang) * r * 1.15f, r * 0.05f, DIM);
        }
    return true;
}

// The conversation of the message being read aloud, or NULL when none is (or it is not known).
static const char *read_in(app *a) {
    const char *text = a->lines_of ? a->lines_of : a->saying;
    if (a->mood != SPEAKING || !text) return NULL;
    for (int i = a->count - 1; i >= 0; i--)
        if (a->history[i].text == text) return a->history[i].who;
    return NULL;
}

// Whether what is being read aloud is of another conversation than the one open.
static bool read_elsewhere(app *a) {
    const char *who = read_in(a);
    return who && SDL_strcmp(who, a->open);
}

// The note, when it is about the conversation open (or about none in particular).
static const char *note_here(app *a) { return a->note[0] && (!a->note_for[0] || !SDL_strcmp(a->note_for, a->open)) ? a->note : NULL; }

static const char *hint(app *a, char *buf, size_t size) {
    char why[256] = "";
    gp_link_state st = a->link ? gp_link_status(a->link, why, sizeof why) : GP_FAILED;
    if (!a->link) return "set up the computer in settings";
    if (st == GP_CONNECTING) return SDL_snprintf(buf, size, "%s…", why), buf;
    if (st == GP_FAILED) return SDL_snprintf(buf, size, "%s", why), buf;
    // (a file going up before its message, which comes back shown once all of it has gone)
    size_t queued = gp_link_queued(a->link);
    if (queued > 64 * 1024) return SDL_snprintf(buf, size, "sending: %.1f MB to go", (double)queued / (1024 * 1024)), buf;
    if (a->always) {
        if (a->mood == SPEAKING && read_elsewhere(a)) return SDL_snprintf(buf, size, "reading %s: talk or tap to stop", read_in(a)), buf;
        if (a->mood == SPEAKING) return "speaking: talk or tap to stop";
        if (a->mood == THINKING) return note_here(a) ? note_here(a) : "sent";
        if (a->left >= 0) return SDL_snprintf(buf, size, "sending in %.0f s: tap to send now", SDL_ceil(a->left)), buf;
        return note_here(a) ? note_here(a) : "listening";
    }
    switch (a->mood) {
    case LISTENING: return "listening: let go to send";
    case THINKING: return note_here(a) ? note_here(a) : "hearing…";
    case SPEAKING:
        if (read_elsewhere(a)) return SDL_snprintf(buf, size, "reading %s: tap to stop", read_in(a)), buf;
        return "speaking: tap to stop, hold to talk over it";
    default: return note_here(a) ? note_here(a) : "hold to talk";
    }
}

// The text's size, and the secondary text's (dim): on the phone 18 points both, to be read easily; on
// the desktop gink's, 15 points and 13, read closer up on a bigger screen.
// Both scaled by the text size chosen in the settings (set_text_size).
#ifdef SDL_PLATFORM_ANDROID
enum { PX = 18, SMALL = 18 };
#else
enum { PX = 15, SMALL = 13 };
#endif
static float px = PX, small = SMALL;

// The text at `size` times the platform's own, gesso's controls' too; the messages laid out again.
static void set_text_size(gs_ui *ui, app *a, float size) {
    px = PX * size, small = SMALL * size;
    gs_ui_style *style = gs_ui_style_of(ui);
    style->text_px = style->small_px = px, style->row = px * 2.2f;
    for (int i = 0; i < a->count; i++) a->history[i].laid_w = 0;
}
static gs_rect character_area;  // where the character was drawn, which holding down on starts listening

// The conversations to open: those with messages, the newest first, then the agents without one yet.
typedef struct { const char *who; int last; int agent; } topic;  // last: its newest message, or -1

static int agent_of(app *a, const char *who) {
    for (int i = 0; i < a->agent_count; i++)
        if (!SDL_strcmp(a->agents[i][1][0] ? a->agents[i][1] : a->agents[i][0], who)) return i;
    return -1;
}

// Whether an agent is mid-turn (a dot pulsing) or done (a still one), centred on (cx, cy).
static void turn_dot(gs_ui *ui, float cx, float cy, bool busy) {
    if (busy) {
        float pulse = resting ? 1 : 0.5f + 0.5f * SDL_sinf((float)SDL_GetTicks() / 1000.0f * 5.0f);
        gs_ui_circle(ui, cx, cy, px * 0.3f, (SDL_FColor){ ACCENT.r, ACCENT.g, ACCENT.b, 0.25f + 0.35f * pulse });
        gs_ui_circle(ui, cx, cy, px * 0.18f, ACCENT);
    } else gs_ui_circle(ui, cx, cy, px * 0.18f, OK);
}

// The agent list asked for again every 3 s while what is shown has turn dots, for which are mid-turn.
static void keep_agents_current(app *a) {
    if (a->link && SDL_GetTicks() - a->asked_agents >= 3000 && gp_link_status(a->link, NULL, 0) == GP_OPEN)
        gp_link_send(a->link, 'L', NULL, 0), a->asked_agents = SDL_GetTicks();
}

static int topics(app *a, topic *out, int max) {
    int n = 0;
    for (int i = a->count - 1; i >= 0 && n < max; i--) {
        int k = 0;
        while (k < n && SDL_strcmp(out[k].who, a->history[i].who)) k++;
        if (k == n) out[n++] = (topic){ a->history[i].who, i, agent_of(a, a->history[i].who) };
    }
    for (int i = 0; i < a->agent_count && n < max; i++) {
        const char *who = a->agents[i][1][0] ? a->agents[i][1] : a->agents[i][0];
        int k = 0;
        while (k < n && SDL_strcmp(out[k].who, who)) k++;
        if (k == n) out[n++] = (topic){ who, -1, i };
    }
    return n;
}

// The next conversation in the list after the open one (`step` 1) or before it (-1), going round, with
// replies unseen, passing muted ones by.
static bool next_unread(app *a, int step, char *out, size_t size) {
    static topic list[256];
    int n = topics(a, list, 256), at = step > 0 ? -1 : n;  // (from "all", which is not in the list: from its start or end)
    for (int i = 0; i < n; i++)
        if (!SDL_strcmp(list[i].who, a->open)) at = i;
    for (int k = 1; k <= n; k++) {
        const char *who = list[(at + k * step + 2 * n) % n].who;
        int *unseen = unread_of(a, who, false);
        if (unseen && *unseen && SDL_strcmp(who, a->open) && !is_muted(a, who)) return SDL_strlcpy(out, who, size), true;
    }
    return false;
}

// How well a conversation matches what is typed: by its own name before its agent's, which many can
// share the start of ("ghost_claude2"); in each at the start before inside, and its whole name first of
// all. Last, by letters of its own name in order with others between ("mgod" for "machinegod").
// 0 not at all.
enum { TOPIC_RANKS = 6 };
static int topic_rank(app *a, const topic *c, const char *typed) {
    const char *name = c->agent >= 0 ? a->agents[c->agent][0] : "";
    size_t n = SDL_strlen(typed);
    if (!n || !SDL_strcasecmp(c->who, typed)) return TOPIC_RANKS;
    if (!SDL_strncasecmp(c->who, typed, n)) return 5;
    if (SDL_strcasestr(c->who, typed)) return 4;
    if (!SDL_strncasecmp(name, typed, n)) return 3;
    if (SDL_strcasestr(name, typed)) return 2;
    for (const char *x = c->who; *x && *typed; x++)
        if (SDL_tolower((unsigned char)*x) == SDL_tolower((unsigned char)*typed)) typed++;
    return *typed ? 0 : 1;
}

// Where the list was drawn, and whether a tap went down and up outside it, which closes it.
static gs_rect picker_area;
static bool tapped_outside;

// The finger or button down now: where and when it went down, whether it has moved, and whether a
// long press has already been taken from it (which is then not a tap too).
static struct { float x, y; Uint64 at; bool down, moved, held; } finger;
enum { LONG_PRESS_MS = 500 };

// The conversations, narrowed by what is typed in the field above them and scrolled with a finger: each
// with its unseen replies and its newest message. A tap opens one, Up and Down choose one for Enter to
// open (the first, until then), and back or "close" leaves the list.
static void picker(gs_ui *ui, app *a, gs_rect area) {
    static char typed[64];
    static int selected;
    enum { MOST = HISTORY < 256 ? HISTORY : 256 };
    static topic all[MOST], shown[MOST];
    int count = topics(a, all, MOST), n = 0;
    for (int best = TOPIC_RANKS; best >= 1; best--)
        for (int i = 0; i < count; i++)
            if (topic_rank(a, &all[i], typed) == best) shown[n++] = all[i];
    // The order is kept while the list is open and the search unchanged: a message coming meanwhile
    // would move the rows under the finger, and a tap meant for one open the next. One new since goes
    // at the end.
    static char kept[MOST][128], kept_for[64];
    static int kept_n;
    static Uint64 drawn_at;  // (newly open when it was not drawn just before)
    if (SDL_GetTicks() - drawn_at > 250 || SDL_strcmp(kept_for, typed)) selected = 0;
    if (SDL_GetTicks() - drawn_at > 250 || SDL_strcmp(kept_for, typed)) {
        for (int i = 0; i < n; i++) SDL_strlcpy(kept[i], shown[i].who, sizeof kept[i]);
        kept_n = n, SDL_strlcpy(kept_for, typed, sizeof kept_for);
    } else {
        static topic now[MOST];
        int m = 0;
        for (int k = 0; k < kept_n; k++)
            for (int i = 0; i < n; i++)
                if (!SDL_strcmp(shown[i].who, kept[k])) { now[m++] = shown[i]; break; }
        for (int i = 0; i < n; i++) {
            bool had = false;
            for (int k = 0; k < kept_n && !had; k++) had = !SDL_strcmp(shown[i].who, kept[k]);
            if (!had && m < MOST) now[m++] = shown[i];
        }
        SDL_memcpy(shown, now, (size_t)m * sizeof *now), n = m;
    }
    gs_rect m = gs_ui_modal_begin(ui, area.w - 24, area.h * 0.85f);
    picker_area = m;
    gs_rect in = gs_inset(m, 12);
    gs_rect head = gs_cut_top(&in, px * 2);
    gs_rect close = gs_cut_right(&head, gs_ui_text_width(ui, "close", px) + 16);
    gs_ui_text(ui, close, "close", px, gs_ui_hovered(ui, close) ? ACCENT : TEXT, 1);
    // ("all" beside it: every conversation's messages together)
    gs_rect everything = gs_cut_right(&head, gs_ui_text_width(ui, "all", px) + 24);
    gs_ui_text(ui, everything, "all", px, gs_ui_hovered(ui, everything) || is_all(a->open) ? ACCENT : TEXT, 1);
    gs_ui_text(ui, head, "Conversations", px, DIM, -1);
    // (with a keyboard, the search field has it from the frame the list opens, however it was opened, so
    // typing searches at once; on the phone, where that would bring up the keyboard over the list, a tap does)
#ifndef SDL_PLATFORM_ANDROID
    if (SDL_GetTicks() - drawn_at > 250) gs_ui_focus(ui, "pick");
#endif
    drawn_at = SDL_GetTicks();
    gs_ui_field(ui, gs_cut_top(&in, px * 2.4f), "pick", typed, sizeof typed, "search conversations and agents");
    gs_cut_top(&in, 8);
    bool done = gs_ui_clicked(ui, close) || gs_ui_key(ui, SDLK_AC_BACK, 0) || gs_ui_key(ui, SDLK_ESCAPE, 0) || tapped_outside;
    if (gs_ui_clicked(ui, everything)) open_conversation(a, ALL), done = true;
    keep_agents_current(a);
    const char *chosen = NULL;
    if (!n) gs_ui_text(ui, gs_cut_top(&in, px * 2), count ? "nothing matches" : "looking for agents…", px, DIM, -1);
    else {
        float row_h = px * 1.4f + small * 1.4f + 16;
        selected = SDL_clamp(selected, 0, n - 1);
        gs_ui_list_keys_from(ui, "pick");
        gs_ui_rows rows = gs_ui_list(ui, in, "conversations", n, row_h, &selected);
        if (rows.activated && !finger.held) chosen = shown[selected].who;
        bool keyboard = gs_ui_focused(ui, "pick") || gs_ui_focused(ui, "conversations");
        for (int k = rows.first; k < rows.end; k++) {
            const topic *c = &shown[k];
            // (the one Enter opens, while there is a keyboard to press it on)
            if (k == selected && keyboard) gs_ui_round(ui, (gs_rect){ in.x, rows.y + k * row_h + 2, in.w, row_h - 4 }, 6, BORDER);
            gs_rect row = gs_inset((gs_rect){ in.x, rows.y + k * row_h, in.w, row_h }, 8);
            // (held on for half a second: muted, or unmuted, and not opened)
            if (finger.down && !finger.moved && !finger.held && SDL_GetTicks() - finger.at >= LONG_PRESS_MS && gs_rect_contains(row, finger.x, finger.y))
                toggle_muted(a, c->who), finger.held = true;
            int *unseen = unread_of(a, c->who, false);
            if (unseen && *unseen) {
                char count_text[16];
                SDL_snprintf(count_text, sizeof count_text, "%d", *unseen);
                float d = small * 1.5f, w = SDL_max(d, gs_ui_text_width(ui, count_text, small) + 10);
                gs_rect badge = { row.x + row.w - w, row.y + (row.h - d) / 2, w, d };
                gs_ui_round(ui, badge, d / 2, is_muted(a, c->who) ? RAISED : ACCENT);  // (a muted one's dim)
                gs_ui_text(ui, badge, count_text, small, is_muted(a, c->who) ? DIM : BACKGROUND, 0);
                row.w -= w + 8;
            }
            // (each agent with its own character: that character, at the row's left)
            if (each_agent(a)) {
                gs_rect face = gs_cut_left(&row, row.h);
                SDL_Texture *f = frame_of(character_of(a, c->who), REST);
                if (f) gs_ui_texture(ui, face, f, NULL);
                gs_cut_left(&row, 8);
            }
            gs_rect top = gs_cut_top(&row, px * 1.4f);
            // Whether its agent is mid-turn (a dot pulsing) or done (a still one); none without an agent.
            gs_rect mark = gs_cut_left(&top, px);
            if (c->agent >= 0) turn_dot(ui, mark.x + px * 0.3f, mark.y + mark.h / 2, a->busy[c->agent]);
            // The conversation's name first; its agent's, dim, in what is left of the line (cut short to
            // fit, and left out with less than a few letters' room).
            float title_w = gs_ui_text(ui, top, c->who, px, !SDL_strcmp(c->who, a->open) ? ACCENT : unseen && *unseen ? BRIGHT : TEXT, -1);
            if (is_muted(a, c->who) && logo_of("muted")) {  // (muted: a struck-through bell after its name)
                float s = px * 1.0f;
                gs_ui_texture(ui, (gs_rect){ top.x + title_w + 6, top.y + (top.h - s) / 2, s, s }, logo_of("muted"), NULL);
                title_w += s + 8;
            }
            gs_rect rest = { top.x + title_w + 12, top.y, top.w - title_w - 12, top.h };
            if (c->agent >= 0 && SDL_strcmp(c->who, a->agents[c->agent][0]) && rest.w >= small * 5)
                gs_ui_text(ui, rest, a->agents[c->agent][0], small, DIM, 1);
            char preview[200];
            if (c->last >= 0) {
                const entry *e = &a->history[c->last];
                SDL_snprintf(preview, sizeof preview, "%s%s%s", e->at, e->mine ? "  you: " : "  ", e->text);
                for (char *q = preview; *q; q++)
                    if (*q == '\n') *q = ' ';
            } else SDL_strlcpy(preview, c->agent >= 0 ? "no messages yet" : "", sizeof preview);
            gs_ui_text(ui, gs_cut_top(&row, small * 1.4f), preview, small, DIM, -1);
        }
        gs_ui_list_end(ui);
        if (gs_ui_key(ui, SDLK_RETURN, 0)) chosen = shown[selected].who;
    }
    if (chosen) open_conversation(a, chosen), done = true;
    if (done) a->picking = false, typed[0] = 0, selected = 0;
    gs_ui_modal_end(ui);
#ifndef SDL_PLATFORM_ANDROID
    if (chosen) gs_ui_focus(ui, "compose");  // (with a keyboard, typed into the conversation chosen at once)
#endif
}

// The sentence of `text` heard now, as bytes [*start, *end) of it: the last whose speech has begun,
// its end brought back over the spaces and list marks before the next. False when none is.
static bool heard_now(app *a, const char *text, int *start, int *end) {
    if (a->lines_of != text || !a->line_count || a->mood != SPEAKING) return false;
    double t = gs_stream_position(a->play) - a->lines_base;
    int k = -1;
    for (int i = 0; i < a->line_count; i++)
        if (a->lines[i].at <= t) k = i;
    if (k < 0) return false;
    int len = (int)SDL_strlen(text), b = SDL_clamp(a->lines[k].end, 0, len);
    *start = SDL_clamp(a->lines[k].start, 0, b);
    for (;;) {
        while (b > *start && SDL_strchr(" \t\n", text[b - 1])) b--;
        int line = b;  // a line of nothing but a list or quote mark: the next item's, not this sentence's
        while (line > *start && text[line - 1] != '\n') line--;
        if (line == *start || b - line > 3 || !SDL_strchr("-*+>#", text[line])) break;
        b = line;
    }
    *end = b;
    return *end > *start;
}

// Drawing the conversation beside the open one, as a swipe brings it in: nothing in it takes a tap.
static bool preview;

// One message as the log draws it: a bar down its left, amber for an agent and dim for the user; a line
// with a small mark (the agent's character, or a round "you"), who and when; then the text, the user's
// dimmed. Returns its height; draws nothing when `draw` is false.
static float message_block(gs_ui *ui, app *a, gs_rect at, const entry *e, bool live, bool draw) {
    float head = small * 1.7f, pad = 8, w = at.w - pad - 4;
    const char *text = e->text;
    // Who it is from, as its header and a copy of several messages name them: in "all", the user's own
    // with which conversation it went to. (What is being said now has no time yet.)
    bool notice = e->quiet && !(e->actions && *e->actions), everything = !preview && is_all(a->open);
    const char *when = e->at[0] ? e->at : "now";
    char label[200], heading[220];
    if (everything && e->mine) SDL_snprintf(label, sizeof label, "you \u2192 %s", e->who);
    else SDL_snprintf(label, sizeof label, "%s", notice ? "Panetone" : e->mine ? "you" : *e->speaker ? e->speaker : e->who);
    SDL_snprintf(heading, sizeof heading, "%s, %s", label, when);
    gp_rich_order(e->place, heading);
    // Panetone's receipt or notice: dim, without a mark, a header or a speaker, folded to its first
    // line ("…" when there is more), which a tap unfolds and folds again. One with answers to press, as
    // Panetone's notice that an agent still waits for an answer, is drawn as a message, its buttons under it.
    if (notice) {
        float time_w = gs_ui_text_width(ui, e->at, small) + 8, line = gs_ui_text_height(ui, "0", px, 1e6f) + 4;
        size_t first = strcspn(text, "\n");
        const char *rest = text + first;
        while (*rest == '\n') rest++;
        gp_rich_style q = { px, 11, DIM, DIM, BORDER, (SDL_FColor){ 1, 1, 1, 0.03f }, DIM, (SDL_FColor){ 0, 0, 0, 0 } };
        float more = e->unfolded && *rest ? gp_rich(ui, (gs_rect){ 0, 0, w, 0 }, rest, &q, false) + 4 : 0;
        float h = line + more + 6;
        if (!draw) return h;
        gs_ui_fill(ui, (gs_rect){ at.x, at.y, 2, h - 4 }, BORDER);
        char head[400];
        SDL_snprintf(head, sizeof head, "%.*s%s", (int)SDL_min(first, sizeof head - 8), text, *rest && !e->unfolded ? " …" : "");
        gs_rect top = { at.x + pad, at.y, w - time_w, line };
        gs_ui_text(ui, top, head, px, DIM, -1);
        gs_ui_text(ui, (gs_rect){ at.x + pad + w - time_w, at.y, time_w, line }, e->at, small, DIM, 1);
        if (!preview && *rest && gs_ui_clicked(ui, (gs_rect){ at.x, at.y, at.w, line })) {
            entry *own = (entry *)e;
            own->unfolded = !e->unfolded;
            if (own->unfolded) own->run_open = true;  // (one being read stays in sight when another receipt follows it)
        }
        if (more) gp_rich(ui, (gs_rect){ at.x + pad, at.y + line + 2, w, 0 }, rest, &q, true);
        return h;
    }
    gp_rich_style style = { e->mine ? small + 1 : px, 11, e->mine ? DIM : (live ? BRIGHT : TEXT), ACCENT, BORDER, (SDL_FColor){ 1, 1, 1, 0.04f },
                            BRIGHT, (SDL_FColor){ 0.77f, 0.53f, 0.17f, 0.22f } };
    float h = head + gp_rich(ui, (gs_rect){ at.x + pad, 0, w, 0 }, text, &style, false) + 8;
    float pictures_at = h - 2;
    h += message_pictures(ui, a, e, at.x + pad, 0, w, false, false);
    // A question's answers under it, a button each, as Telegram shows them.
    int answers = 0;
    for (const char *x = e->actions; x && *x; x++) answers += *x == '\n';
    float button_h = px * 2.2f, buttons_at = h;
    h += answers * (button_h + 6);
    if (!draw) return h;
    gs_ui_fill(ui, (gs_rect){ at.x, at.y, 3, h - 4 }, e->mine ? BORDER : ACCENT);
    if (!e->mine) gs_ui_fill(ui, (gs_rect){ at.x + 3, at.y, at.w - 3, h - 4 }, (SDL_FColor){ 0.77f, 0.53f, 0.17f, 0.06f });
    float mark = head - 4, x = at.x + pad;
    int which = character_of(a, e->who);
    // (in a room, the logo of the member's agent's harness, or the chosen character)
    SDL_Texture *logo = e->mine ? NULL : logo_of(e->harness);
    if (logo) gs_ui_texture(ui, (gs_rect){ x, at.y + 2, mark, mark }, logo, NULL);
    else if (!e->mine && frame_of(which, REST)) gs_ui_texture(ui, (gs_rect){ x, at.y + 2, mark, mark }, frame_of(which, REST), NULL);
    else {
        gs_ui_circle(ui, x + mark / 2, at.y + 2 + mark / 2, mark / 2, RAISED);
        gs_ui_text(ui, (gs_rect){ x, at.y + 2, mark, mark }, "you", small * 0.6f, DIM, 0);
    }
    gs_rect line = { x + mark + 6, at.y, w - mark - 6, head };
    float label_w = gs_ui_text(ui, line, label, small, e->mine ? DIM : ACCENT, -1);
    if (everything && e->who[0]) {  // (a tap on the name opens that conversation)
        gs_rect name = { line.x - mark - 6, line.y, label_w + mark + 6, line.h };
        if (gs_ui_hovered(ui, name)) gs_ui_fill(ui, (gs_rect){ line.x, line.y + line.h - 3, label_w, 1 }, ACCENT);
        if (gs_ui_clicked(ui, name)) open_conversation(a, e->who), gs_ui_focus(ui, "compose");
    }
    // (what is being said now has no speaker to press yet)
    bool said_now = !e->at[0];
    float time_w = gs_ui_text(ui, line, when, small, DIM, 1);
    // To the left of the time, a speaker: three bars to speak the message, a square to stop it.
    if (!said_now) {
        float s = small * 1.05f, ix = line.x + line.w - time_w - 10 - s, iy = at.y + (head - s) / 2;
        gs_rect hit = { ix - s, at.y - 4, s * 3, head + 8 };
        bool now = a->saying == e->text;
        SDL_FColor c = now ? ACCENT : gs_ui_hovered(ui, hit) ? TEXT : DIM;
        if (now) gs_ui_round(ui, (gs_rect){ ix + s * 0.1f, iy + s * 0.1f, s * 0.8f, s * 0.8f }, s * 0.15f, c);
        else {
            static const float bars[3] = { 0.45f, 1.0f, 0.7f };
            for (int k = 0; k < 3; k++) {
                float bh = s * bars[k], bw = s * 0.2f;
                gs_ui_round(ui, (gs_rect){ ix + k * s * 0.4f, iy + (s - bh) / 2, bw, bh }, bw / 2, c);
            }
        }
        if (!preview && gs_ui_clicked(ui, hit)) say_again(a, e);
    }
    int from, to;
    if (!preview && heard_now(a, e->text, &from, &to)) {
        style.text = TEXT;  // (the rest of a message being heard stays as it was, the sentence brighter)
        gp_rich_marked(ui, (gs_rect){ x, at.y + head, w, 0 }, text, &style, from, to, &a->mark_y);
    } else gp_rich(ui, (gs_rect){ x, at.y + head, w, 0 }, text, &style, true);
    message_pictures(ui, a, e, x, at.y + pictures_at, w, true, !preview);
    // (a Claude question form's options are chosen one by one, each marked ✓ by Panetone, and it stays
    // open until it is submitted, chatted about or cancelled; any other question's first press ends it)
    bool form = e->actions && !SDL_strncmp(e->actions, "wakf:", 5);
    int chose = e->chose;
    if (form && chose) {  // (an option press an earlier app kept as the answer does not close the form)
        const char *x = e->actions;
        for (int j = 1; j < chose && x; j++) x = (x = SDL_strchr(x, '\n')) ? x + 1 : NULL;
        const char *tab = x ? SDL_strchr(x, '\t') : NULL;
        if (tab && !form_closes(x, tab)) chose = 0;
    }
    for (int k = 0; k < answers; k++) {
        const char *x = e->actions;
        for (int j = 0; j < k; j++) x = SDL_strchr(x, '\n') + 1;
        const char *tab = SDL_strchr(x, '\t'), *end = SDL_strchr(x, '\n');
        if (!tab || tab > end) continue;
        char id[600], label[600];
        SDL_snprintf(id, sizeof id, "%.*s", (int)(tab - x), x), SDL_snprintf(label, sizeof label, "%.*s", (int)(end - tab - 1), tab + 1);
        gs_rect b = { at.x + pad, at.y + buttons_at - 4 + k * (button_h + 6), w, button_h };
        bool closing = !form || form_closes(x, tab);
        bool chosen = chose == k + 1 || (form && SDL_strstr(label, "\u2713 ")), open = !chose && !preview;
        gs_ui_round(ui, b, 6, chosen ? (SDL_FColor){ 0.77f, 0.53f, 0.17f, 0.25f } : RAISED);
        gs_ui_outline(ui, b, 6, 1, chosen ? ACCENT : open && gs_ui_hovered(ui, b) ? ACCENT : BORDER);
        gs_ui_text(ui, gs_inset(b, 8), label, px, chosen ? BRIGHT : open ? TEXT : DIM, 0);
        if (open && gs_ui_clicked(ui, b) && a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN) {
            gs_jval *o = gs_jval_object();
            gs_jval_set(o, "to", gs_jval_str(e->who)), gs_jval_set(o, "action", gs_jval_str(id));
            char *json = gs_jval_write(o, false);
            gs_jval_free(o);
            gp_link_send(a->link, 'C', json, (uint32_t)SDL_strlen(json));
            SDL_free(json);
            if (closing) ((entry *)e)->chose = k + 1, save_answers(a, e);
        }
    }
    return h;
}

// A message's height at a width, kept with it.
static void lay_out(gs_ui *ui, app *a, entry *e, float w) {
    e->laid_h = message_block(ui, a, (gs_rect){ 0, 0, w, 0 }, e, false, false), e->laid_w = w, e->laid_unfolded = e->unfolded;
}

// Panetone's receipt that a message to an agent waits, is queued or was handed over. A failed delivery,
// a message that cannot be taken yet and a service's notice are none, and always show.
static bool receipt(const entry *e) {
    static const char *const states[] = { "[pending] ", "[queued] ", "[submitted] " };
    if (!e->quiet || (e->actions && *e->actions)) return false;
    for (int i = 0; i < 3; i++)
        if (!SDL_strncmp(e->text, states[i], SDL_strlen(states[i]))) return true;
    return false;
}

// Receipts in a row in the conversation `key`, of which there can be dozens between two messages while
// other agents write to a busy one, are shown as one line, which a tap opens and closes.
typedef struct { int left, count, last; bool open; } receipt_run;  // left: how many are still to come

// The next message shown, history[i], taken: true when it is the first of two receipts or more, whose
// line goes above it. While a run has `count` and is not `open`, its messages are not shown.
static bool run_begins(app *a, const char *key, int i, receipt_run *run) {
    if (run->left) { run->left--; return false; }
    *run = (receipt_run){ .last = i };
    for (int k = i; k < a->count; k++) {
        if (!shows(a, key, a->history[k].who)) continue;
        if (!receipt(&a->history[k])) break;
        run->count++, run->last = k;
    }
    if (run->count < 2) { run->count = 0; return false; }
    run->left = run->count - 1, run->open = a->history[i].run_open;
    return true;
}

static float run_line_height(gs_ui *ui) { return gs_ui_text_height(ui, "0", px, 1e6f) + 10; }

static void run_line(gs_ui *ui, app *a, gs_rect at, entry *first, const receipt_run *run) {
    float h = run_line_height(ui), time_w = gs_ui_text_width(ui, "00:00", small) + 8;
    char text[64];
    SDL_snprintf(text, sizeof text, "%d delivery notices%s", run->count, run->open ? "" : " …");
    gs_ui_fill(ui, (gs_rect){ at.x, at.y, 2, h - 4 }, BORDER);
    gs_ui_text(ui, (gs_rect){ at.x + 8, at.y, at.w - 12 - time_w, h - 6 }, text, px, DIM, -1);
    gs_ui_text(ui, (gs_rect){ at.x + at.w - 4 - time_w, at.y, time_w, h - 6 }, a->history[run->last].at, small, DIM, 1);
    if (!preview && gs_ui_clicked(ui, (gs_rect){ at.x, at.y, at.w, h - 6 })) first->run_open = !first->run_open;
}

// The conversation: a page a finger scrolls back through, the newest at the end; a new message scrolls
// to its start, and what is being said now (always-on's words as they come) is shown last.
static void conversation(gs_ui *ui, app *a, gs_rect r, const char *key) {
    static int last_counts[2] = { -1, -1 };
    static char last_keys[2][128];
    int *last_count = &last_counts[preview];
    const char *id = preview ? "chat-beside" : "chat";
    if (SDL_strcmp(last_keys[preview], key)) SDL_strlcpy(last_keys[preview], key, 128), *last_count = -1;
    int shown = 0;
    for (int i = 0; i < a->count; i++)
        if (shows(a, key, a->history[i].who)) shown++;
    if (!preview) a->mark_y = -1;  // (set again where the sentence heard is drawn)
    // (at its end while its newest message shows, by where that started last frame)
    static float heights[2] = { 0, 0 }, newest_at[2] = { 0, 0 };
    float scroll = gs_ui_page_scroll(ui, id);
    // (the page made shorter or taller, as by the on-screen keyboard coming or going: what was at its
    // bottom, just above the box to type in, stays there, as chat apps keep it)
    static float last_h[2];
    if (last_h[preview] > 0 && SDL_fabsf(r.h - last_h[preview]) > 1 && *last_count >= 0)
        scroll = SDL_max(0, scroll + last_h[preview] - r.h), gs_ui_page_scroll_to(ui, id, scroll, false);
    last_h[preview] = r.h;
    bool at_end = scroll + r.h >= newest_at[preview];
    if (!preview) chat_at_end = at_end;
    // (the page made narrower or wider, or its text another size, which changes the height of all that
    // is above: what was at its top stays there, by how far down its message it was, and a page at its
    // very end stays at its end)
    static float last_w[2], last_px[2];
    bool rewrapped = *last_count >= 0 && (SDL_fabsf(r.w - last_w[preview]) > 0.5f || px != last_px[preview]);
    last_w[preview] = r.w, last_px[preview] = px;
    if (rewrapped) {
        bool very_end = scroll + r.h >= heights[preview] - 2;
        float was = 0, now = 0, top = scroll;
        receipt_run run = { 0 };
        for (int i = 0; i < a->count; i++) {
            entry *e = &a->history[i];
            if (!shows(a, key, e->who)) continue;
            if (run_begins(a, key, i, &run)) {
                float before = e->run_h + 8;
                e->run_h = run_line_height(ui);
                if (scroll >= was && scroll < was + before) top = now + (scroll - was) / before * (e->run_h + 8);
                was += before, now += e->run_h + 8;
            }
            if (run.count && !run.open) continue;
            float before = e->laid_h + 8;
            lay_out(ui, a, e, r.w);
            if (scroll >= was && scroll < was + before) top = now + (scroll - was) / before * (e->laid_h + 8);
            was += before, now += e->laid_h + 8;
        }
        scroll = very_end ? SDL_max(0, now - r.h) : top;
        gs_ui_page_scroll_to(ui, id, scroll, false);
    }
    gs_rect page = gs_ui_page_begin(ui, r, id);
    // (gesso knows the page's new height only once it is drawn, and until then scrolls no further than
    // the old one let it: what is missing is made up here, and scrolled to at the end)
    float short_of = rewrapped ? page.y - (r.y - SDL_floorf(scroll)) : 0;
    page.y -= short_of;
    if (!preview) gp_rich_begin(ui);
    float y = page.y, newest = page.y;
    // Laid out and drawn only near the screen, a screen's height either way, and the message being
    // heard wherever it is (its sentence's place is followed); the rest only take their kept height.
    float near_top = page.y + scroll - r.h, near_end = page.y + scroll + 2 * r.h;
    receipt_run run = { 0 };
    for (int i = 0; i < a->count; i++) {
        entry *e = &a->history[i];
        if (!shows(a, key, e->who)) continue;
        if (run_begins(a, key, i, &run)) {
            newest = y, e->run_h = run_line_height(ui);
            if (y + e->run_h >= near_top && y <= near_end) run_line(ui, a, (gs_rect){ page.x, y, page.w, 0 }, e, &run);
            y += e->run_h + 8;
        }
        if (run.count && !run.open) continue;
        bool speaking = !preview && a->saying == e->text && a->mood == SPEAKING;
        newest = y;
        if (e->laid_w != page.w || e->laid_unfolded != e->unfolded) lay_out(ui, a, e, page.w);
        float h = e->laid_h;
        if (speaking || (y + h >= near_top && y <= near_end)) h = message_block(ui, a, (gs_rect){ page.x, y, page.w, 0 }, e, speaking, true), e->laid_h = h;
        y += h + 8;
    }
    if (!preview && a->said && *a->said) {
        entry now = { .text = a->said, .mine = true };
        SDL_strlcpy(now.who, here(a), sizeof now.who);
        gs_ui_opacity(ui, 0.7f);
        y += message_block(ui, a, (gs_rect){ page.x, y, page.w, 0 }, &now, true, true) + 8;
        gs_ui_opacity(ui, 1);
    }
    if (!preview) gp_rich_end(ui);
    if (!shown && (preview || !(a->said && *a->said))) gs_ui_text(ui, (gs_rect){ page.x, y, page.w, px * 2 }, "what you say and the replies show here", small, DIM, -1);
    // (Page Up and Page Down wherever the pointer is, taken here before the page would take them only under it)
    int pages = 0;
    while (!preview && gs_ui_key(ui, SDLK_PAGEDOWN, 0)) pages++;
    while (!preview && gs_ui_key(ui, SDLK_PAGEUP, 0)) pages--;
    gs_ui_page_end(ui, y + short_of);
    if (short_of) gs_ui_page_scroll_to(ui, id, gs_ui_page_scroll(ui, id) + short_of, false);
    heights[preview] = y - page.y, newest_at[preview] = newest - page.y;
    // (to the newest message's start when one came, unless the page is being read further back, and to
    // the end on opening)
    bool fresh = !preview && a->fresh && at_end;
    if (!preview && a->fresh && !at_end) unseen_below++;
    if (!preview && at_end) unseen_below = 0;
    if (fresh || *last_count < 0) gs_ui_page_scroll_to(ui, id, (newest - page.y), *last_count >= 0);
    if (!preview && to_newest) gs_ui_page_scroll_to(ui, id, SDL_max(0, heights[0] - r.h), true), to_newest = false, unseen_below = 0;
    if (pages) {
        float end = SDL_max(0, heights[0] - r.h);
        gs_ui_page_scroll_to(ui, id, SDL_clamp(SDL_min(gs_ui_page_scroll(ui, id), end) + pages * r.h * 0.9f, 0, end), false);
        a->following = false;
    }
    // Following what is heard: each new sentence glides to a third of the way down.
    static float followed = -1;  // (where in the page, which the screen's place of the mark is not while it glides)
    if (!preview && a->following && a->mark_y >= 0 && SDL_fabsf(a->mark_y - page.y - followed) > 1) {
        followed = a->mark_y - page.y;
        gs_ui_page_scroll_to(ui, id, SDL_max(0, followed - r.h / 3), true);
    }
    if (!preview) a->fresh = false;
    *last_count = shown;
}

// A table at its full size over the screen, with its columns as wide as their contents: dragged, or
// scrolled (Shift across), to its edges; closed by its button, back or Escape.
static void table_screen(gs_ui *ui, app *a, gs_rect area) {
    gs_ui_fill(ui, area, BACKGROUND);
    gs_rect r = gs_inset(area, 12);
    gs_rect head = gs_cut_top(&r, px * 2.2f);
    gs_rect close = gs_cut_right(&head, gs_ui_text_width(ui, "close", px) + 16);
    gs_ui_text(ui, close, "close", px, gs_ui_hovered(ui, close) ? ACCENT : TEXT, 1);
    // A video: played and paused by a tap on it, with where it is and how long it is under it, and saved
    // as a picture is. Its bytes come only now, and how much has come shows until they all have.
    if (a->viewing_video) {
        gs_cut_right(&head, 8);
        gs_rect save = gs_cut_right(&head, gs_ui_text_width(ui, "save", px) + 16);
        gs_ui_text(ui, save, "save", px, the_video.bytes && gs_ui_hovered(ui, save) ? ACCENT : the_video.bytes ? TEXT : DIM, 1);
        if (the_video.bytes && gs_ui_clicked(ui, save)) {
            picture_copy *c = SDL_malloc(sizeof *c);
            *c = (picture_copy){ SDL_malloc(the_video.len), the_video.len };
            if (c->bytes) {
                SDL_memcpy(c->bytes, the_video.bytes, the_video.len);
                SDL_SetAtomicInt(&picture_saved, 0);
                SDL_DialogFileFilter kind = { "MP4 video", "mp4" };
                SDL_ShowSaveFileDialog(save_picture, c, main_window, &kind, 1, the_video.name);
            } else SDL_free(c);
        }
#ifndef SDL_PLATFORM_ANDROID
        gs_cut_right(&head, 8);
        gs_rect open = gs_cut_right(&head, gs_ui_text_width(ui, "open", px) + 16);
        gs_ui_text(ui, open, "open", px, the_video.bytes && gs_ui_hovered(ui, open) ? ACCENT : the_video.bytes ? TEXT : DIM, 1);
        if (the_video.bytes && gs_ui_clicked(ui, open)) {
            if (the_video.movie) gs_movie_play(the_video.movie, false);  // (not heard twice)
            open_copy(a, the_video.path, the_video.name, the_video.bytes, the_video.len);
        }
#endif
        gs_movie *m = the_video.movie;
        char status[160];
        int saved = SDL_GetAtomicInt(&picture_saved);
        if (saved == 1) SDL_strlcpy(status, "saved", sizeof status);
        else if (saved == 2) SDL_strlcpy(status, "could not save it", sizeof status);
        else if (saved == 3) SDL_strlcpy(status, "could not open it", sizeof status);
        else if (the_video.failed) SDL_strlcpy(status, "this video is not one the app can play (H.264 MP4)", sizeof status);
        else if (!m) SDL_snprintf(status, sizeof status, "loading: %.1f MB come", coming && !SDL_strcmp(coming, the_video.path) ? (double)coming_len / (1024 * 1024) : 0.0);
        else {
            int now = (int)gs_movie_position(m), all = (int)gs_movie_length(m);
            SDL_snprintf(status, sizeof status, "%d:%02d / %d:%02d, tap to %s", now / 60, now % 60, all / 60, all % 60, gs_movie_playing(m) ? "pause" : "play");
        }
        gs_ui_text(ui, head, status, small, saved >= 2 || the_video.failed ? OVER : DIM, -1);
        gs_cut_top(&r, 6);
        if (m) {
            int vw, vh;
            gs_movie_size(m, &vw, &vh);
            float scale = vw > 0 && vh > 0 ? SDL_min(r.w / vw, r.h / vh) : 1, s = gs_ui_scale(ui);
            gs_rect pic = { r.x + (r.w - vw * scale) / 2, r.y + (r.h - vh * scale) / 2, vw * scale, vh * scale };
            gs_movie_draw(m, (SDL_FRect){ pic.x * s, pic.y * s, pic.w * s, pic.h * s });
            if (gs_ui_clicked(ui, pic)) {
                bool play = !gs_movie_playing(m);
                if (play && gs_movie_has_sound(m) && !the_video.sounding) gs_mix_add(gs_movie_render, m), the_video.sounding = true;
                gs_movie_play(m, play);
            }
            if (gs_movie_playing(m) || gs_movie_waiting(m)) gs_ui_wake(ui, 16);
        } else if (!the_video.failed) gs_ui_wake(ui, 250);  // (how much has come, kept current)
        if (gs_ui_clicked(ui, close) || gs_ui_key(ui, SDLK_ESCAPE, 0) || gs_ui_key(ui, SDLK_AC_BACK, 0))
            close_video(), SDL_free(a->viewing), a->viewing = NULL, a->viewing_video = false, SDL_SetAtomicInt(&picture_saved, 0);
        return;
    }
    // (a picture whole: pinched, scrolled or clicked to zoom, and closed by a tap beside it too)
    if (a->viewing_picture) {
        gs_cut_right(&head, 8);
        gs_rect save = gs_cut_right(&head, gs_ui_text_width(ui, "save", px) + 16);
        gs_ui_text(ui, save, "save", px, gs_ui_hovered(ui, save) ? ACCENT : TEXT, 1);
        size_t len = 0;
        void *bytes = gs_ui_clicked(ui, save) && pictures ? gs_images_file(pictures, a->viewing, &len) : NULL;
        if (bytes) {
            picture_copy *c = SDL_malloc(sizeof *c);
            *c = (picture_copy){ bytes, len };
            SDL_SetAtomicInt(&picture_saved, 0);
            const char *dot = SDL_strrchr(a->viewing_name, '.');
            SDL_DialogFileFilter kind = { dot && SDL_strcasecmp(dot, ".png") ? "JPEG picture" : "PNG picture", dot && SDL_strcasecmp(dot, ".png") ? "jpg;jpeg" : "png" };
            SDL_ShowSaveFileDialog(save_picture, c, main_window, &kind, 1, a->viewing_name[0] ? a->viewing_name : NULL);
        }
#ifndef SDL_PLATFORM_ANDROID
        gs_cut_right(&head, 8);
        gs_rect open = gs_cut_right(&head, gs_ui_text_width(ui, "open", px) + 16);
        gs_ui_text(ui, open, "open", px, gs_ui_hovered(ui, open) ? ACCENT : TEXT, 1);
        if (gs_ui_clicked(ui, open) && pictures && (bytes = gs_images_file(pictures, a->viewing, &len)))
            open_copy(a, a->viewing, a->viewing_name, bytes, len), SDL_free(bytes);
        // (to paste into another program; Android's clipboard takes only text from SDL)
        gs_cut_right(&head, 8);
        gs_rect copy = gs_cut_right(&head, gs_ui_text_width(ui, "copy", px) + 16);
        gs_ui_text(ui, copy, "copy", px, gs_ui_hovered(ui, copy) ? ACCENT : TEXT, 1);
        if ((gs_ui_clicked(ui, copy) || gs_ui_key(ui, SDLK_C, SDL_KMOD_CTRL)) && pictures)
            SDL_SetAtomicInt(&picture_saved, gs_images_copy(pictures, a->viewing) ? 4 : 5);
#endif
        int saved = SDL_GetAtomicInt(&picture_saved);
        gs_ui_text(ui, head, saved == 1 ? "saved" : saved == 2 ? "could not save it" : saved == 3 ? "could not open it" : saved == 4 ? "copied" : saved == 5 ? "could not copy it" : "pinch or scroll to zoom", small, saved >= 2 && saved != 4 ? OVER : DIM, -1);
        gs_cut_top(&r, 6);
        int w, h;
        SDL_Texture *t = pictures ? gs_images_full(pictures, a->viewing, &w, &h) : NULL;
        bool beside = t && gs_ui_image_view(ui, r, a->viewing, t);
        if (beside || gs_ui_clicked(ui, close) || gs_ui_key(ui, SDLK_ESCAPE, 0) || gs_ui_key(ui, SDLK_AC_BACK, 0))
            SDL_free(a->viewing), a->viewing = NULL, a->viewing_picture = false, SDL_SetAtomicInt(&picture_saved, 0);
        return;
    }
    gs_ui_text(ui, head, "drag or scroll to see all of it", small, DIM, -1);
    gs_cut_top(&r, 6);
    gp_rich_style style = { px, 11, TEXT, ACCENT, BORDER, (SDL_FColor){ 1, 1, 1, 0.04f }, BRIGHT, (SDL_FColor){ 0, 0, 0, 0 } };
    gp_rich_table_view(ui, r, a->viewing, &style, &a->view_x, &a->view_y);
    if (gs_ui_clicked(ui, close) || gs_ui_key(ui, SDLK_ESCAPE, 0) || gs_ui_key(ui, SDLK_AC_BACK, 0)) SDL_free(a->viewing), a->viewing = NULL;
}

// The talk screen of the conversation `key`: the open one, or with `preview` set, the one beside it.
static gs_rect follow_area;  // the button to follow what is heard again, when it shows
static gs_rect newest_area;  // the button to the conversation's newest message, when it shows
static gs_rect compose_area;  // the box to type in and its send button
static bool compose_scrolls;  // its text is more than it shows, so a drag on it scrolls it
static gs_rect grip_area;     // the handle that tucks the character away, which a swipe does not start on
static gs_rect chat_area;  // where the open conversation's page and the box to type in were, which a swipe does not start on

// The typed message, to the agent of the open conversation: shown when the computer sends it back ('M').
// ---- Attachments ----

// Files picked in the system's dialog, handed over from the dialog's callback, which may run on another
// thread, to the app (take_picked).
static SDL_Mutex *picked_lock;
static char picked[8][1100];
static int picked_count;

static void picked_files(void *user, const char *const *files, int filter) {
    (void)user, (void)filter;
    if (!files) return;
    SDL_LockMutex(picked_lock);
    for (int i = 0; files[i] && picked_count < 8; i++) SDL_strlcpy(picked[picked_count++], files[i], sizeof picked[0]);
    SDL_UnlockMutex(picked_lock);
}

// A file to go with the next message, by its path or Android content address; `made` when the app made
// it, to be removed once sent.
static void attach(app *a, const char *path, bool made) {
    if (a->attached_count == 8) { SDL_strlcpy(a->note, "8 files at most go with a message", sizeof a->note), a->note_for[0] = 0; return; }
    SDL_strlcpy(a->attached[a->attached_count], path, sizeof a->attached[0]);
    a->attached_made[a->attached_count] = made;
    // (its name: the last part of its path, or of an Android content address)
    const char *name = path, *slash;
    while ((slash = SDL_strpbrk(name, "/\\")) && slash[1]) name = slash + 1;
    char decoded[128];
    size_t n = 0;
    for (const char *c = name; *c && n + 1 < sizeof decoded; c++) {  // (%3A and the like, as content addresses have)
        if (*c == '%' && SDL_isxdigit((unsigned char)c[1]) && SDL_isxdigit((unsigned char)c[2])) {
            char hexs[3] = { c[1], c[2], 0 };
            decoded[n++] = (char)SDL_strtol(hexs, NULL, 16), c += 2;
        } else decoded[n++] = *c;
    }
    decoded[n] = 0;
    const char *colon = SDL_strrchr(decoded, ':'), *last = SDL_strrchr(decoded, '/');
    const char *shown = last ? last + 1 : colon ? colon + 1 : decoded;
    SDL_strlcpy(a->attached_name[a->attached_count++], *shown ? shown : "file", sizeof a->attached_name[0]);
}

static void take_picked(app *a) {
    SDL_LockMutex(picked_lock);
    for (int i = 0; i < picked_count; i++) attach(a, picked[i], false);
    picked_count = 0;
    SDL_UnlockMutex(picked_lock);
}

// An image on the clipboard, such as a screenshot or one copied in a browser, saved as a PNG in the app's
// folder under pasted/ and attached. False when the clipboard holds text, which a paste puts in as text,
// or no image.
static bool paste_image(app *a) {
    // (the clipboard's text read, rather than SDL_HasClipboardText: on Windows SDL learns what the
    // clipboard holds when the window gains focus, so a screenshot taken while the app had it still
    // showed as the text copied before, and the paste put in nothing)
    char *text = SDL_GetClipboardText();
    bool has_text = text && *text;
    SDL_free(text);
    if (has_text) return false;
    char path[1100];
    settings_path(a, path, sizeof path, "pasted");
    SDL_CreateDirectory(path);
    SDL_snprintf(path + SDL_strlen(path), sizeof path - SDL_strlen(path), "/%llu.png", (unsigned long long)SDL_GetTicksNS());
    size_t len = 0;
    bool saved = false;
    void *png = SDL_GetClipboardData("image/png", &len);
    if (png && len) saved = SDL_SaveFile(path, png, len);
    else {  // (Windows' own screenshots come as a bitmap alone)
        void *bmp = SDL_GetClipboardData("image/bmp", &len);
        SDL_Surface *image = bmp && len ? SDL_LoadBMP_IO(SDL_IOFromConstMem(bmp, len), true) : NULL;
        if (image) saved = SDL_SavePNG(image, path), SDL_DestroySurface(image);
        SDL_free(bmp);
    }
    SDL_free(png);
    if (!saved) return false;
    attach(a, path, true);
    SDL_strlcpy(a->attached_name[a->attached_count - 1], "pasted.png", sizeof a->attached_name[0]);
    return true;
}

// Each file picked, to the computer before the message they go with ('F': the name, a zero byte, the
// file); one over FILE_PIECE in pieces of that size, each but the last as 'P' (serve.h's
// GEAR_FILE_MOST and GEAR_FILE_PIECE).
enum { FILE_MOST = 100 * 1024 * 1024, FILE_PIECE = 4 * 1024 * 1024 };
static bool send_files(app *a) {
    for (int i = 0; i < a->attached_count; i++) {
        size_t len = 0;
        void *data = SDL_LoadFile(a->attached[i], &len);
        if (!data) { SDL_snprintf(a->note, sizeof a->note, "could not read %s: %s", a->attached_name[i], SDL_GetError()), a->note_for[0] = 0; return false; }
        if (len > FILE_MOST) { SDL_free(data); SDL_snprintf(a->note, sizeof a->note, "%s is over 100 MB", a->attached_name[i]), a->note_for[0] = 0; return false; }
        size_t name_len = SDL_strlen(a->attached_name[i]);
        char *frame = SDL_malloc(name_len + 1 + SDL_min(len, (size_t)FILE_PIECE));
        SDL_memcpy(frame, a->attached_name[i], name_len + 1);
        for (size_t at = 0;;) {
            size_t n = SDL_min(len - at, (size_t)FILE_PIECE);
            SDL_memcpy(frame + name_len + 1, (char *)data + at, n);
            at += n;
            gp_link_send(a->link, at < len ? 'P' : 'F', frame, (uint32_t)(name_len + 1 + n));
            if (at >= len) break;
        }
        SDL_free(frame), SDL_free(data);
    }
    for (int i = 0; i < a->attached_count; i++)
        if (a->attached_made[i]) SDL_RemovePath(a->attached[i]);
    a->attached_count = 0;
    return true;
}

static void send_typed(gs_ui *ui, app *a) {
    char *s = a->typed, *e = s + SDL_strlen(s);
    while (*s == ' ' || *s == '\n') s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\n')) e--;
    if (s == e && !a->attached_count) return;
    if (!a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) { SDL_strlcpy(a->note, "not connected: the message waits here", sizeof a->note), a->note_for[0] = 0; return; }
    if (a->attached_count && !send_files(a)) return;
    gp_link_send(a->link, 'M', s, (uint32_t)(e - s));
    a->typed[0] = 0;
    gs_ui_edited(ui, "compose", a->typed, 0);
}

static void talk_screen(gs_ui *ui, app *a, gs_rect area, float t, const char *key) {
    gs_ui_fill(ui, area, BACKGROUND);
    gs_rect r = { area.x + 8, area.y + 10, area.w - 16, area.h - 14 };
    // The top line: the agent, which a tap changes; the voice, which a tap switches; and settings.
    gs_rect top = gs_cut_top(&r, px * 2.2f);
    char why[8];
    gp_link_state st = a->link ? gp_link_status(a->link, why, sizeof why) : GP_FAILED;
    // At the left, while connected, whether the agent is mid-turn as the conversation list shows it
    // (pulsing amber) or done (green); otherwise the connection: amber while connecting, rust down.
    int agent = key[0] ? agent_of(a, key) : -1;
    if (st == GP_OPEN && agent >= 0) turn_dot(ui, top.x + 6, top.y + top.h / 2, a->busy[agent]);
    else gs_ui_circle(ui, top.x + 6, top.y + top.h / 2, 5, st == GP_OPEN ? OK : st == GP_CONNECTING ? ACCENT : OVER);
    if (key[0] && !preview) keep_agents_current(a);  // (also before the list has come, to have it)
    gs_rect settings = gs_cut_right(&top, gs_ui_text_width(ui, "settings", small) + 8);
    gs_ui_text(ui, settings, "settings", small, gs_ui_hovered(ui, settings) ? ACCENT : DIM, 1);
    if (!preview && gs_ui_clicked(ui, settings)) a->setup = true;
    gs_cut_right(&top, 16);
    gs_rect voice = gs_cut_right(&top, gs_ui_text_width(ui, "mary", small) + 8);
    gs_ui_text(ui, voice, a->voice[0] ? a->voice : "mary", small, gs_ui_hovered(ui, voice) ? ACCENT : DIM, 1);
    // (a tap switches between the two voices: mary, Pocket's, slow and smooth, and owen, kale-tts-1-nano's,
    // fast and direct)
    const char *next_voice = !SDL_strcmp(a->voice, "owen") ? "mary" : "owen";
    if (!preview && gs_ui_clicked(ui, voice) && st == GP_OPEN) gp_link_send(a->link, 'V', next_voice, (uint32_t)SDL_strlen(next_voice));
    gs_rect who = { top.x + 18, top.y, top.w - 18 - 12, top.h };  // (12 clear of the voice)
    // (with the count of replies unseen in the other conversations)
    int elsewhere = 0;
    for (int i = 0; i < a->unread_count; i++) elsewhere += SDL_strcmp(a->unread[i].who, key) && !is_muted(a, a->unread[i].who) ? a->unread[i].n : 0;
    char label[200], count_text[16] = "";
    if (elsewhere) SDL_snprintf(count_text, sizeof count_text, "%d", elsewhere);
    SDL_snprintf(label, sizeof label, "→ %s", is_all(key) ? "all" : key[0] ? key : "nobody: read back");
    // (the name cut short, when long, to leave the count its room)
    bool to_next = false, quiet = key[0] && is_muted(a, key) && logo_of("muted");
    float d = small * 1.5f, badge_w = elsewhere ? SDL_max(d, gs_ui_text_width(ui, count_text, small) + 10) : 0, bell = quiet ? px + 8 : 0;
    float gap = px * 1.2f;  // (between the name and the count: a tap meant for the name opens the list, not the next conversation)
    gs_rect name = { who.x, who.y, SDL_max(0, who.w - (elsewhere ? badge_w + gap : 0) - bell), who.h };
    float label_w = gs_ui_text(ui, name, label, px, gs_ui_hovered(ui, who) ? ACCENT : BRIGHT, -1);
    // (muted, on this device: a struck-through bell after its name)
    if (quiet) {
        gs_ui_texture(ui, (gs_rect){ who.x + SDL_min(label_w, name.w) + 6, who.y + (who.h - px) / 2, px, px }, logo_of("muted"), NULL);
        label_w = SDL_min(label_w, name.w) + bell;
    }
    if (elsewhere) {
        float w = badge_w;
        gs_rect badge = { who.x + (quiet ? label_w : SDL_min(label_w, name.w)) + gap, who.y + (who.h - d) / 2, w, d };
        gs_ui_round(ui, badge, d / 2, ACCENT);
        gs_ui_text(ui, badge, count_text, small, BACKGROUND, 0);
        // (a tap on the count opens the next conversation with replies unseen, as the swipe goes)
        char next[128];
        // (taken a little beyond it above, below and to the right, and not toward the name)
        gs_rect hit = { badge.x, badge.y - 8, badge.w + 8, badge.h + 16 };
        if (!preview && gs_ui_clicked(ui, hit) && next_unread(a, 1, next, sizeof next)) open_conversation(a, next), to_next = true;
    }
    if (!preview && !to_next && gs_ui_clicked(ui, who)) {
        a->picking = true;
        if (st == GP_OPEN) gp_link_send(a->link, 'L', NULL, 0);
    }
    // The box to type in, at the bottom, growing to five lines, with its send button. While it has the
    // keyboard on the phone, whose on-screen keyboard takes half the screen, the character and what is
    // under it fold away, for the conversation to have the room; with a real keyboard nothing moves.
    bool typing = !preview && gs_ui_focused(ui, "compose");
#ifdef SDL_PLATFORM_ANDROID
    bool folded = typing;
#else
    bool folded = false;
#endif
#ifdef GEAR_BUILD
    // The commit the app was built from, under settings (left out while folded, the conversation then
    // starting right under the top line).
    if (!folded) {
        float w = gs_ui_text_width(ui, GEAR_BUILD, small) + 4;
        gs_ui_text(ui, (gs_rect){ settings.x + settings.w - w, top.y + top.h - 4, w, small * 1.4f }, GEAR_BUILD, small, DIM, 1);
    }
#endif
    // The character's room: all of it (1) or tucked away (0), gliding between, and while folded none.
    float full = preview ? 1 - a->compact : gs_ui_ease(ui, "stage", a->compact ? 0 : 1, 220);
    if (folded) full = 0;
    bool small_one = full < 0.5f;  // (the character small beside the box, past half way; also on a page swiped in)
    char buf[300];
    const char *now = preview ? "" : hint(a, buf, sizeof buf);
    mood shown = preview ? IDLE : a->always && a->mood == IDLE && st == GP_OPEN ? LISTENING : a->mood;
    if (shown == SPEAKING && read_elsewhere(a)) shown = IDLE;  // (another conversation's message is being read)
    if (!preview) character_area = (gs_rect){ 0 };
    {
        float send_w = gs_ui_text_width(ui, "send", px) + 24, clip_w = px * 2.2f;
        float small_w = small_one ? px * 2.6f + 8 : 0;
        float h = gs_ui_textarea_height(ui, a->typed, r.w - send_w - 8 - small_w - clip_w - 6, 5) + 12;
        if (!preview) compose_scrolls = gs_ui_textarea_height(ui, a->typed, r.w - send_w - 8 - small_w - clip_w - 6, 1000) + 12 > h + 1;
        gs_rect box = gs_cut_bottom(&r, h);
        // The files to send with it, above it: each its name, a tap on it taking it off.
        if (!preview && a->attached_count) {
            gs_rect chips = gs_cut_bottom(&r, px * 2);
            gs_cut_bottom(&r, 4);
            float x = chips.x;
            for (int i = 0; i < a->attached_count; i++) {
                char label[160];
                SDL_snprintf(label, sizeof label, "%s  \u00d7", a->attached_name[i]);
                float w = SDL_min(gs_ui_text_width(ui, label, small) + 20, chips.w - (x - chips.x));
                if (w < 40) break;
                gs_rect chip = { x, chips.y + 2, w, chips.h - 4 };
                gs_ui_round(ui, chip, chip.h / 2, RAISED);
                gs_ui_text(ui, gs_inset(chip, 10), label, small, gs_ui_hovered(ui, chip) ? ACCENT : TEXT, 0);
                if (gs_ui_clicked(ui, chip)) {
                    SDL_memmove(a->attached[i], a->attached[i + 1], (size_t)(a->attached_count - i - 1) * sizeof a->attached[0]);
                    if (a->attached_made[i]) SDL_RemovePath(a->attached[i]);
                    SDL_memmove(a->attached_name[i], a->attached_name[i + 1], (size_t)(a->attached_count - i - 1) * sizeof a->attached_name[0]);
                    SDL_memmove(a->attached_made + i, a->attached_made + i + 1, (size_t)(a->attached_count - i - 1) * sizeof a->attached_made[0]);
                    a->attached_count--;
                    break;
                }
                x += w + 6;
            }
        }
        if (!preview) compose_area = box;  // (the box and its send button)
        // Tucked away, the character at the box's left: held to talk, tapped to stop what is said, as big.
        if (small_one) {
            gs_rect spot = gs_cut_left(&box, px * 2.6f);
            gs_cut_left(&box, 8);
            float cy = box.y + box.h - px * 1.3f - 2, cx = spot.x + spot.w / 2, radius = px * 1.05f;
            gs_ui_opacity(ui, SDL_clamp(1 - full * 2, 0, 1));
            if (!avatar(ui, character_of(a, key), cx, cy, radius * 1.25f, shown, t, a->level)) character(ui, cx, cy, radius, shown, t, a->level);
            gs_ui_opacity(ui, 1);
            if (!preview) character_area = (gs_rect){ cx - radius * 1.3f, cy - radius * 1.3f, radius * 2.6f, radius * 2.6f };
        }
        gs_rect send = gs_cut_right(&box, send_w);
        gs_cut_right(&box, 8);
        // A button that picks files to send with the message, in the system's file dialog.
        gs_rect clip = gs_cut_left(&box, clip_w);
        gs_cut_left(&box, 6);
        gs_ui_round(ui, clip, 6, RAISED);
        gs_ui_text(ui, clip, "+", px * 1.3f, !preview && gs_ui_hovered(ui, clip) ? ACCENT : TEXT, 0);
        if (!preview && gs_ui_clicked(ui, clip)) SDL_ShowOpenFileDialog(picked_files, NULL, main_window, NULL, 0, NULL, true);
        if (preview || is_all(key)) {
            gs_ui_outline(ui, box, 4, 1, BORDER);
            gs_ui_text(ui, gs_inset(box, 8), is_all(key) && !preview ? "tap a name to answer in its conversation" : "type a message", small, DIM, -1);
        } else {
            // (tucked away, what the character's line said shows in the empty box, when it is news)
            const char *placeholder = small_one && SDL_strcmp(now, "hold to talk") ? now : "type a message";
            // (on the phone, Enter starts a new line, as in phones' chat apps, and the send button sends)
            if (a->draft_changed) gs_ui_edited(ui, "compose", a->typed, (int)SDL_strlen(a->typed)), a->draft_changed = false;
#ifdef SDL_PLATFORM_ANDROID
            gs_ui_textarea_flags(ui, box, "compose", a->typed, sizeof a->typed, placeholder, GS_UI_ENTER_BREAKS);
#else
            gs_ui_textarea(ui, box, "compose", a->typed, sizeof a->typed, placeholder);
#endif
            // (a paste that did not fit, said once, rather than cut off unseen; within a character of
            // the end, as a character longer than what is left is not put in)
            static bool said_full;
            bool full = SDL_strlen(a->typed) + 4 >= sizeof a->typed;
            if (full && !said_full) SDL_strlcpy(a->note, "the message is at its limit of 64 KB: what came after was not put in", sizeof a->note), a->note_for[0] = 0;
            said_full = full;
            // Where the box's cursor is, sent to the computer's phone-debug.log each time it or the text
            // changes ('D'), for finding where a caret drawn at the end comes from.
            static int was_from = -1, was_to = -1;
            static size_t was_len;
            int from = 0, to = 0;
            gs_ui_textarea_selection(ui, "compose", &from, &to);
            if (a->debug && typing && (from != was_from || to != was_to || SDL_strlen(a->typed) != was_len) && a->link) {
                char line[4200];
                SDL_snprintf(line, sizeof line, "compose from=%d to=%d len=%d text=%s", from, to, (int)SDL_strlen(a->typed), a->typed);
                gp_link_send(a->link, 'D', line, (uint32_t)SDL_strlen(line));
                was_from = from, was_to = to, was_len = SDL_strlen(a->typed);
            }
            bool any = a->typed[0] != 0 || a->attached_count;
            gs_ui_round(ui, send, 6, any ? ACCENT : RAISED);
            gs_ui_text(ui, send, "send", px, any ? BACKGROUND : DIM, 0);
            if ((gs_ui_clicked(ui, send) || (typing && gs_ui_key(ui, SDLK_RETURN, 0))) && any) send_typed(ui, a);
        }
        gs_cut_bottom(&r, 8);
        if (!preview) chat_area = (gs_rect){ r.x, r.y, r.w, box.y + box.h - r.y };  // (amended below, once the page's top is known)
    }
    // The character, a third of the screen at most, with what it is doing and always-on's switch under it,
    // the whole of it shrinking as it tucks away.
    if (full > 0.01f) {
        float block_full = SDL_min(r.w * 0.62f, r.h * 0.3f) + 8 + px * 1.8f + px * 2;
        gs_rect room = gs_cut_top(&r, block_full * full);
        gs_ui_clip(ui, &room);
        gs_ui_opacity(ui, SDL_clamp(full * 2 - 1, 0, 1));
        gs_cut_top(&room, 8);
        float block = SDL_min(r.w * 0.62f, (r.h + block_full * full) * 0.3f) * full, radius = block * 0.4f;
        gs_rect stage = gs_cut_top(&room, block);
        float cx = stage.x + stage.w / 2, cy = stage.y + stage.h / 2;
        if (radius > 2 && !avatar(ui, character_of(a, key), cx, cy, radius * 1.25f, shown, t, a->level)) character(ui, cx, cy, radius, shown, t, a->level);
        if (!preview && !small_one) character_area = (gs_rect){ cx - radius * 1.2f, cy - radius * 1.2f, radius * 2.4f, radius * 2.4f };
        bool listening = !preview && (a->mood == LISTENING || (a->always && a->mood == IDLE));
        gs_rect hint_line = gs_cut_top(&room, px * 1.8f);
        gs_ui_text(ui, hint_line, now, small, listening ? ACCENT : DIM, 0);
        // The microphone's level while it is open, at the right of the hint, so being heard shows.
        if (!preview && a->mic) {
            gs_rect meter = { hint_line.x + hint_line.w - 56, hint_line.y + hint_line.h / 2 - 3, 56, 6 };
            gs_ui_round(ui, meter, 3, RAISED);
            gs_ui_round(ui, (gs_rect){ meter.x, meter.y, meter.w * SDL_clamp(a->level, 0, 1), meter.h }, 3, ACCENT);
        }
        gs_rect toggle = gs_cut_top(&room, px * 2);
        const char *always_label = a->always ? "always on: on" : "always on: off";
        float tw = gs_ui_text_width(ui, always_label, small) + 24;
        gs_rect sw = { toggle.x + (toggle.w - tw) / 2, toggle.y, tw, toggle.h };
        gs_ui_outline(ui, sw, sw.h / 2, 1, a->always ? ACCENT : BORDER);
        gs_ui_text(ui, sw, always_label, small, a->always ? ACCENT : gs_ui_hovered(ui, sw) ? TEXT : DIM, 0);
        if (!preview && full > 0.9f && gs_ui_clicked(ui, sw)) set_always(a, !a->always);
        gs_ui_opacity(ui, 1);
        gs_ui_clip(ui, NULL);
    }
    // What was said and the reply: the rest of the screen, a page a finger scrolls, back at its top for each
    // new reply so it reads from the start.
    // The line above the conversation, with a handle at its middle: a tap, or a drag up or down, tucks
    // the character away or brings it back (not while folded for the on-screen keyboard).
    gs_cut_top(&r, 12);
    gs_ui_fill(ui, (gs_rect){ r.x, r.y, r.w, 1 }, BORDER);
    if (!folded) {
        gs_rect grip = { r.x + r.w / 2 - 40, r.y - 12, 80, 24 };
        bool hot = !preview && gs_ui_hovered(ui, grip);
        gs_ui_fill(ui, (gs_rect){ r.x + r.w / 2 - 26, r.y - 3, 52, 7 }, BACKGROUND);
        gs_ui_round(ui, (gs_rect){ r.x + r.w / 2 - 20, r.y - 2, 40, 5 }, 2.5f, hot ? ACCENT : BORDER);
        if (!preview) grip_area = grip;
        if (!preview && gs_ui_clicked(ui, grip)) a->compact = !a->compact, save_settings(a);
    } else if (!preview) grip_area = (gs_rect){ 0 };
    gs_cut_top(&r, 10);
    if (!preview) chat_area = (gs_rect){ r.x, r.y, r.w, chat_area.y + chat_area.h - r.y };
    conversation(ui, a, r, key);
    // Text selected in the messages, copied by Copy in Android's toolbar over it, which comes as Ctrl+C.
    if (!preview && gp_rich_selection() && gs_ui_key(ui, SDLK_C, SDL_KMOD_CTRL)) gs_clipboard_set(gp_rich_selection()), gp_rich_unselect();
    // Scrolled away from what is being heard: a button to follow it again.
    if (!preview && a->saying && !a->following && a->line_count) {
        char follow[160] = "follow";
        if (read_elsewhere(a)) SDL_snprintf(follow, sizeof follow, "follow in %s", read_in(a));
        float w = SDL_min(gs_ui_text_width(ui, follow, small) + 28, r.w - 16), h = small * 2.2f;
        gs_rect pill = { r.x + (r.w - w) / 2, r.y + r.h - h - 8, w, h };
        gs_ui_round(ui, pill, h / 2, RAISED);
        gs_ui_outline(ui, pill, h / 2, 1, ACCENT);
        gs_ui_text(ui, pill, follow, small, ACCENT, 0);
        // (what is heard being another conversation's, that conversation opened to follow it there)
        if (gs_ui_clicked(ui, pill)) {
            if (read_elsewhere(a)) open_conversation(a, read_in(a));
            a->following = true;
        }
        follow_area = pill;
    } else follow_area = (gs_rect){ 0 };
    // Read further back: a button to the newest, with how many came meanwhile.
    if (!preview && !chat_at_end) {
        char label[32] = "↓ newest";
        if (unseen_below) SDL_snprintf(label, sizeof label, "↓ %d new", unseen_below);
        float w = gs_ui_text_width(ui, label, small) + 28, h = small * 2.2f;
        gs_rect pill = { r.x + r.w - w - 12, r.y + r.h - h - 8, w, h };
        gs_ui_round(ui, pill, h / 2, RAISED);
        gs_ui_outline(ui, pill, h / 2, 1, unseen_below ? ACCENT : BORDER);
        gs_ui_text(ui, pill, label, small, unseen_below ? ACCENT : TEXT, 0);
        if (gs_ui_clicked(ui, pill)) to_newest = true;
        newest_area = pill;
    } else newest_area = (gs_rect){ 0 };
    // The agents to pick from, over everything.
    if (!preview && a->picking) picker(ui, a, area);
}

// ---- Swiping between conversations ----

// A swipe outside the conversation's page, left or up, opens the conversation after the open one in the
// list; right or down, the one before. As pagers do (sources/swipe/NOTES.md): the screen follows the
// finger from when it has moved 16 points along one axis, with the conversation beside it coming in;
// let go, it goes on to that one after a fling (25 points and 400 points a second its way) or past
// half way, and back otherwise, easing out in at most 600 ms. With no conversation that way the
// screen moves less and less, as a rubber band does.
enum { SWIPE_SLOP = 16, FLING_DISTANCE = 25, FLING_SPEED = 400, SETTLE_MS = 600, SAMPLES = 8 };
typedef struct {
    bool down;               // a finger down outside the page: perhaps a swipe
    int axis;                // 0 until it has moved the slop, then 1 across or 2 up and down
    float x0, y0, size;      // where it went down; the screen's width or height along the axis
    float off;               // how far the screen is moved, the rubber band applied
    float pos[SAMPLES], at[SAMPLES];  // the latest offsets and their times, for the speed let go at
    int samples;
    bool settling;           // easing from `from` to `to` since `began`, over `ms`
    float from, to, ms;
    Uint64 began;
    char next[128];          // the conversation it lands on, when it goes on
    // The conversations beside the open one, before ([0]) and after ([1]), found once as the swipe
    // starts rather than on each move of the finger, as finding them reads every message kept ("" for none)
    char around[2][128];
} swipe;

// The conversation `step` from the open one in the list (1 the next, -1 the one before).
static bool beside(app *a, int step, char *out, size_t size) {
    static topic list[256];
    int n = topics(a, list, 256), at = -1;
    for (int i = 0; i < n; i++)
        if (!SDL_strcmp(list[i].who, a->open)) at = i;
    int k = at < 0 ? (step > 0 ? 0 : -1) : at + step;
    if (k < 0 || k >= n) return false;
    SDL_strlcpy(out, list[k].who, size);
    return true;
}

static float rubber(float x, float d) {
    float r = (1.0f - 1.0f / (SDL_fabsf(x) * 0.55f / d + 1.0f)) * d;
    return x < 0 ? -r : r;
}

static void swipe_step(swipe *w, app *a);

// (a press while the last swipe eases in lands it at once, so swipes can follow each other quickly)
static void swipe_down(swipe *w, app *a, float x, float y) {
    if (w->settling) w->ms = 0, swipe_step(w, a);
    *w = (swipe){ .down = true, .x0 = x, .y0 = y };
}

static void swipe_move(swipe *w, app *a, float x, float y, gs_rect area) {
    if (w->down && !w->axis && a->holding) w->down = false;  // (a finger kept still on the character is talking)
    if (!w->down) return;
    float dx = x - w->x0, dy = y - w->y0;
    if (!w->axis) {
        if (SDL_sqrtf(dx * dx + dy * dy) < SWIPE_SLOP) return;
        w->axis = SDL_fabsf(dx) >= SDL_fabsf(dy) ? 1 : 2;
        w->size = w->axis == 1 ? area.w : area.h;
        for (int k = 0; k < 2; k++)
            if (!beside(a, k ? 1 : -1, w->around[k], sizeof w->around[k])) w->around[k][0] = 0;
    }
    float raw = w->axis == 1 ? dx : dy;
    raw -= raw < 0 ? -SWIPE_SLOP : SWIPE_SLOP;  // (from where it was taken for a swipe, so it does not jump)
    w->off = w->around[raw < 0][0] ? SDL_clamp(raw, -w->size, w->size) : rubber(raw, w->size);
    if (w->samples == SAMPLES) SDL_memmove(w->pos, w->pos + 1, sizeof w->pos - sizeof *w->pos), SDL_memmove(w->at, w->at + 1, sizeof w->at - sizeof *w->at), w->samples--;
    w->pos[w->samples] = raw, w->at[w->samples] = (float)SDL_GetTicks() / 1000.0f, w->samples++;
}

static void settle(swipe *w, float to, float speed) {
    float left = SDL_fabsf(to - w->off);
    w->ms = speed > 0 ? SDL_min(SETTLE_MS, 4000.0f * left / speed) : SDL_min(SETTLE_MS, (left / w->size + 1) * 100);
    w->settling = true, w->from = w->off, w->to = to, w->began = SDL_GetTicks();
}

static void swipe_up(swipe *w, app *a) {
    bool was = w->down && w->axis;
    w->down = false;
    if (!was) return;
    // The speed over the last 0.1 s of the drag.
    float now = (float)SDL_GetTicks() / 1000.0f, speed = 0;
    int first = w->samples - 1;
    while (first > 0 && now - w->at[first - 1] <= 0.1f) first--;
    if (w->samples >= 2 && first < w->samples - 1 && w->at[w->samples - 1] > w->at[first])
        speed = (w->pos[w->samples - 1] - w->pos[first]) / (w->at[w->samples - 1] - w->at[first]);
    int step = w->off < 0 ? 1 : -1;
    SDL_strlcpy(w->next, w->around[step > 0], sizeof w->next);
    bool has = w->next[0] != 0;
    bool fling = SDL_fabsf(w->off) > FLING_DISTANCE && SDL_fabsf(speed) > FLING_SPEED && (speed < 0) == (w->off < 0);
    bool on = has && (fling || SDL_fabsf(w->off) > w->size / 2);
    settle(w, on ? -step * w->size : 0, fling ? SDL_fabsf(speed) : 0);
    if (!on) w->next[0] = 0;
}

// Each frame: the easing on, and the conversation it went to opened when it ends there.
static void swipe_step(swipe *w, app *a) {
    if (!w->settling) return;
    float t = w->ms > 0 ? SDL_min(1.0f, (float)(SDL_GetTicks() - w->began) / w->ms) : 1;
    float e = t - 1;
    w->off = w->from + (w->to - w->from) * (e * e * e * e * e + 1);
    if (t < 1) return;
    w->settling = false, w->off = 0, w->axis = 0;
    if (w->next[0]) open_conversation(a, w->next);
}

static gs_rect shifted(gs_rect r, int axis, float by) {
    if (axis == 1) r.x += by;
    else r.y += by;
    return r;
}

// ---- Pronunciation ----

// `text` spoken, in place of what is being spoken, for hearing how a spelling sounds: with the words
// taught, or with `as_written` the speech's own way.
static void sound_out(app *a, const char *text, bool as_written) {
    if (!*text || !a->link || gp_link_status(a->link, NULL, 0) != GP_OPEN) return;
    if (a->saying || a->mood == SPEAKING) gp_link_send(a->link, 'X', NULL, 0), stop_speaking(a), a->mood = IDLE;
    gp_link_send(a->link, as_written ? 'W' : 'U', text, (uint32_t)SDL_strlen(text));
    a->reply_done = false, a->audio_at = SDL_GetTicks();
    a->reply_base = gs_stream_position(a->play) + speech_left(a);
}

static void teach(app *a, const char *word, const char *say) {
    if (!a->link) return;
    gs_jval *o = gs_jval_object();
    gs_jval_set(o, "word", gs_jval_str(word));
    gs_jval_set(o, "say", gs_jval_str(say));
    char *json = gs_jval_write(o, false);
    gp_link_send(a->link, 'Y', json, (uint32_t)SDL_strlen(json));
    SDL_free(json), gs_jval_free(o);
}

// A small button with a play mark, to hear `text`.
static bool play_button(gs_ui *ui, gs_rect r) {
    bool hot = gs_ui_hovered(ui, r);
    gs_ui_round(ui, gs_inset(r, 2), 6, hot ? RAISED : PANEL);
    float s = r.h * 0.32f, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    static const float bars[3] = { 0.45f, 1.0f, 0.7f };
    for (int k = 0; k < 3; k++) {
        float bh = s * 2 * bars[k], bw = s * 0.35f;
        gs_ui_round(ui, (gs_rect){ cx - s + k * s * 0.8f, cy - bh / 2, bw, bh }, bw / 2, hot ? ACCENT : TEXT);
    }
    return gs_ui_clicked(ui, r);
}

// The words the speech says wrongly, taught how to say them: a word typed, CMUdict's way to use with
// a tap, or a spelling of one's own, each to be heard before it is kept; the words kept below, a tap
// on one to change it.
static void pronunciation_panel(gs_ui *ui, app *a, gs_rect area) {
    gs_rect m = gs_ui_modal_begin(ui, area.w - 24, area.h * 0.85f);
    gs_rect in = gs_inset(m, 12);
    gs_rect head = gs_cut_top(&in, px * 2);
    gs_rect close = gs_cut_right(&head, gs_ui_text_width(ui, "close", px) + 16);
    gs_ui_text(ui, close, "close", px, gs_ui_hovered(ui, close) ? ACCENT : TEXT, 1);
    // Each voice's own words, as its model goes wrong on its own: the voice they are for, a tap on it
    // switching to the other, as at the top of the screen.
    const char *voice = a->voice[0] ? a->voice : "mary";
    char title[64];
    SDL_snprintf(title, sizeof title, "Pronunciation for %s", voice);
    gs_rect title_r = gs_cut_left(&head, gs_ui_text_width(ui, title, px) + 8);
    gs_ui_text(ui, title_r, title, px, gs_ui_hovered(ui, title_r) ? ACCENT : DIM, -1);
    const char *other = !SDL_strcmp(voice, "owen") ? "mary" : "owen";
    if (gs_ui_clicked(ui, title_r) && a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN) gp_link_send(a->link, 'V', other, (uint32_t)SDL_strlen(other));
    bool done = gs_ui_clicked(ui, close) || gs_ui_key(ui, SDLK_AC_BACK, 0) || gs_ui_key(ui, SDLK_ESCAPE, 0);
    float row = px * 2.4f;
    char before[64];
    SDL_strlcpy(before, a->word, sizeof before);
    gs_ui_text(ui, gs_cut_top(&in, small * 1.6f), "word, and how the speech says it by itself", small, DIM, -1);
    gs_rect word = gs_cut_top(&in, row);
    gs_rect as_is = gs_cut_right(&word, row);
    gs_cut_right(&word, 6);
    gs_ui_field(ui, word, "word", a->word, sizeof a->word, "proton");
    if (play_button(ui, as_is)) sound_out(a, a->word, true);
    // (looked up on the computer once typing pauses)
    if (SDL_strcmp(before, a->word)) a->word_typed = SDL_GetTicks(), a->dictionary[0] = 0;
    if (*a->word && SDL_strcmp(a->looked_up, a->word) && SDL_GetTicks() - a->word_typed > 400 && a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN)
        gp_link_send(a->link, 'J', a->word, (uint32_t)SDL_strlen(a->word)), SDL_strlcpy(a->looked_up, a->word, sizeof a->looked_up);
    gs_cut_top(&in, 8);
    if (*a->dictionary) {
        gs_rect line = gs_cut_top(&in, row);
        gs_rect hear = gs_cut_right(&line, row);
        gs_cut_right(&line, 6);
        gs_rect use = gs_cut_right(&line, gs_ui_text_width(ui, "use", px) + 24);
        if (play_button(ui, hear)) sound_out(a, a->dictionary, true);
        if (gs_ui_button(ui, use, "use")) SDL_strlcpy(a->say_as, a->dictionary, sizeof a->say_as), gs_ui_edited(ui, "say as", a->say_as, (int)SDL_strlen(a->say_as));
        char label[200];
        SDL_snprintf(label, sizeof label, "dictionary: %s", a->dictionary);
        gs_ui_text(ui, line, label, small, TEXT, -1);
    } else if (*a->word && !SDL_strcmp(a->looked_up, a->word))
        gs_ui_text(ui, gs_cut_top(&in, row), "not in the dictionary: spell it as it sounds", small, DIM, -1);
    gs_cut_top(&in, 6);
    gs_ui_text(ui, gs_cut_top(&in, small * 1.6f), "say it as", small, DIM, -1);
    if (a->say_as_came) gs_ui_edited(ui, "say as", a->say_as, (int)SDL_strlen(a->say_as)), a->say_as_came = false;
    gs_rect say = gs_cut_top(&in, row);
    gs_rect save = gs_cut_right(&say, gs_ui_text_width(ui, "keep", px) + 28);
    gs_cut_right(&say, 6);
    gs_rect hear = gs_cut_right(&say, row);
    gs_cut_right(&say, 6);
    gs_ui_field(ui, say, "say as", a->say_as, sizeof a->say_as, "Pro-tawn");
    if (play_button(ui, hear)) sound_out(a, a->say_as, true);
    if (gs_ui_button_primary(ui, save, "keep") && *a->word && *a->say_as) teach(a, a->word, a->say_as), a->word[0] = a->say_as[0] = a->dictionary[0] = a->looked_up[0] = 0;
    // The words kept.
    gs_cut_top(&in, 14);
    gs_ui_fill(ui, (gs_rect){ in.x, in.y, in.w, 1 }, BORDER);
    gs_cut_top(&in, 8);
    if (!a->taught_count) gs_ui_text(ui, gs_cut_top(&in, row), "no words taught yet", small, DIM, -1);
    else {
        static int selected;
        float h = px * 2.2f;
        gs_ui_rows rows = gs_ui_list(ui, in, "taught", a->taught_count, h, &selected);
        for (int k = rows.first; k < rows.end; k++) {
            gs_rect r = gs_inset((gs_rect){ in.x, rows.y + k * h, in.w, h }, 4);
            gs_rect forget = gs_cut_right(&r, h);
            gs_rect hear_it = gs_cut_right(&r, h);
            char label[300];
            SDL_snprintf(label, sizeof label, "%s  \u2192  %s", a->taught[k][0], a->taught[k][1]);
            gs_ui_text(ui, r, label, small, TEXT, -1);
            if (play_button(ui, hear_it)) sound_out(a, a->taught[k][1], true);
            gs_ui_text(ui, forget, "\u00d7", px, gs_ui_hovered(ui, forget) ? OVER : DIM, 0);
            if (gs_ui_clicked(ui, forget)) teach(a, a->taught[k][0], "");
            else if (k == selected && rows.activated) {
                SDL_strlcpy(a->word, a->taught[k][0], sizeof a->word), SDL_strlcpy(a->say_as, a->taught[k][1], sizeof a->say_as);
                gs_ui_edited(ui, "word", a->word, (int)SDL_strlen(a->word)), gs_ui_edited(ui, "say as", a->say_as, (int)SDL_strlen(a->say_as));
            }
        }
        gs_ui_list_end(ui);
    }
    if (done) a->teaching = false;
    gs_ui_modal_end(ui);
}

static void setup_screen(gs_ui *ui, app *a, gs_rect area) {
    gs_ui_fill(ui, area, BACKGROUND);
    gs_rect r = gs_inset(area, 16);
    gs_rect head = gs_cut_top(&r, px * 2);
    static bool choosing;  // the characters to choose one from for all are shown
    // Back to the character, once there is a computer to talk to.
    if (a->host[0] && a->user[0]) {
        gs_rect back = gs_cut_right(&head, gs_ui_text_width(ui, "back", px) + 16);
        gs_ui_text(ui, back, "back", px, gs_ui_hovered(ui, back) ? ACCENT : TEXT, 1);
        if (gs_ui_clicked(ui, back) || (!a->teaching && (gs_ui_key(ui, SDLK_AC_BACK, 0) || gs_ui_key(ui, SDLK_ESCAPE, 0)))) {
            a->setup = choosing = false;
            if (!a->link) save_settings(a), connect_link(a);
        }
    }
    gs_ui_text(ui, head, "gear: the computer it talks to", px, BRIGHT, -1);
    float row = px * 2.4f;
    // (the rest a page that scrolls, when it is taller than the screen)
    gs_rect area_below = r;
    r = gs_ui_page_begin(ui, area_below, "setup");
    r.h = 1e6f;
    gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), "computer (name or address)", small, DIM, -1);
    gs_ui_field(ui, gs_cut_top(&r, row), "host", a->host, sizeof a->host, "example.org");
    gs_cut_top(&r, 6);
    gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), "user there, and SSH port", small, DIM, -1);
    gs_rect two = gs_cut_top(&r, row);
    gs_rect port = gs_cut_right(&two, 90);
    gs_cut_right(&two, 8);
    gs_ui_field(ui, two, "user", a->user, sizeof a->user, "user");
    gs_ui_field(ui, port, "port", a->port, sizeof a->port, "22");
    // The character: a line saying which, whose tap shows the choices and hides them again: "each" first
    // (every conversation its own), then one for all of them, seven to a row. A tap chooses one and hides
    // them, so that one is not chosen by scrolling past.
    gs_cut_top(&r, 14);
    char character_label[80];
    if (each_agent(a)) SDL_strlcpy(character_label, "character: each conversation its own", sizeof character_label);
    else SDL_snprintf(character_label, sizeof character_label, "character: %s for all", avatars[avatar_index(a->avatar)]);
    bool toggled = gs_ui_button(ui, gs_cut_top(&r, row), character_label);
    enum { PER_ROW = 7 };
    float cell = SDL_min(r.w / PER_ROW, 96);
    gs_rect choices = { 0 };
    if (choosing) gs_cut_top(&r, 6), choices = gs_cut_top(&r, cell * ((AVATARS + 1 + PER_ROW - 1) / PER_ROW));
    for (int i = -1; choosing && i < AVATARS; i++) {
        int k = i + 1;
        gs_rect c = { choices.x + (float)(k % PER_ROW) * cell, choices.y + (float)(k / PER_ROW) * cell, cell, cell };
        const char *name = i < 0 ? "each" : avatars[i];
        bool chosen = !SDL_strcmp(a->avatar, name);
        if (chosen || gs_ui_hovered(ui, c)) gs_ui_round(ui, gs_inset(c, 2), 10, chosen ? RAISED : PANEL);
        if (chosen) gs_ui_outline(ui, gs_inset(c, 2), 10, 1, ACCENT);
        if (i < 0) {  // (four of them, small, for every agent its own)
            gs_rect in = gs_inset(c, 6);
            for (int q = 0; q < 4; q++)
                if (frame_of(q * 3, REST)) gs_ui_texture(ui, (gs_rect){ in.x + (q % 2) * in.w / 2, in.y + (q / 2) * in.h / 2, in.w / 2, in.h / 2 }, frame_of(q * 3, REST), NULL);
        } else if (frame_of(i, REST)) gs_ui_texture(ui, gs_inset(c, 8), frame_of(i, REST), NULL);
        else gs_ui_text(ui, c, avatars[i], small, TEXT, 0);
        if (gs_ui_clicked(ui, c)) SDL_strlcpy(a->avatar, name, sizeof a->avatar), save_settings(a), toggled = true;
    }
    if (toggled) choosing = !choosing, gs_ui_wake(ui, 0);
    // Which new messages are read aloud, a tap going on to the next choice.
    gs_cut_top(&r, 8);
    char read_label[80];
    SDL_snprintf(read_label, sizeof read_label, "read aloud: %s", read_names[a->read]);
    if (gs_ui_button(ui, gs_cut_top(&r, row), read_label)) a->read = (a->read + 1) % 3, save_settings(a);
    // Always-on, here too for when the character is tucked away (its switch is under it).
    gs_cut_top(&r, 8);
    if (gs_ui_button(ui, gs_cut_top(&r, row), a->always ? "always on: on" : "always on: off")) set_always(a, !a->always);
    // Words said wrongly, taught on the computer.
    gs_cut_top(&r, 8);
    if (gs_ui_button(ui, gs_cut_top(&r, row), "pronunciation: words said wrongly") && a->link) {
        a->teaching = true;
        gp_link_send(a->link, 'Y', "", 0);
    }
    // The volume of what this device plays.
    gs_cut_top(&r, 14);
    char vol[32];
    SDL_snprintf(vol, sizeof vol, "volume: %.0f%%", a->volume * 100);
    gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), vol, small, DIM, -1);
    float was = a->volume;
    gs_ui_slider(ui, gs_cut_top(&r, row), "volume", &a->volume, 0, 2);
    if (a->volume != was) gs_mix_set_volume(a->volume), save_settings(a);
    // The text's size on this device, applied as it is dragged and kept when let go.
    gs_cut_top(&r, 14);
    char size[32];
    SDL_snprintf(size, sizeof size, "text size: %.0f%%", a->text_size * 100);
    gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), size, small, DIM, -1);
    float size_was = a->text_size;
    gs_ui_slider(ui, gs_cut_top(&r, row), "text size", &a->text_size, TEXT_LEAST, TEXT_MOST);
    a->text_size = SDL_roundf(a->text_size * 20) / 20;  // (in steps of 5%)
    if (a->text_size != size_was) set_text_size(ui, a, a->text_size), save_settings(a);
    // The computer's settings, shared by every device: always-on's countdown, and the recognition model.
    // (as its last greeting gave them; changing them needs the connection)
    bool on = a->link && gp_link_status(a->link, NULL, 0) == GP_OPEN;
    if (a->hear[0]) {
        gs_cut_top(&r, 14);
        gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), "the computer's, for every device", small, DIM, -1);
        gs_rect line = gs_cut_top(&r, row);
        float sign = row;
        gs_rect more = gs_cut_right(&line, sign);
        gs_rect less = gs_cut_right(&line, sign);
        char cd[64];
        SDL_snprintf(cd, sizeof cd, "always on sends after: %.0f s", a->countdown);
        gs_ui_text(ui, line, cd, px, TEXT, -1);
        char json[40];
        // (changed here at once, the computer's greeting confirming it, so quick taps each count; 0 to 10 s)
        int step = (gs_ui_button(ui, more, "+") && a->countdown < 10) - (gs_ui_button(ui, less, "-") && a->countdown > 0);
        if (step && on) {
            a->countdown = SDL_clamp(SDL_round(a->countdown) + step, 0, 10), a->countdown_at = SDL_GetTicks();
            SDL_snprintf(json, sizeof json, "{\"countdown\":%.0f}", a->countdown);
            gp_link_send(a->link, 'S', json, (uint32_t)SDL_strlen(json));
        }
        gs_cut_top(&r, 6);
        char hear[200];
        char model[128];
        SDL_strlcpy(model, a->hear, sizeof model);
        if (SDL_strstr(model, ".gguf")) *SDL_strstr(model, ".gguf") = 0;
        SDL_snprintf(hear, sizeof hear, "hears with %s, %s", model, !SDL_strcasecmp(a->device, "cpu") ? "CPU" : "GPU");
        if (gs_ui_button(ui, gs_cut_top(&r, row), hear) && on && a->hears > 1) gp_link_send(a->link, 'S', "{\"hear\":\"next\"}", 15);
        gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), a->echo ? "echo cancelling: built in" : "echo cancelling: not in this build", small, DIM, -1);
    }
    gs_cut_top(&r, 14);
    gs_ui_text(ui, gs_cut_top(&r, small * 1.6f), "this device's key, for ~/.ssh/authorized_keys there:", small, DIM, -1);
    float kh = gs_ui_text_height(ui, a->key_line, small, r.w);
    gs_ui_text_wrapped(ui, gs_cut_top(&r, kh), a->key_line, small, TEXT);
    gs_cut_top(&r, 8);
    gs_rect buttons = gs_cut_top(&r, row);
    gs_rect copy = gs_cut_left(&buttons, buttons.w / 2 - 4);
    gs_cut_left(&buttons, 8);
    if (gs_ui_button(ui, copy, "copy the key")) gs_clipboard_set(a->key_line);
    if (gs_ui_button_primary(ui, buttons, "connect")) {
        save_settings(a);
        connect_link(a);
        a->setup = false;
    }
    gs_cut_top(&r, 14);
    if (a->host_key[0]) {
        char pin[200];
        SDL_snprintf(pin, sizeof pin, "the computer's key, pinned: SHA256:%s", a->host_key);
        gs_ui_text_wrapped(ui, gs_cut_top(&r, gs_ui_text_height(ui, pin, small, r.w)), pin, small, DIM);
        gs_cut_top(&r, 6);
        if (gs_ui_button(ui, gs_cut_top(&r, row), "forget the computer's key")) a->host_key[0] = 0, save_settings(a);
    }
    char why[256];
    if (a->link && gp_link_status(a->link, why, sizeof why) == GP_FAILED) {
        gs_cut_top(&r, 10);
        float h = gs_ui_text_height(ui, why, small, r.w);
        gs_ui_text_wrapped(ui, gs_cut_top(&r, h), why, small, OVER);
    }
    gs_ui_page_end(ui, r.y + 16);
    if (a->teaching) pronunciation_panel(ui, a, area);
}

// `gear-phone --say FILE.wav [HOST USER]`: the app's connection without its window, for trying the
// server from here. It sends the recording (16 kHz mono) as held, and prints what comes back.
static int say_file(app *a, const char *wav) {
    SDL_AudioSpec spec;
    Uint8 *data;
    Uint32 len;
    if (!SDL_LoadWAV(wav, &spec, &data, &len) || spec.format != SDL_AUDIO_S16 || spec.channels != 1 || spec.freq != MIC_RATE) {
        fprintf(stderr, "need a 16 kHz mono 16-bit WAV\n");
        return 1;
    }
    printf("this phone's key: %s\n", a->key_line);
    connect_link(a);
    char why[256], type, *got;
    uint32_t n;
    for (gp_link_state st; (st = gp_link_status(a->link, why, sizeof why)) != GP_OPEN; SDL_Delay(20))
        if (st == GP_FAILED) { printf("failed: %s\n", why); return 1; }
    Uint64 t0 = SDL_GetTicks();
    for (Uint32 at = 0; at < len; at += 3200) gp_link_send(a->link, 'A', data + at, SDL_min(3200, len - at));
    gp_link_send(a->link, 'E', NULL, 0);
    double speech = 0;
    for (bool done = false; !done;) {
        if (gp_link_status(a->link, why, sizeof why) == GP_FAILED) { printf("failed: %s\n", why); return 1; }
        while (gp_link_take(a->link, &type, &got, &n)) {
            if (type == 'P') speech += n / 2.0 / SPEECH_RATE;
            else printf("%.2f s: %c %s\n", (SDL_GetTicks() - t0) / 1000.0, type, got);
            if (type == 'D' || type == 'F') done = true;
            SDL_free(got);
        }
        SDL_Delay(10);
    }
    printf("%.2f s of speech back; the computer's key SHA256:%s\n", speech, gp_link_host_key(a->link, why, sizeof why) ? why : "?");
    gp_link_close(a->link);
    return 0;
}

// An event's window coordinates in the interface's points, as gs_ui reads them: through the window's
// pixels, then gs_ui's pixels per point.
static void window_points(SDL_Window *win, gs_ui *ui, float x, float y, float *px_out, float *py_out) {
    int w, h, pw, ph;
    SDL_GetWindowSize(win, &w, &h);
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    float to_pixels = w > 0 ? (float)pw / (float)w : 1, per_point = gs_ui_scale(ui);  // (its zoom is in its scale)
    *px_out = x * to_pixels / per_point, *py_out = y * to_pixels / per_point;
}

// ---- What happens around a press, for finding a fault ----

// Each event from a press until 4 s after the finger lifts, sent to the computer's phone-debug.log
// ('D') once a frame: its type, window, which pointer or finger, button, place and time.
static char debug_buf[16384];
static size_t debug_len;
static Uint64 debug_until;
static bool debugging;  // the app's debug setting, for the event log

static void debug_line(const char *line) {
    if (SDL_GetTicks() > debug_until) return;
    int n = SDL_snprintf(debug_buf + debug_len, sizeof debug_buf - debug_len, "%s%s", debug_len ? "\n" : "", line);
    if (n > 0 && debug_len + (size_t)n < sizeof debug_buf) debug_len += (size_t)n;
}

static void debug_event(const SDL_Event *e) {
    bool press = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN || e->type == SDL_EVENT_FINGER_DOWN;
    if (!debugging) return;
    if (press || e->type == SDL_EVENT_MOUSE_BUTTON_UP || e->type == SDL_EVENT_FINGER_UP) debug_until = SDL_GetTicks() + 4000;
    char line[300];
    double t = (double)e->common.timestamp / 1e9;
    switch (e->type) {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        SDL_snprintf(line, sizeof line, "%.3f %s win=%u which=%u button=%d x=%.0f y=%.0f clicks=%d", t, e->type == SDL_EVENT_MOUSE_BUTTON_DOWN ? "mouse-down" : "mouse-up",
                     (unsigned)e->button.windowID, (unsigned)e->button.which, e->button.button, e->button.x, e->button.y, e->button.clicks);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        SDL_snprintf(line, sizeof line, "%.3f mouse-motion win=%u which=%u x=%.0f y=%.0f", t, (unsigned)e->motion.windowID, (unsigned)e->motion.which, e->motion.x, e->motion.y);
        break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
        SDL_snprintf(line, sizeof line, "%.3f finger-%s win=%u finger=%llu x=%.3f y=%.3f", t,
                     e->type == SDL_EVENT_FINGER_DOWN ? "down" : e->type == SDL_EVENT_FINGER_UP ? "up" : e->type == SDL_EVENT_FINGER_MOTION ? "motion" : "canceled",
                     (unsigned)e->tfinger.windowID, (unsigned long long)e->tfinger.fingerID, e->tfinger.x, e->tfinger.y);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        SDL_snprintf(line, sizeof line, "%.3f key-%s win=%u key=%s mod=%x", t, e->type == SDL_EVENT_KEY_DOWN ? "down" : "up", (unsigned)e->key.windowID, SDL_GetKeyName(e->key.key), (unsigned)e->key.mod);
        break;
    case SDL_EVENT_TEXT_INPUT: SDL_snprintf(line, sizeof line, "%.3f text-input win=%u text=%s", t, (unsigned)e->text.windowID, e->text.text); break;
    case SDL_EVENT_TEXT_EDITING: SDL_snprintf(line, sizeof line, "%.3f text-editing win=%u text=%s start=%d length=%d", t, (unsigned)e->edit.windowID, e->edit.text, e->edit.start, e->edit.length); break;
    default: SDL_snprintf(line, sizeof line, "%.3f event type=0x%x win=%u", t, (unsigned)e->type, (unsigned)e->window.windowID); break;
    }
    debug_line(line);
}

// ---- Updates, on the desktop ----

#if defined(GEAR_BUILD) && !defined(SDL_PLATFORM_ANDROID)
// A published build of the desktop's app keeps itself up to date as the window before it did, with
// gesso's gs_update, from the same place and with the same yes or no (update.txt in gear's data folder).
#define UPDATES "http://updates.waka.mx/gear/manifest.txt"
// The publisher's key; tools/publish-update signs with its private half.
static const Uint8 publisher[32] = {
    0x45, 0xbb, 0xa1, 0x28, 0xcb, 0x43, 0x4d, 0xe9, 0xe0, 0x8d, 0x0a, 0xc5, 0x99, 0x0a, 0x27, 0x6b,
    0x9d, 0x6c, 0xf0, 0x33, 0x08, 0xde, 0x1c, 0xad, 0x1b, 0x07, 0x9a, 0xa5, 0xcf, 0xde, 0x20, 0x7a,
};
#ifdef _WIN32
#define PROGRAM "gear.exe"
#else
#define PROGRAM "gear"
#endif

static gs_update *start_updates(SDL_Window *win) {
    const char *from = SDL_getenv("GEAR_UPDATE_FROM");
    char state[1100] = "", *pref = SDL_GetPrefPath("wakamex", "gear");
    if (pref) SDL_snprintf(state, sizeof state, "%supdate.txt", pref), SDL_free(pref);
    gs_update_config c = { .build = GEAR_BUILD, .manifest = from && *from ? from : UPDATES, .key = publisher,
                           .program = PROGRAM, .agent = "gear", .state = state[0] ? state : NULL };
    gs_update *u = gs_update_start(&c);
    if (gs_update_consent(u) == GS_UPDATE_ASK) {
        const SDL_MessageBoxButtonData buttons[] = { { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" },
                                                     { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Not now" } };
        const SDL_MessageBoxData box = { SDL_MESSAGEBOX_INFORMATION, win, "gear test build " GEAR_BUILD,
                                         "This is a test build of gear. It can keep itself up to date:\n"
                                         "it downloads each new version and restarts when you have left\n"
                                         "it alone for a couple of minutes, coming back as it was.\n\n"
                                         "Keep it up to date?", 2, buttons, NULL };
        int yes = 0;
        SDL_ShowMessageBox(&box, &yes);
        gs_update_set_consent(u, yes == 1);
    }
    return u;
}
#else
static gs_update *start_updates(SDL_Window *win) { (void)win; return NULL; }
#endif

int main(int argc, char **argv) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait");
    // `gear-phone --shot FILE setup|talk|compact|attach|muted|mutedpick|room|pick|table|tableview|question|list|swipe|type|speaking|pronounce`: a screen drawn to a picture, without a display.
    const char *shot = argc >= 4 && !SDL_strcmp(argv[1], "--shot") ? argv[2] : NULL;
    if (shot) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen"), SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    // Paused by Android (behind other apps, the phone locked), the app runs on, so a reply or message
    // being spoken plays to its end; it draws nothing until it is back (in the loop below).
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TEXT_INPUT_IMAGES, "1");  // (an image from the keyboard comes as a dropped file)
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) return 1;
    wake_event = SDL_RegisterEvents(1);
    static app a;
    a.left = -1;  // (no countdown running)
    char *pref = SDL_GetPrefPath("wakamex", "gear-phone");
    SDL_strlcpy(a.dir, pref ? pref : "", sizeof a.dir);
    SDL_free(pref);
    load_settings(&a);
    debugging = a.debug;
    bool keyed = load_key(&a);
    if (!shot) {
#ifndef SDL_PLATFORM_ANDROID
        clear_opened(&a);
#endif
        load_history(&a), load_unread(&a), load_muted(&a);
        char path[1100];
        settings_path(&a, path, sizeof path, "seen.txt");
        char *seen = SDL_LoadFile(path, NULL);
        a.seen = seen ? SDL_strtoll(seen, NULL, 10) : 0;
        SDL_free(seen);
    }
    if (shot) {
        SDL_strlcpy(a.target, "voice", sizeof a.target), SDL_strlcpy(a.voice, "mary", sizeof a.voice);
        SDL_strlcpy(a.tab, "voice", sizeof a.tab), SDL_strlcpy(a.open, "voice", sizeof a.open);
        remember(&a, "Did the gesso pin land?", "gesso", "08:30", true);
        remember(&a, "Yes, d895f7f is pushed with link finding and styled spans.", "gesso", "08:31", false);
        remember(&a, "The Kijiji search found two 3090s under 900 dollars near you.", "personal", "11:02", false);
        remember(&a, "One of them is listed as tested with a receipt.", "personal", "11:03", false);
        *unread_of(&a, "personal", true) = 2;
        remember(&a, "The production model drifts into English on long recordings. The figure is the share of common short words that are English:\n\n"
                     "| Recording | Language | Minutes | Production (`parakeet-ft-v1`) | Parakeet v3 |\n|---|---|---|---|---|\n"
                     "| Interview with an ultrarunner | German | 38.6 | 23% | 15% |\n| Comedy highlights | German | 42.9 | 52% | 18% |\n"
                     "| Comedy set | German | 12.8 | 63% | 19% |\n| Guided meditation | Italian | 11.2 | 4% | 4% |\n"
                     "| Talk on tarot | Italian | 44.7 | 31% | 4% |\n| Video on earning with AI videos | Portuguese | 31.0 | 9% | 0% |\n"
                     "| Exam strategy | Portuguese | 15.4 | 8% | 1% |\n\n- German shares words like \"in\", \"so\", \"was\" and \"will\" with English, so a clean German transcript scores about 15% here.",
                 "transcribe", "12:53", false);
        if (!SDL_strcmp(argv[3], "table")) SDL_strlcpy(a.open, "transcribe", sizeof a.open);
        if (!SDL_strcmp(argv[3], "all")) SDL_strlcpy(a.open, ALL, sizeof a.open);  // (every conversation together)
        if (!SDL_strcmp(argv[3], "compact")) a.compact = true;
        if (!SDL_strcmp(argv[3], "muted") || !SDL_strcmp(argv[3], "mutedpick"))  // (voice and personal muted)
            SDL_strlcpy(a.muted[0], "voice", 128), SDL_strlcpy(a.muted[1], "personal", 128), a.muted_count = 2;
        if (!SDL_strcmp(argv[3], "attach"))  // (two files picked to send with the next message)
            SDL_strlcpy(a.attached_name[0], "screenshot.png", 128), SDL_strlcpy(a.attached_name[1], "notes.pdf", 128), a.attached_count = 2,
            SDL_strlcpy(a.typed, "what do you make of these?", sizeof a.typed);
        if (!SDL_strcmp(argv[3], "room")) {  // (a room: each member's messages under its name and harness)
            static const char *const said[][3] = { { "priv-opus", "claude", "The trace buffer shader is the cause: with it off, both PRs pass the GPU suite." },
                                                   { "priv-astra", "codex", "Agreed. I'll rerun the Wine suite on 644916e to confirm." },
                                                   { "priv-neon", "agy", "Done: 68 and 77 pass, with and without diagnostics." } };
            for (int i = 0; i < 3; i++) {
                remember(&a, said[i][2], "priv-room", "12:3", false);
                SDL_strlcpy(a.history[a.count - 1].speaker, said[i][0], 128), SDL_strlcpy(a.history[a.count - 1].harness, said[i][1], 32);
            }
            SDL_strlcpy(a.open, "priv-room", sizeof a.open);
        }
        if (!SDL_strcmp(argv[3], "tableview"))  // (the transcribe conversation's table at its full size)
            for (int i = 0; i < a.count; i++) {
                const char *at = SDL_strstr(a.history[i].text, "| Recording");
                if (at) {
                    const char *end = SDL_strstr(at, "\n\n");
                    a.viewing = SDL_strndup(at, end ? (size_t)(end - at) : SDL_strlen(at)), SDL_strlcpy(a.open, "transcribe", sizeof a.open);
                }
            }
        if (!SDL_strcmp(argv[3], "list")) {  // (numbered items with bullets nested in one)
            remember(&a, "These bear on it:\n\n9. A fee. The game files say 400,000 LUX, about 4,000 EVE at today's rate.\n10. Swapped verbs: the closest names are confusion set disambiguation and pseudowords.\n11. Front ends:\n   - eSpeak NG uses rules: \"reed\" unless an earlier word sets a past flag.\n   - misaki uses a spaCy tagger and a lexicon.\n\nAgainst the README:\n- Google found \"read\"-type homographs harder than meaning-type ones.\n- NeMo uses a classifier.", "infobase", "16:29", false);
            SDL_strlcpy(a.open, "infobase", sizeof a.open);
        }
        if (!SDL_strcmp(argv[3], "question")) {  // (an agent's question with its answers, the second pressed)
            remember(&a, "Should this project take on the light client?\n\n1. Build it here (Recommended): build it in this repo next.\n\n2. Feasibility probe first: half a day against one peer, then report.\n\n3. Decline: out of this project's scope.", "re-opus", "18:26", false);
            a.history[a.count - 1].actions = SDL_strdup("o1\tBuild it here (Recommended)\no2\tFeasibility probe first\no3\tDecline\n");
            remember(&a, "Should the probe also decode block bodies?", "re-opus", "18:40", false);
            a.history[a.count - 1].actions = SDL_strdup("p1\tYes\np2\tNo, admission only\n"), a.history[a.count - 1].chose = 2;
            SDL_strlcpy(a.open, "re-opus", sizeof a.open);
        }
        if (!SDL_strncmp(argv[3], "receipts", 8)) {  // (many receipts between messages, folded or, for "receiptsopen", not)
            static const char *const said[][2] = { { "Now the notes.", "18:15" }, { "[pending] gmind -> coq4\nRequest ID: 1", "18:23" }, { "[pending] agent-job -> coq4\nRequest ID: 2", "18:25" },
                                                   { "[queued] agent-job -> coq4\nRequest ID: 2", "18:25" }, { "[submitted] gmind -> coq4\nRequest ID: 1", "18:48" },
                                                   { "[delivery-failed] gmind -> coq4\nRequest ID: 3", "19:01" }, { "[pending] gmind -> coq4\nRequest ID: 4", "19:22" },
                                                   { "The run is done: the station is an empty shell.", "19:30" }, { "[pending] gmind -> coq4\nRequest ID: 5", "19:41" }, { "[submitted] gmind -> coq4\nRequest ID: 5", "19:41" } };
            for (int i = 0; i < 10; i++) remember(&a, said[i][0], "coq4", said[i][1], false), a.history[a.count - 1].quiet = said[i][0][0] == '[';
            a.history[a.count - 9].run_open = !SDL_strcmp(argv[3], "receiptsopen");
            SDL_strlcpy(a.open, "coq4", sizeof a.open);
        }
        remember(&a, "What did the agents get done this morning?", "voice", "09:12", true);
        remember(&a, "[submitted] agent-job -> voice\nRequest ID: 2abb5edd-119b-52e0-b14e-4d9a7a9881c7\nprompt accepted by Wakterm", "voice", "09:12", false);
        a.history[a.count - 1].quiet = true;
        remember(&a, "Three things. The transcribe agent fixed the Spanish drift, gear's phone app got a searchable agent picker, and the fellows site is up.", "voice", "09:12", false);
        remember(&a, "Can you check whether the build finished?", "voice", "10:40", true);
        a.reply = NULL;
        remember(&a, "The build finished at 4:12 and all 31 tests passed. I published it and restarted gear on your PC; the notes are at https://github.com/wakamex/gear/blob/main/README.md.\n\nThe transcribe agent found that the production model drifts into English on every long Spanish and French recording it tested, and switching back to base Parakeet fixes it. Trading3's walk-forward test came back positive for large non-vault accounts but failed for vaults.\n\nYou also started prep for something with nine days left, with the progcomp agent planning around Python basics. The fellows agent built a study site, and gear's Android app got a scrollable agent picker with search.", "voice", "10:41", false);
        remember(&a, "[pending] agent-job -> voice\nRequest ID: 0adc9d1e-a328-58de-b80e-e3b27826e207\n\nJob t54-measure succeeded, exited 0, after 3m.", "voice", "10:42", false);
        a.history[a.count - 1].quiet = true;
        remember(&a, "[submitted] agent-job -> voice\nRequest ID: 0adc9d1e-a328-58de-b80e-e3b27826e207\nprompt accepted by Wakterm", "voice", "10:42", false);
        a.history[a.count - 1].quiet = true, a.history[a.count - 1].unfolded = true;
        // (the agents, voice's mid-turn as gear's and hearsay's are, and the list of them open for "pick")
        static const char *names[][2] = { { "voice", "voice" }, { "personal_claude", "personal" }, { "gear_claude", "gear" }, { "gesso", "gesso" },
                                          { "hearsay_claude", "hearsay" }, { "hyperliquid_participant_feed_re_claude", "re-opus" }, { "aeroplan_claude", "aeroplan" } };
        for (int i = 0; i < 7; i++) SDL_strlcpy(a.agents[i][0], names[i][0], 128), SDL_strlcpy(a.agents[i][1], names[i][1], 128);
        a.agent_count = 7, a.busy[0] = a.busy[2] = a.busy[4] = true;
        a.picking = !SDL_strcmp(argv[3], "pick") || !SDL_strcmp(argv[3], "mutedpick");
    }
    if (argc >= 3 && !SDL_strcmp(argv[1], "--say")) {
        if (argc >= 5) SDL_strlcpy(a.host, argv[3], sizeof a.host), SDL_strlcpy(a.user, argv[4], sizeof a.user);
        return keyed ? say_file(&a, argv[2]) : 1;
    }
#ifdef SDL_PLATFORM_ANDROID
    SDL_RequestAndroidPermission("android.permission.RECORD_AUDIO", NULL, NULL);
    // The microphone as for a call (AAUDIO_INPUT_PRESET_VOICE_COMMUNICATION): with the phone's own echo
    // cancelling, before the computer's.
    SDL_SetHint(SDL_HINT_ANDROID_AAUDIO_INPUT_PRESET, "7");
    char ime[1024];
    if (a.debug) gs_android_keyboard_log(ime, sizeof ime);  // (the first call starts recording the keyboard's calls)
#endif
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "gear");
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 400);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 760);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    SDL_Window *win = SDL_CreateWindowWithProperties(p);
    main_window = win, picked_lock = SDL_CreateMutex();
#ifndef SDL_PLATFORM_ANDROID
    // (a window that opens without the keyboard, as after an update in the background, is away until it gets it)
    away = win && !(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS);
#endif
    SDL_Renderer *ren = SDL_CreateRenderer(win, NULL);
    SDL_SetRenderVSync(ren, 1);
    gs_fontset *fonts = gs_fontset_system();
    char font[1100];
    SDL_snprintf(font, sizeof font, "%sClankerMono-Regular.ttf", SDL_GetBasePath());
    gs_fontset_prepend(fonts, font);
    // Emoji from gear's own font (Twemoji's, in colour), the same on every system and before the
    // system's, whose emoji Android 17 draws half a line above their place.
    SDL_snprintf(font, sizeof font, "%sClankerTwemoji.ttf", SDL_GetBasePath());
    gs_fontset_prepend(fonts, font);
    gs_ui *ui = gs_ui_new(win, ren, fonts);
    gs_jobs *jobs = gs_jobs_new(2);
    pictures = gs_images_new(ren, jobs, 64 * 1024 * 1024);  // (messages' pictures, compressed, 64 MB at most)
    gs_update *update = shot ? NULL : start_updates(win);
    Uint64 input_at = SDL_GetTicks();  // (the last key, click or touch, for when an update may restart)
    bool restart = false;
    // (gesso's controls, buttons, fields and the box to type in, with text the size of the rest)
    set_text_size(ui, &a, a.text_size);
    load_avatars(ren);
    who_lock = SDL_CreateMutex();
    if (!shot) gs_notify_init("gear", "org.wakamex.gear", NULL, notification_clicked);

    gs_mix_open(MIX_RATE);
    gs_mix_set_volume(a.volume);
    a.play = gs_stream_new(MIX_RATE, 8.0, 0.08);
    gs_mix_add(gs_stream_render, a.play);
    const SDL_AudioSpec speech = { SDL_AUDIO_S16, 1, SPEECH_RATE }, mix = { SDL_AUDIO_F32, 2, MIX_RATE };
    a.conv = SDL_CreateAudioStream(&speech, &mix);

    a.setup = shot ? !SDL_strcmp(argv[3], "setup") || !SDL_strcmp(argv[3], "pronounce") : !a.host[0] || !a.user[0];
    if (shot) SDL_strlcpy(a.hear, "parakeet-ft-v1-Q4_K_M.gguf", sizeof a.hear), SDL_strlcpy(a.device, "Vulkan0", sizeof a.device), a.hears = 3, a.echo = true, a.countdown = 3;
    if (shot && !SDL_strcmp(argv[3], "pronounce")) {
        a.teaching = true, a.taught_count = 2;
        SDL_strlcpy(a.word, "lepton", sizeof a.word), SDL_strlcpy(a.looked_up, "lepton", sizeof a.looked_up);
        SDL_strlcpy(a.dictionary, "lehp-tahn", sizeof a.dictionary), SDL_strlcpy(a.say_as, "Lep-tawn", sizeof a.say_as);
        SDL_strlcpy(a.taught[0][0], "proton", 128), SDL_strlcpy(a.taught[0][1], "Pro-tawn", 128);
        SDL_strlcpy(a.taught[1][0], "meson", 128), SDL_strlcpy(a.taught[1][1], "May-zawn", 128);
    }
    if (!keyed) SDL_strlcpy(a.key_line, "could not make a key for this phone", sizeof a.key_line);
    if (!a.setup && !shot) connect_link(&a);
    int frames = 0;
    Uint64 start = SDL_GetTicks();
    Uint64 back_at = 0, back_event = 0;  // (when the app came back in front, until its first frame is told)
    // Where the finger (or mouse) went down, in the interface's points, and whether it has moved since.
    float press_x = 0, press_y = 0;
    bool down = false, went_down = false, went_up = false, moved = false;
    static swipe sw;
    gs_rect last_area = { 0, 0, 400, 760 };
    if (shot && !SDL_strcmp(argv[3], "speaking"))  // (the newest reply of the open conversation being spoken)
        for (int i = a.count - 1; i >= 0; i--)
            if (!a.history[i].mine && !SDL_strcmp(a.history[i].who, a.open)) {
                a.saying = a.history[i].text, a.mood = SPEAKING, a.following = true;
                const char *t = a.saying, *heard = SDL_strstr(t, "The transcribe agent"), *next = heard ? SDL_strstr(heard, "Trading3") : NULL;
                if (next) a.lines[0].start = (int)(heard - t), a.lines[0].end = (int)(next - t), a.lines[0].at = 0, a.line_count = 1, a.lines_of = t;
                break;
            }
    if (shot && !SDL_strcmp(argv[3], "sound")) {  // (an agent's message with two sounds attached, the first, GEAR_SOUND's file, come and playing)
        const char *path = SDL_getenv("GEAR_SOUND");
        char files[2400];
        SDL_snprintf(files, sizeof files, "%s\tvarro-owen.mp3\nother\ta voice note with a long name that does not fit.ogg\n", path ? path : "none");
        remember(&a, "The attached file has the four voices.\n[attached: varro-owen.mp3]", "machinegod", "23:12", false);
        a.history[a.count - 1].files = SDL_strdup(files);
        SDL_strlcpy(a.open, "machinegod", sizeof a.open);
        size_t n = 0;
        void *bytes = path ? SDL_LoadFile(path, &n) : NULL;
        if (bytes) SDL_strlcpy(the_sound.path, path, sizeof the_sound.path), sound_come(bytes, n), SDL_free(bytes);
    }
    if (shot && !SDL_strncmp(argv[3], "picture", 7)) {  // (an agent's message with a picture attached, the picture here already; "pictureview", it whole)
        char path[1100], files[1200];
        SDL_snprintf(path, sizeof path, "%savatars/cactus-rest.png", SDL_GetBasePath());
        SDL_snprintf(files, sizeof files, "%s\tcactus.png\n", path);
        remember(&a, "Here is the figure.\n[attached: cactus.png]", "knowcap", "15:04", false);
        a.history[a.count - 1].files = SDL_strdup(files);
        SDL_strlcpy(a.open, "knowcap", sizeof a.open);
        size_t n = 0;
        void *bytes = SDL_LoadFile(path, &n);
        if (bytes) gs_images_put(pictures, path, bytes, n), had_pictures[had_count++] = SDL_murmur3_32(path, SDL_strlen(path), 0), SDL_free(bytes);
        if (!SDL_strcmp(argv[3], "pictureview")) a.viewing = SDL_strdup(path), a.viewing_picture = true, SDL_strlcpy(a.viewing_name, "cactus.png", sizeof a.viewing_name);
    }
    if (shot && !SDL_strcmp(argv[3], "type")) SDL_strlcpy(a.typed, "Can you check whether the phone build passed, and if it did, install it on the PC too?", sizeof a.typed), gs_ui_focus(ui, "compose");
    if (shot && !SDL_strcmp(argv[3], "swipe")) sw.axis = 1, sw.size = 400, sw.off = -170, beside(&a, 1, sw.around[1], sizeof sw.around[1]);  // (40% of the way to the next)
    Uint64 typed_at = 0, frame_at = 0;  // (in ns: the frame's first key event, and when the frame took it)
    bool space_talking = false;  // Space is held to talk
    float drag_x = 0, drag_y = 0;  // where the finger or mouse was, for dragging a table at full size
    for (bool running = true; running;) {
        SDL_Event e;
        // How long to wait for what comes next: drawn often only while something moves fast (talking,
        // speaking, listening, a swipe, a countdown, speech playing, the interface's own scrolling and
        // caret); ten times a second while it thinks or soon after a touch; and otherwise only to blink,
        // woken by any frame from the computer.
        // (whether the computer's frame woke the wait just ended, for the minute's count below)
        int was_woken = SDL_SetAtomicInt(&woken, 0);
        // (a reply read aloud pauses a sound being played, not to be heard over it)
        if (a.mood == SPEAKING && sound_playing()) gs_sound_play(the_sound.sound, false);
        // The speaker's stream closed after 10 s with nothing to play, and opened again when there is: an
        // open one is fed silence all the while, which keeps the phone's audio hardware awake and its
        // processor from sleeping. (Kept open while listening, whose echo cancelling reads what plays.)
        static bool sound_open = true;
        static Uint64 sound_at;
        if (speech_left(&a) > 0 || a.saying || a.mood == SPEAKING || a.mic || a.always || the_video.sounding || sound_playing()) {
            sound_at = SDL_GetTicks();
            if (!sound_open) sound_open = gs_mix_open(MIX_RATE);
        } else if (sound_open && SDL_GetTicks() - sound_at > 10000) gs_mix_close(), sound_open = false;
        // Audio focus while speech or a video's sound plays, and a second after, so it is kept between
        // one sentence and the next: Android Auto plays the phone's sound in the car only for the app that
        // holds it (and gs_mix_focus moves sound already playing to a car connected meanwhile). (Not while only listening, as other apps' sound stays paused while it is held.)
        // phone-debug.log is told whether Android gave it and where the sound goes, two seconds on and each 30 after.
        static Uint64 heard_at, asked_at, route_at;
        static bool focused;
        if (speech_left(&a) > 0 || a.saying || a.mood == SPEAKING || the_video.sounding || sound_playing()) {
            heard_at = SDL_GetTicks();
            if (focused || !asked_at || heard_at - asked_at > 1000) {  // (refused: asked again each second)
                if (!asked_at) route_at = heard_at + 2000;
                asked_at = heard_at;
                focused = gs_mix_focus(true);
            }
        } else if (SDL_GetTicks() - heard_at > 1000) gs_mix_focus(false), focused = false, asked_at = route_at = 0;
#ifdef SDL_PLATFORM_ANDROID
        if (route_at && SDL_GetTicks() > route_at && a.link) {
            char route[64], line[160];
            gs_mix_route(route, sizeof route);
            int len = SDL_snprintf(line, sizeof line, "sound: %s, focus %s, to device types %s", gs_mix_in_car() ? "in a car" : "not in a car", focused ? "given" : "refused", route);
            gp_link_send(a.link, 'D', line, (uint32_t)SDL_min(len, (int)sizeof line - 1));
            route_at = SDL_GetTicks() + 30000;
        }
#endif
        bool lively = a.holding || a.pressing || a.mood == LISTENING || a.mood == SPEAKING || sw.settling || sw.axis || a.left >= 0 || speech_left(&a) > 0 ||
                      (a.always && a.mic);
        resting = !lively && a.mood != THINKING && SDL_GetTicks() - input_at > 30000;
        // (a swipe at the screen's own rate; talking and speech at 30 a second, which their animations need no more than)
        int wait = lively ? (sw.settling || sw.axis ? 5 : 33) : resting ? 1000 : 100;
        // SDL keeps the screen on for as long as an app is in front, unless told otherwise: here only while
        // talking, listening or reading aloud, and it goes off by the device's own timeout the rest of the time.
        bool keep_on = a.holding || a.mood == LISTENING || a.mood == SPEAKING || speech_left(&a) > 0 || (a.always && a.mic);
        if (keep_on == SDL_ScreenSaverEnabled()) keep_on ? SDL_DisableScreenSaver() : SDL_EnableScreenSaver();
        if (resting) {  // (to the next blink's start or end: 0.14 s every 4.1 s of the character's clock)
            float c = SDL_fmodf((float)(SDL_GetTicks() - start) / 1000.0f, 4.1f);
            wait = (int)(1000 * (c < 0.14f ? 0.14f - c : 4.1f - c)) + 1;
        }
        if (a.link && gp_link_queued(a.link)) wait = SDL_min(wait, 250);  // (how much of a file is left to send, kept current)
        int ui_wait = gs_ui_wait_ms(ui);
        bool ui_asked = ui_wait >= 0 && ui_wait < wait;
        if (ui_asked) wait = SDL_max(ui_wait, 1);
        // (frames drawn each minute and why, to phone-debug.log, for what keeps the screen being drawn: in
        // front only, where frames are drawn; behind other apps the loop goes on drawing nothing)
        static int frames_drawn, why_lively, why_thinking, why_touched, why_resting, why_ui, why_woken;
        static Uint64 counted_at;
        if (!SDL_GetAtomicInt(&behind)) {
            frames_drawn++, why_ui += ui_asked, why_woken += was_woken;
            if (lively) why_lively++;
            else if (resting) why_resting++;
            else if (a.mood == THINKING) why_thinking++;
            else why_touched++;
        }
        if (!counted_at) counted_at = SDL_GetTicks();
        if (SDL_GetTicks() - counted_at >= 60000 && !SDL_GetAtomicInt(&behind) && a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN) {  // (not behind other apps, where it would wake the radio each minute)
            char line[800];
            char cpu[300];
            cpu_since(&minute_cpu, cpu, sizeof cpu);
            int n = SDL_snprintf(line, sizeof line, "frames in the last minute: %d (lively %d, thinking %d, soon after a touch %d, resting %d; the interface asked for %d; woken by the computer %d); now holding %d pressing %d mood %d swipe %d/%d countdown %.1f speech left %.2f mic %d, interface wait %d; %s",
                                 frames_drawn, why_lively, why_thinking, why_touched, why_resting, why_ui, why_woken, a.holding, a.pressing, (int)a.mood, sw.settling, sw.axis, a.left, speech_left(&a), a.always && a.mic, ui_wait, cpu);
            gp_link_send(a.link, 'D', line, (uint32_t)n);
            frames_drawn = why_lively = why_thinking = why_touched = why_resting = why_ui = why_woken = 0, counted_at = SDL_GetTicks();
        }
        if (SDL_GetAtomicInt(&behind)) wait = speech_left(&a) > 0 || a.saying ? 20 : 500;
        if (SDL_WaitEventTimeout(&e, wait)) {
            do {
                if (e.type == SDL_EVENT_QUIT) running = false;
                if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL) input_at = SDL_GetTicks();
                // Leaving the app ends what is being said; coming back, the connection is made again.
                if (e.type == SDL_EVENT_DID_ENTER_BACKGROUND) {
                    char unused[300];
                    cpu_since(&behind_cpu, unused, sizeof unused);  // (counted from here)
                    stop_holding(&a, "the app going behind");
                    SDL_SetAtomicInt(&behind, 1);
                    a.to_read_count = 0;  // (what came while in front and was not read yet is not read later)
                    if (a.link) gp_link_set_background(a.link, true);
                }
#ifndef SDL_PLATFORM_ANDROID
                if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_MINIMIZED || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED || e.type == SDL_EVENT_WINDOW_RESTORED) {
                    bool now = e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_MINIMIZED;
                    if (now != away) away = now, tell_away(&a);
                }
#endif
                if (e.type == SDL_EVENT_WILL_ENTER_FOREGROUND) {
                    SDL_SetAtomicInt(&behind, 0);
                    back_at = SDL_GetTicksNS(), back_event = e.common.timestamp;
                    char cpu[300];
                    cpu_since(&behind_cpu, cpu, sizeof cpu);
                    // (the minute's count starts again from here, rather than taking in the time behind)
                    frames_drawn = why_lively = why_thinking = why_touched = why_resting = why_ui = why_woken = 0, counted_at = SDL_GetTicks();
                    char unused[300];
                    cpu_since(&minute_cpu, unused, sizeof unused);  // (the next minute's counted from here, not from before)
                    SDL_snprintf(behind_note, sizeof behind_note, "while behind: %d frames, %d messages, %d notified, %d failed to notify, %d the user's or Panetone's, %d muted; %s",
                                 SDL_SetAtomicInt(&behind_frames, 0), SDL_SetAtomicInt(&behind_messages, 0), SDL_SetAtomicInt(&behind_shown, 0),
                                 SDL_SetAtomicInt(&behind_failed, 0), SDL_SetAtomicInt(&behind_own, 0), SDL_SetAtomicInt(&behind_muted, 0), cpu);
                    if (a.link) gp_link_set_background(a.link, false);
                }
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
                    window_points(win, ui, e.button.x, e.button.y, &press_x, &press_y);
                    down = went_down = true, moved = false;
                    finger.x = press_x, finger.y = press_y, finger.at = SDL_GetTicks(), finger.down = true, finger.moved = finger.held = false;
                    // (a swipe starts outside the conversation's page, which scrolls: on the character, or on the bar
                    // under the page, the box to type in among it unless what is typed scrolls, or the drag
                    // is a mouse's, which selects text there)
                    bool on_bar = gs_rect_contains(compose_area, press_x, press_y) && !compose_scrolls && e.button.which == SDL_TOUCH_MOUSEID;
                    if (!a.setup && !a.picking && !a.viewing && (!gs_rect_contains(chat_area, press_x, press_y) || on_bar) && !gs_rect_contains(grip_area, press_x, press_y)) swipe_down(&sw, &a, press_x, press_y);
                    drag_x = press_x, drag_y = press_y;
                }
                if (e.type == SDL_EVENT_MOUSE_WHEEL && a.viewing) {  // (moved by the wheel too, Shift for across)
                    float wx = e.wheel.x, wy = e.wheel.y;
                    if (SDL_GetModState() & SDL_KMOD_SHIFT) wx = wy, wy = 0;
                    a.view_x -= wx * 40, a.view_y -= wy * 40;
                }
                if (e.type == SDL_EVENT_MOUSE_MOTION && down) {
                    float x, y;
                    window_points(win, ui, e.motion.x, e.motion.y, &x, &y);
                    if ((x - press_x) * (x - press_x) + (y - press_y) * (y - press_y) > 12 * 12) moved = finger.moved = true;
                    if (a.viewing) a.view_x -= x - drag_x, a.view_y -= y - drag_y;  // (a table at full size, dragged)
                    drag_x = x, drag_y = y;
                    if (!a.viewing) swipe_move(&sw, &a, x, y, last_area);
                }
                if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) down = finger.down = false, went_up = true, swipe_up(&sw, &a);
                if (e.type == SDL_EVENT_FINGER_CANCELED) touch_taken = true;
                if (e.type == SDL_EVENT_KEY_DOWN) finger.held = false;  // (Enter on the list opens again)
                debug_event(&e);
                // (the oldest key or typed text of the frame, for timing what typing waits for)
                if ((e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_KEY_DOWN) && !typed_at) typed_at = e.common.timestamp, frame_at = SDL_GetTicksNS();
                // F1 and F2 go to the conversation with the newest unseen reply and with the oldest, as in
                // wakterm, passing muted ones by; F3 mutes the open conversation, or unmutes it; F4 opens all.
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && !a.setup && !a.viewing && (e.key.key == SDLK_F1 || e.key.key == SDLK_F2 || e.key.key == SDLK_F3 || e.key.key == SDLK_F4)) {
                    char to[128];
                    if (e.key.key == SDLK_F3) { if (a.open[0] && !is_all(a.open)) toggle_muted(&a, a.open); }
                    else if (e.key.key == SDLK_F4) a.picking = false, open_conversation(&a, ALL);
                    else if (unseen_conversation(&a, e.key.key == SDLK_F1, to, sizeof to)) a.picking = false, open_conversation(&a, to), gs_ui_focus(ui, "compose");
                    continue;
                }
                // Alt+Up and Alt+Down go to the conversation before and after the open one in the list, as a
                // swipe does, wherever the keyboard is; with Shift, to the next one that way with replies unseen.
                if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_UP || e.key.key == SDLK_DOWN) && (e.key.mod & SDL_KMOD_ALT) && !a.setup && !a.viewing) {
                    char to[128];
                    int step = e.key.key == SDLK_DOWN ? 1 : -1;
                    if ((e.key.mod & SDL_KMOD_SHIFT ? next_unread : beside)(&a, step, to, sizeof to)) a.picking = false, open_conversation(&a, to), gs_ui_focus(ui, "compose");
                    continue;
                }
                // A file dropped on the window, or an image the phone's keyboard puts in, goes with the next
                // message; so does an image pasted (Ctrl+V or Shift+Insert) from the clipboard.
                if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) { attach(&a, e.drop.data, false); continue; }
                if (e.type == SDL_EVENT_KEY_DOWN && !a.setup && !a.viewing && !a.picking &&
                    ((e.key.key == SDLK_V && (e.key.mod & SDL_KMOD_CTRL)) || (e.key.key == SDLK_INSERT && (e.key.mod & SDL_KMOD_SHIFT))) && paste_image(&a))
                    continue;
                // Alt+E opens the conversation list (and closes it), wherever the keyboard is.
                if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_E && (e.key.mod & SDL_KMOD_ALT) && !e.key.repeat && !a.setup && !a.viewing) {
                    a.picking = !a.picking;
                    if (a.picking && a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN) gp_link_send(a.link, 'L', NULL, 0);
                    continue;
                }
                bool taken = gs_ui_event(ui, &e);
                // With a keyboard, Space held talks as the character held does (a tap stops what is being
                // said, or in always-on sends now), unless a field has the keyboard; Escape stops a reply.
                if (!taken && !a.setup && !a.picking && (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP)) {
                    bool press = e.type == SDL_EVENT_KEY_DOWN;
                    if (e.key.key == SDLK_SPACE && press && !e.key.repeat && !gs_ui_focused(ui, "compose")) {
                        if (a.always) tap_always(&a);
                        else if (!a.holding) {
                            begin_press(&a);
                            if (a.pressing) start_holding(&a), space_talking = true;
                        }
                    } else if (e.key.key == SDLK_SPACE && !press && space_talking) {
                        space_talking = false;
                        if (SDL_GetTicks() - a.held_at < 400 && (a.saying || a.mood == SPEAKING)) {  // (a tap: stop what is said)
                            a.holding = false, a.level = 0;
                            if (!a.always) close_mic(&a);
                            gp_link_send(a.link, 'X', NULL, 0), stop_speaking(&a), a.mood = IDLE;
                        } else stop_holding(&a, "the key let go");
                    } else if (e.key.key == SDLK_ESCAPE && press && !a.viewing && (a.saying || a.mood == SPEAKING) && a.link)
                        gp_link_send(a.link, 'X', NULL, 0), stop_speaking(&a), a.mood = IDLE;
                }
            } while (SDL_PollEvent(&e));
        }
        if (gp_rich_began()) debug_line("frame: a new selection began in the messages");
        if (debug_len && a.link && SDL_GetTicks() < debug_until + 500) gp_link_send(a.link, 'D', debug_buf, (uint32_t)debug_len);
        debug_len = 0;
#ifdef SDL_PLATFORM_ANDROID
        // Each call the on-screen keyboard made on SDL's input connection, with SDL's text after it,
        // to the computer's phone-debug.log as the compose lines go, for faults in typing.
        while (a.debug && gs_android_keyboard_log(ime, sizeof ime))
            if (a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN) {
                char line[1100];
                int n = SDL_snprintf(line, sizeof line, "ime %s", ime);
                gp_link_send(a.link, 'D', line, (uint32_t)SDL_min(n, (int)sizeof line - 1));
            }
#endif
        take_frames(&a);
        take_picked(&a);
        // A notification tapped opens its conversation.
        char opened[128];
        SDL_LockMutex(who_lock);
        SDL_strlcpy(opened, tapped, sizeof opened), tapped[0] = 0;
        SDL_UnlockMutex(who_lock);
        if (*opened) open_conversation(&a, opened);
        if (a.holding) send_audio(&a);
        else always_listen(&a);
        // Android's back leaves the app from the character, and goes back from settings and the agents.
        SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, a.setup || a.picking || a.teaching ? "1" : "0");
        // The computer's key, pinned once it is first seen.
        char seen[128];
        if (SDL_SetAtomicInt(&network_changed, 0) && a.link) gp_link_reconnect(a.link), debug_line("the network changed: connecting again");
        // (once greeted on this connection: what is sent before is dropped, and a session left from the
        // connection before, which a reconnect on coming back makes likely, is not this one's greeting)
        if (behind_note[0] && a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN && a.session && a.session == gp_link_session(a.link))
            gp_link_send(a.link, 'D', behind_note, (uint32_t)SDL_strlen(behind_note)), behind_note[0] = 0;
        if (a.link && !a.host_key[0] && gp_link_status(a.link, NULL, 0) == GP_OPEN && gp_link_host_key(a.link, seen, sizeof seen))
            SDL_strlcpy(a.host_key, seen, sizeof a.host_key), save_settings(&a);

        // Behind other apps, or with the phone locked, the loop goes on (the speech playing) without drawing.
        if (SDL_GetAtomicInt(&behind)) continue;
        gs_rect area = gs_ui_begin(ui);
        // The whole width: in portrait what the safe area keeps clear at the sides (the back gesture's
        // edges, the screen's rounded corners) covers nothing a line of text minds.
        int out_w, out_h;
        if (SDL_GetCurrentRenderOutputSize(ren, &out_w, &out_h) && out_w < out_h) area.x = 0, area.w = (float)out_w / gs_ui_scale(ui);
        float t = (float)(SDL_GetTicks() - start) / 1000.0f;
        last_area = area;
        swipe_step(&sw, &a);
        // (the characters of the conversations beside the open one, loaded before a swipe brings them in)
        static char ready_for[128];
        if (!sw.axis && SDL_strcmp(ready_for, a.open)) {
            SDL_strlcpy(ready_for, a.open, sizeof ready_for);
            char near[128];
            for (int step = -1; step <= 1; step += 2)
                if (beside(&a, step, near, sizeof near)) frame_of(character_of(&a, near), REST);
        }
        // (by where the list was last frame: the tap that opened it does not close it)
        bool was_picking = a.picking;
        // A finger on the conversation takes it from following what is heard (the follow button excepted).
        if (went_down && !a.setup && !a.picking && gs_rect_contains(chat_area, press_x, press_y) && !gs_rect_contains(compose_area, press_x, press_y) &&
            !gs_rect_contains(follow_area, press_x, press_y))
            a.following = false;
        // A press outside the box to type in (and its send button) puts the keyboard away.
        if (went_down && !a.setup && !a.picking && !gs_rect_contains(compose_area, press_x, press_y) && gs_ui_focused(ui, "compose")) gs_ui_focus(ui, NULL);
        tapped_outside = a.picking && went_up && !moved && !gs_rect_contains(picker_area, press_x, press_y);
        if (a.setup) setup_screen(ui, &a, area);
        else {
            // Mid-swipe, the conversation beside the open one comes in beside it.
            char next[128];
            int step = sw.off < 0 ? 1 : -1;
            if (sw.off != 0 && SDL_strlcpy(next, sw.around[step > 0], sizeof next) && next[0]) {
                preview = true;
                talk_screen(ui, &a, shifted(area, sw.axis, sw.off + step * sw.size), t, next);
                preview = false;
            }
            // A table clicked: shown at its full size in place of the talk screen, which is not drawn under it
            // (its controls there, such as settings, would take the clicks meant for the table's).
            if (!a.viewing) talk_screen(ui, &a, sw.off != 0 ? shifted(area, sw.axis, sw.off) : area, t, a.open);
            char *clicked = gp_rich_take_table();
            if (clicked) close_video(), SDL_free(a.viewing), a.viewing = clicked, a.viewing_picture = a.viewing_video = false, a.view_x = a.view_y = 0, went_down = false;
            if (a.viewing) table_screen(ui, &a, area);
            // A press is on the character only where it went down, not where the pointer was last.
            bool on_character = went_down && !a.picking && !a.viewing && gs_rect_contains(character_area, press_x, press_y);
            if (a.always) {
                // (a tap, let go where it went down: a finger that moves is swiping)
                if (went_up && !moved && !was_picking && !a.picking && gs_rect_contains(character_area, press_x, press_y)) tap_always(&a);
            } else {
                if (on_character && !a.holding) begin_press(&a);
                if (a.pressing && (moved || !down)) {
                    // (a tap, let go before it was a hold and without moving, stops what is being spoken)
                    if (!moved && (a.saying || a.mood == SPEAKING) && a.link) gp_link_send(a.link, 'X', NULL, 0), stop_speaking(&a), a.mood = IDLE;
                    drop_press(&a);
                }
                else if (a.pressing && SDL_GetTicks() - a.held_at >= HOLD_MS) start_holding(&a);
                if (!down && a.holding && !space_talking) stop_holding(&a, touch_taken ? "Android taking the touch" : "the finger lifting");
            }
            went_down = went_up = false;
        }
        gs_ui_end(ui);
        if (shot && ++frames >= 4) { gs_draw_save_png(ren, shot); running = false; }
        Uint64 drawn = SDL_GetTicksNS();
        SDL_RenderPresent(ren);
        if (gs_images_end_frame(pictures)) gs_ui_wake(ui, 0);  // (a picture decoded: drawn at once)
        // (back in front: how long from the system's word of it to the first frame shown, to phone-debug.log)
        if (back_at && a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN && a.session && a.session == gp_link_session(a.link)) {
            Uint64 now = SDL_GetTicksNS();
            char line[160];
            int n = SDL_snprintf(line, sizeof line, "back in front: first frame %.0f ms after the app heard of it, %.0f ms after the system's event", (now - back_at) / 1e6, (now - back_event) / 1e6);
            gp_link_send(a.link, 'D', line, (uint32_t)n);
            back_at = 0;
        }
        // Typing's delay, to the computer's phone-debug.log: from the key's event to the frame showing
        // it, of which the frame's drawing and its presenting.
        if (a.debug && typed_at && a.link && gp_link_status(a.link, NULL, 0) == GP_OPEN) {
            Uint64 now = SDL_GetTicksNS();
            char line[200];
            int n = SDL_snprintf(line, sizeof line, "typing: key at %.3f ms, %.1f ms from it to the frame shown (waiting %.1f, drawing %.1f, presenting %.1f)",
                                 typed_at / 1e6, (now - typed_at) / 1e6, (frame_at - typed_at) / 1e6, (drawn - frame_at) / 1e6, (now - drawn) / 1e6);
            gp_link_send(a.link, 'D', line, (uint32_t)n);
        }
        typed_at = 0;
        // A newer build in place, and the app idle for two minutes: it restarts as the new build.
        bool busy = a.holding || a.pressing || a.mood != IDLE || a.saying || speech_left(&a) > 0 || a.typed[0];
        if (gs_update_due(update, busy, input_at)) restart = true, running = false;
    }
    stop_holding(&a, "the app closing");
    save_come(&a);  // (an answer pressed in the last frame)
    gp_link_close(a.link);
    gs_mix_close();
    gs_images_free(pictures), pictures = NULL;
    gs_jobs_free(jobs);
    gs_ui_free(ui);
    if (restart) {
        const char *args[72];
        int n = 0;
        for (int i = 0; i < argc && n < 70; i++)
            if (i == 0 || SDL_strcmp(argv[i], "--restarted")) args[n++] = argv[i];
        args[n] = NULL;
        if (!gs_update_restart_as(update, n, (char **)args)) SDL_Log("gear: the new build could not be started: %s", SDL_GetError());
    }
    gs_update_free(update);  // (a run that ends without it counts against a build on trial)
    SDL_Quit();
    return 0;
}
