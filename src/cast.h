// The character each conversation is shown with, given by the hub so that no two in use share one while
// there are characters to spare, and kept in characters.json in gear's data folder. A conversation is in
// use for two weeks after its last message, the user's or its agent's; one quiet for longer keeps its
// character until another is given it, and gets a free one if it is used again after that.
#pragma once

#include <stdbool.h>
#include <stddef.h>

enum { GEAR_CAST = 256, GEAR_CAST_DAYS = 14 };
typedef struct { char who[128]; int character; long long used; } gear_cast_entry;  // (used: when its last message came, in seconds since 1970)
typedef struct { gear_cast_entry of[GEAR_CAST]; int count; } gear_cast;

// The entry of `who`, or -1.
int gear_cast_find(const gear_cast *cast, const char *who);
// A message in the conversation of `who` at `now`: it is given a character if it has none, or another one
// if the one it had went to a conversation in use while it was quiet. A new one is offered the one its name
// picks (FNV-1a), then the next not in use, and when all are, the one of the conversation quiet longest. When
// the list is full, the conversation quiet longest leaves it. True when a character was given.
bool gear_cast_use(gear_cast *cast, const char *who, long long now);
// The characters as characters.json keeps them: read from its text (NULL or damaged for none), where of two
// conversations in use that share one, the one quiet longer is given a free one if there is any; an entry
// without a time counts as used `now`. And written, for the caller to SDL_free.
void gear_cast_load(gear_cast *cast, const char *text, size_t len, long long now);
char *gear_cast_text(const gear_cast *cast);
