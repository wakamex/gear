// The characters, by name: their frames are assets/avatars/NAME-rest.png and the rest. The app draws
// them; the hub gives each conversation one (characters.json), so both keep this one list. New ones go
// at the end, so a kept choice's place does not change.
#pragma once

static const char *const gear_characters[] = { "tomato", "fox", "girl", "robot", "mallow", "shroomy", "steep", "nori", "sunday", "tansy", "zuri", "ruffle" };
enum { GEAR_CHARACTERS = (int)(sizeof gear_characters / sizeof *gear_characters) };
