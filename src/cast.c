#include "cast.h"
#include "characters.h"
#include "gs_json.h"
#include <SDL3/SDL.h>

int gear_cast_find(const gear_cast *cast, const char *who) {
    for (int i = 0; i < cast->count; i++)
        if (!SDL_strcmp(cast->of[i].who, who)) return i;
    return -1;
}

static bool in_use(const gear_cast_entry *e, long long now) { return now - e->used < GEAR_CAST_DAYS * 86400LL; }

// When a conversation with the character, `but` aside, was last used, if one is in use; 0 when it is free.
static long long users(const gear_cast *cast, int character, int but, long long now) {
    long long last = 0;
    for (int i = 0; i < cast->count; i++)
        if (i != but && cast->of[i].character == character && in_use(&cast->of[i], now)) last = SDL_max(last, cast->of[i].used);
    return last;
}

static int pick(const gear_cast *cast, const char *who, int but, long long now) {
    Uint32 h = 2166136261u;
    for (const char *c = who; *c; c++) h = (h ^ (Uint8)*c) * 16777619u;
    int start = (int)(h % GEAR_CHARACTERS), best = start;
    for (int k = 0; k < GEAR_CHARACTERS; k++) {
        int c = (start + k) % GEAR_CHARACTERS;
        long long last = users(cast, c, but, now);
        if (!last) return c;
        if (last < users(cast, best, but, now)) best = c;
    }
    return best;
}

bool gear_cast_use(gear_cast *cast, const char *who, long long now) {
    int i = gear_cast_find(cast, who);
    if (i >= 0) {
        gear_cast_entry *e = &cast->of[i];
        bool taken = !in_use(e, now) && users(cast, e->character, i, now);
        e->used = SDL_max(e->used, now);
        if (!taken) return false;
        int c = pick(cast, who, i, now);
        bool other = c != e->character;
        return e->character = c, other;
    }
    if (cast->count == GEAR_CAST) {
        int oldest = 0;
        for (int k = 1; k < cast->count; k++)
            if (cast->of[k].used < cast->of[oldest].used) oldest = k;
        SDL_memmove(&cast->of[oldest], &cast->of[oldest + 1], (size_t)(--cast->count - oldest) * sizeof *cast->of);
    }
    int c = pick(cast, who, -1, now);
    gear_cast_entry *e = &cast->of[cast->count++];
    SDL_strlcpy(e->who, who, sizeof e->who), e->character = c, e->used = now;
    return true;
}

void gear_cast_load(gear_cast *cast, const char *text, size_t len, long long now) {
    cast->count = 0;
    gs_json *doc = text ? gs_json_parse(text, len) : NULL;
    for (gs_jv x = doc ? gs_json_first(gs_json_root(doc)) : NULL; x && cast->count < GEAR_CAST; x = gs_json_next(x)) {
        const char *who = gs_json_str(gs_json_get(x, "who"), ""), *name = gs_json_str(gs_json_get(x, "character"), "");
        int c = -1;
        for (int k = 0; k < GEAR_CHARACTERS; k++)
            if (!SDL_strcmp(gear_characters[k], name)) c = k;
        if (!*who || c < 0) continue;
        gear_cast_entry *e = &cast->of[cast->count++];
        SDL_strlcpy(e->who, who, sizeof e->who), e->character = c, e->used = (long long)gs_json_num(gs_json_get(x, "used"), (double)now);
    }
    gs_json_free(doc);
    for (int i = 0; i < cast->count; i++) {
        gear_cast_entry *e = &cast->of[i];
        bool later = false;  // (another in use has its character, used since or, used at once, listed before)
        for (int k = 0; k < cast->count && in_use(e, now); k++)
            later = later || (k != i && cast->of[k].character == e->character && (cast->of[k].used > e->used || (cast->of[k].used == e->used && k < i)));
        if (!later) continue;
        int c = pick(cast, e->who, i, now);
        if (!users(cast, c, i, now)) e->character = c;
    }
}

char *gear_cast_text(const gear_cast *cast) {
    gs_jval *list = gs_jval_array();
    for (int i = 0; i < cast->count; i++) {
        const gear_cast_entry *e = &cast->of[i];
        gs_jval *o = gs_jval_object();
        gs_jval_set(o, "who", gs_jval_str(e->who)), gs_jval_set(o, "character", gs_jval_str(gear_characters[e->character])), gs_jval_set(o, "used", gs_jval_num((double)e->used));
        gs_jval_push(list, o);
    }
    char *json = gs_jval_write(list, true);
    gs_jval_free(list);
    return json;
}
