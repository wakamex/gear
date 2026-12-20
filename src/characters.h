// The characters, by name: their frames are assets/avatars/NAME-rest.png and the rest. The app draws
// them; the hub gives each conversation one (characters.json), so both keep this one list. New ones go
// at the end, so a kept choice's place does not change.
#pragma once

static const char *const gear_characters[] = { "tomato", "fox", "robot", "mallow", "shroomy", "steep", "tansy", "ruffle",
                                                 "hedgehog", "cactus", "cloud", "skunk", "octopus", "tortoise", "horn", "plant", "snail", "origami", "owl", "waffle", "rock", "clam", "kite", "jellyfish", "envelope", "manta", "lantern", "yarn", "crystal", "spool", "capybara", "puff", "volcano", "pangolin", "anteater", "gingerbread", "penguin", "elephant", "toucan", "dumpling", "domino", "accordion", "bat", "block",
                                                 "clock", "bee", "lemon", "koala", "sunflower", "lobster", "lamb", "backpack",
                                                 "hippo" };
enum { GEAR_CHARACTERS = (int)(sizeof gear_characters / sizeof *gear_characters) };
