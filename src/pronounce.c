#include "pronounce.h"
#include <SDL3/SDL.h>
#include <string.h>
#include "gs_json.h"
#include "models.h"
#include "speakable.h"

typedef struct { char word[64], say[128]; } taught;
enum { MOST = 1000 };
// Each voice's list (gear_book): Pocket's and owen's.
static taught lists[2][MOST];
static int counts[2];
static SDL_Time loaded[2] = { -1, -1 };  // each file's time when it was read
static SDL_Mutex *lock;
static taught *list;  // the book in use, between begin and end
static int *count;

static void path_of(gear_book book, char *out, size_t size) {
    char *pref = SDL_GetPrefPath("wakamex", "gear");
    SDL_snprintf(out, size, "%s%s", pref ? pref : "", book == GEAR_BOOK_OWEN ? "pronunciations-owen.txt" : "pronunciations.txt");
    SDL_free(pref);
}

static void lower(char *s) {
    for (; *s; s++) *s = (char)SDL_tolower((unsigned char)*s);
}

// The list from the file, when it has changed since it was read (under the lock).
static void refresh(gear_book book) {
    char path[1100];
    path_of(book, path, sizeof path);
    SDL_PathInfo info;
    SDL_Time at = SDL_GetPathInfo(path, &info) ? info.modify_time : 0;
    if (at == loaded[book]) return;
    loaded[book] = at, *count = 0;
    char *text = at ? SDL_LoadFile(path, NULL) : NULL, *save = NULL;
    for (char *line = text ? SDL_strtok_r(text, "\n", &save) : NULL; line && *count < MOST; line = SDL_strtok_r(NULL, "\n", &save)) {
        char *tab = SDL_strchr(line, '\t');
        if (!tab || tab == line || !tab[1]) continue;
        *tab = 0;
        size_t n = SDL_strlen(tab + 1);
        if (n && tab[n] == '\r') tab[n] = 0;
        SDL_strlcpy(list[*count].word, line, sizeof list[*count].word), lower(list[*count].word);
        SDL_strlcpy(list[*count].say, tab + 1, sizeof list[*count].say);
        (*count)++;
    }
    SDL_free(text);
}

static void begin(gear_book book) {
    static SDL_InitState once;
    if (SDL_ShouldInit(&once)) lock = SDL_CreateMutex(), SDL_SetInitialized(&once, true);
    SDL_LockMutex(lock);
    book = book == GEAR_BOOK_OWEN ? GEAR_BOOK_OWEN : GEAR_BOOK_POCKET;
    list = lists[book], count = &counts[book];
    refresh(book);
}

static void end(void) { SDL_UnlockMutex(lock); }

static const taught *find(const char *word, size_t n) {
    for (int i = 0; i < *count; i++)
        if (SDL_strlen(list[i].word) == n && !SDL_strncasecmp(list[i].word, word, n)) return &list[i];
    return NULL;
}

static bool letter(char c) { return SDL_isalpha((unsigned char)c); }  // (so "proton's" is the word and its 's)

// ---- Words spelled two ways, as they are said ----
//
// redreed (https://github.com/wakamex/redreed, installed beside gear) says from a sentence which way each
// "read" is said, "red" (past) or "reed" (present, base form, noun), which no speech model gets right every
// time: "The agent read the file" is past, "please read it" and "read-only" are not; and the same for 38
// other words such as live, close, record, use and resume. Started once and kept, it is given the text as
// one line and answers with the letters to replace (byte offsets) and what to write there, its capitals
// right ("read-only" as "reed" for its first four letters, "record" as "rekord" or "recoard"). The other
// words' spellings are chosen for owen's front end ("clohss", "yoose"), so mary is given "read" alone.
// Without redreed the text is said as written. Its small language model (GEAR_MODEL_READ, downloaded with
// the models), when it is there, answers where it is sure and the rules elsewhere, in 43 ms a reply on
// average; a word it is unsure of is left as written. It takes up to 0.44 s to start, so the hub starts it
// at once (gear_pronounce_start).

static SDL_Process *redreed;
static bool redreed_missing;  // (it did not start: not tried again)
static bool redreed_model;    // (started with its model)
enum { MOST_SAID = 256 };
typedef struct { int from, to; char say[32]; } said;  // the text's bytes from..to, to be written as `say`

static void redreed_stop(void) {
    // (waited for, or it stays behind as a zombie)
    if (redreed) SDL_KillProcess(redreed, true), SDL_WaitProcess(redreed, true, NULL), SDL_DestroyProcess(redreed), redreed = NULL;
}

// Each word of `text` redreed spells as it is said, into `out` in order; the count, 0 when redreed cannot
// say (under the lock). One that fails is started again for the next text, always with its model: a
// computer too busy to answer in time, or one that ran out of memory, costs the one text and no more.
static int redreed_answer(const char *text, said *out, bool with_model) {
    if (redreed_missing) return 0;
    if (!redreed) {
        char path[1200];
        const char *base = SDL_GetBasePath(), *other = SDL_getenv("GEAR_REDREED");
        if (other && *other) SDL_strlcpy(path, other, sizeof path);
        else SDL_snprintf(path, sizeof path, "%sredreed", base ? base : "");
        // (its language model, in the models folder, answers where it is sure, and the rules elsewhere)
        char model[1200] = "";
        const char *dir = gear_models_dir();
        if (dir) gear_model_path(dir, GEAR_MODEL_READ, model, sizeof model);
        redreed_model = with_model && dir && SDL_GetPathInfo(model, NULL);
        const char *args[] = { path, "--spans", redreed_model ? "--model" : NULL, model, NULL };
        SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetPointerProperty(p, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(p, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_INHERITED);
        redreed = SDL_CreateProcessWithProperties(p);
        SDL_DestroyProperties(p);
        if (!redreed) { SDL_Log("redreed is not beside gear (%s): \"read\" is said as written", SDL_GetError()); redreed_missing = true; return 0; }
    }
    // The text as one line: its line breaks as spaces, which keeps every byte's place.
    size_t n = SDL_strlen(text);
    char *line = SDL_malloc(n + 1);
    for (size_t k = 0; k < n; k++) line[k] = text[k] == '\n' || text[k] == '\r' ? ' ' : text[k];
    line[n] = '\n';
    SDL_IOStream *in = SDL_GetProcessInput(redreed), *out_io = SDL_GetProcessOutput(redreed);
    bool ok = in && out_io && SDL_WriteIO(in, line, n + 1) == n + 1 && SDL_FlushIO(in);
    SDL_free(line);
    char answer[8192];
    size_t got = 0;
    bool late = false;
    for (Uint64 since = SDL_GetTicks(); ok && (!got || answer[got - 1] != '\n');) {
        if (got == sizeof answer - 1) { ok = false; break; }
        late = SDL_GetTicks() - since > 5000;  // (before looking: an answer that came while gear itself was held up counts)
        size_t k = SDL_ReadIO(out_io, answer + got, 1);
        if (k) { got += k; continue; }
        if (SDL_GetIOStatus(out_io) != SDL_IO_STATUS_NOT_READY) ok = late = false;
        else if (late) ok = false;
        else SDL_Delay(1);
    }
    if (!ok) {
        // (ended by itself with its model, which may be damaged: this text by the rules alone)
        bool rules = redreed_model && !late;
        SDL_Log("redreed %s: this text is said %s", late ? "did not answer in 5 s" : "stopped", rules ? "by its rules alone" : "as written");
        redreed_stop();
        if (!rules) return 0;
        int count = redreed_answer(text, out, false);
        redreed_stop();
        return count;
    }
    answer[got] = 0;
    // START END SPELLING triples, in order through the text.
    int count = 0;
    for (char *c = answer; count < MOST_SAID;) {
        char *e;
        long a = SDL_strtol(c, &e, 10);
        if (e == c) break;
        long b = SDL_strtol(e, &c, 10);
        while (*c == ' ') c++;
        const char *word = c;
        while (*c && *c != ' ' && *c != '\n') c++;
        if (a < (count ? out[count - 1].to : 0) || b <= a || b > (long)n || c == word || c - word >= (long)sizeof out->say) continue;
        out[count] = (said){ (int)a, (int)b, "" };
        SDL_memcpy(out[count].say, word, (size_t)(c - word));
        count++;
    }
    return count;
}

static int redreed_says(const char *text, said *out) { return redreed_answer(text, out, true); }

void gear_pronounce_start(void) {
    said says[MOST_SAID];
    begin(GEAR_BOOK_POCKET);
    redreed_says("read", says);
    end();
}

char *gear_pronounce(gear_book book, const char *text) { return gear_pronounce_map(book, text, NULL, NULL); }

// `out_from[k]` for each byte k written: `from` of the text's byte it stands for (a taught word's
// first), when there is a `from`.
char *gear_pronounce_map(gear_book book, const char *text, const int *from, int **out_from) {
    begin(book);
    said says[MOST_SAID];
    int said_count = redreed_says(text, says), next = 0;
    if (book != GEAR_BOOK_OWEN) {  // (mary: "read" and its compounds alone, "re-red", "mis-red")
        int kept = 0;
        for (int k = 0; k < said_count; k++) {
            char letters[64];
            SDL_strlcpy(letters, text + says[k].from, (size_t)SDL_min(says[k].to - says[k].from + 1, (int)sizeof letters));
            if (SDL_strcasestr(letters, "read")) says[kept++] = says[k];
        }
        said_count = kept;
    }
    size_t cap = SDL_strlen(text) * 2 + 64, len = 0;
    char *out = SDL_malloc(cap);
    int *map = from ? SDL_malloc(cap * sizeof *map) : NULL;
#define MAPPED(k, i) \
    do { \
        if (map) map[k] = from[i]; \
    } while (0)
    for (const char *s = text; *s;) {
        // A word as redreed spells it, before the taught words.
        while (next < said_count && says[next].from < (int)(s - text)) next++;
        if (next < said_count && says[next].from == (int)(s - text)) {
            const said *r = &says[next++];
            size_t sn = SDL_strlen(r->say);
            if (len + sn + 8 >= cap) cap = (len + sn + 8) * 2, out = SDL_realloc(out, cap), map = map ? SDL_realloc(map, cap * sizeof *map) : NULL;
            for (size_t k = 0; k < sn; k++) MAPPED(len + k, r->from);
            SDL_memcpy(out + len, r->say, sn), len += sn;
            s = text + r->to;
            goto room;
        }
        if (!letter(*s)) { MAPPED(len, s - text); out[len++] = *s++; goto room; }
        const char *e = s;
        while (letter(*e)) e++;
        bool part = next < said_count && says[next].from < (int)(e - text);  // (a word redreed spells part of)
        if (part) e = text + says[next].from;
        size_t n = (size_t)(e - s);
        // The word, or its plural: "protons" as the taught "proton" and its "s".
        const taught *t = part ? NULL : find(s, n);
        size_t stem = n;
        if (!t && n > 2 && (e[-1] == 's' || e[-1] == 'S')) t = find(s, stem = n - 1);
        if (!t && n > 3 && (e[-1] == 's' || e[-1] == 'S') && (e[-2] == 'e' || e[-2] == 'E')) t = find(s, stem = n - 2);
        if (t) {
            size_t at = len;
            size_t sn = SDL_strlen(t->say);
            if (len + sn + n + 8 >= cap) cap = (len + sn + n + 8) * 2, out = SDL_realloc(out, cap), map = map ? SDL_realloc(map, cap * sizeof *map) : NULL;
            for (size_t k = 0; k < sn; k++) MAPPED(len + k, s - text);
            SDL_memcpy(out + len, t->say, sn), len += sn;
            // (a capital where the word had one, at the start of a sentence)
            if (SDL_isupper((unsigned char)*s)) out[at] = (char)SDL_toupper((unsigned char)out[at]);
            for (size_t k = stem; k < n; k++) MAPPED(len + k - stem, s + k - text);
            SDL_memcpy(out + len, s + stem, n - stem), len += n - stem;
        } else {
            if (len + n + 8 >= cap) cap = (len + n + 8) * 2, out = SDL_realloc(out, cap), map = map ? SDL_realloc(map, cap * sizeof *map) : NULL;
            for (size_t k = 0; k < n; k++) MAPPED(len + k, s + k - text);
            SDL_memcpy(out + len, s, n), len += n;
        }
        s = e;
    room:
        if (len + 8 >= cap) cap *= 2, out = SDL_realloc(out, cap), map = map ? SDL_realloc(map, cap * sizeof *map) : NULL;
    }
#undef MAPPED
    out[len] = 0;
    if (map) map[len] = from[SDL_strlen(text)];
    if (out_from) *out_from = map;
    end();
    return out;
}

char *gear_pronounce_reply(gear_book book, const char *reply) { return gear_pronounce_reply_map(book, reply, NULL); }

char *gear_pronounce_reply_map(gear_book book, const char *reply, int **from) {
    int *spoken_from = NULL;
    char *spoken = gear_speakable_map(reply, from ? &spoken_from : NULL), *said = gear_pronounce_map(book, spoken, spoken_from, from);
    SDL_free(spoken), SDL_free(spoken_from);
    return said;
}

static bool save(gear_book book) {
    char path[1100];
    path_of(book, path, sizeof path);
    size_t cap = (size_t)*count * 200 + 1, len = 0;
    char *text = SDL_malloc(cap);
    text[0] = 0;
    for (int i = 0; i < *count; i++) len += (size_t)SDL_snprintf(text + len, cap - len, "%s\t%s\n", list[i].word, list[i].say);
    bool ok = SDL_SaveFile(path, text, len);
    SDL_free(text);
    SDL_PathInfo info;
    if (ok && SDL_GetPathInfo(path, &info)) loaded[book] = info.modify_time;
    return ok;
}

bool gear_pronounce_set(gear_book book, const char *word, const char *say) {
    char w[64];
    SDL_strlcpy(w, word, sizeof w), lower(w);
    if (!*w || SDL_strchr(w, ' ') || SDL_strchr(w, '\t') || SDL_strchr(say, '\t') || SDL_strchr(say, '\n')) return false;
    begin(book);
    int at = -1;
    for (int i = 0; i < *count; i++)
        if (!SDL_strcmp(list[i].word, w)) at = i;
    if (!*say) {
        if (at >= 0) SDL_memmove(&list[at], &list[at + 1], (size_t)(*count - at - 1) * sizeof *list), (*count)--;
    } else {
        if (at < 0 && *count < MOST) at = (*count)++;
        if (at >= 0) SDL_strlcpy(list[at].word, w, sizeof list[at].word), SDL_strlcpy(list[at].say, say, sizeof list[at].say);
    }
    bool ok = save(book);
    end();
    return ok;
}

bool gear_pronounce_get(gear_book book, const char *word, char *out, size_t size) {
    begin(book);
    const taught *t = find(word, SDL_strlen(word));
    if (t) SDL_strlcpy(out, t->say, size);
    end();
    return t != NULL;
}

char *gear_pronounce_list(gear_book book) {
    begin(book);
    gs_jval *a = gs_jval_array();
    for (int i = 0; i < *count; i++) {
        gs_jval *o = gs_jval_object();
        gs_jval_set(o, "word", gs_jval_str(list[i].word));
        gs_jval_set(o, "say", gs_jval_str(list[i].say));
        gs_jval_push(a, o);
    }
    end();
    char *json = gs_jval_write(a, false);
    gs_jval_free(a);
    return json;
}

// ---- CMUdict ----

// ARPAbet's sounds as plain letters: the vowels as in "ah", "may", "see", the consonants as spelled.
static const char *sound(const char *p) {
    static const char *const table[][2] = {
        { "AA", "ah" }, { "AE", "a" },  { "AH", "uh" }, { "AO", "aw" }, { "AW", "ow" }, { "AY", "eye" }, { "EH", "eh" },
        { "ER", "er" }, { "EY", "ay" }, { "IH", "ih" }, { "IY", "ee" }, { "OW", "oh" }, { "OY", "oy" },  { "UH", "uu" },
        { "UW", "oo" }, { "B", "b" },   { "CH", "ch" }, { "D", "d" },   { "DH", "th" }, { "F", "f" },    { "G", "g" },
        { "HH", "h" },  { "JH", "j" },  { "K", "k" },   { "L", "l" },   { "M", "m" },   { "N", "n" },    { "NG", "ng" },
        { "P", "p" },   { "R", "r" },   { "S", "s" },   { "SH", "sh" }, { "T", "t" },   { "TH", "th" },  { "V", "v" },
        { "W", "w" },   { "Y", "y" },   { "Z", "z" },   { "ZH", "zh" },
    };
    for (size_t i = 0; i < SDL_arraysize(table); i++)
        if (!SDL_strcmp(table[i][0], p)) return table[i][1];
    return "";
}

void gear_pronounce_respell(const char *phones, char *out, size_t size) {
    // The phones without their stress digits, and which are vowels (all of ARPAbet's begin with one).
    char p[64][4];
    bool vowel[64];
    int n = 0;
    for (const char *s = phones; *s && n < 64;) {
        while (*s == ' ') s++;
        int k = 0;
        for (; *s && *s != ' '; s++)
            if (!SDL_isdigit((unsigned char)*s) && k < 3) p[n][k++] = *s;
        if (!k) continue;
        p[n][k] = 0;
        vowel[n] = SDL_strchr("AEIOU", p[n][0]) != NULL;
        n++;
    }
    // Syllables: each vowel with the consonants before it, a run of two or more between vowels split
    // after its first, so "P R OW T AA N" is "proh-tahn".
    out[0] = 0;
    size_t len = 0;
    int last_vowel = -1;
    for (int i = 0; i < n; i++) {
        if (vowel[i]) {
            if (last_vowel >= 0) {
                int between = i - last_vowel - 1, keep = between >= 2 ? 1 : 0;
                for (int j = last_vowel + 1; j <= last_vowel + keep; j++) len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "%s", sound(p[j]));
                len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "-");
                for (int j = last_vowel + 1 + keep; j < i; j++) len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "%s", sound(p[j]));
            } else
                for (int j = 0; j < i; j++) len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "%s", sound(p[j]));
            len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "%s", sound(p[i]));
            last_vowel = i;
        }
    }
    for (int j = last_vowel + 1; j < n; j++) len += (size_t)SDL_snprintf(out + len, size > len ? size - len : 0, "%s", sound(p[j]));
}

bool gear_pronounce_suggest(const char *models, const char *word, char *out, size_t size) {
    char path[1100], w[64];
    SDL_snprintf(path, sizeof path, "%s/cmudict.dict", models);
    SDL_strlcpy(w, word, sizeof w), lower(w);
    size_t n = SDL_strlen(w), len = 0;
    char *all = n ? SDL_LoadFile(path, &len) : NULL;
    bool found = false;
    for (char *line = all; line && line < all + len && !found;) {
        char *e = memchr(line, '\n', (size_t)(all + len - line));
        if (!e) e = all + len;
        if ((size_t)(e - line) > n && !SDL_strncmp(line, w, n) && line[n] == ' ') {
            char phones[256];
            size_t m = SDL_min((size_t)(e - line) - n - 1, sizeof phones - 1);
            SDL_memcpy(phones, line + n + 1, m), phones[m] = 0;
            char *hash = SDL_strchr(phones, '#');  // (a comment after the phones)
            if (hash) *hash = 0;
            gear_pronounce_respell(phones, out, size);
            found = true;
        }
        line = e + 1;
    }
    SDL_free(all);
    return found;
}
