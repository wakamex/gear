# Characters

The phone app's characters. The first four, each four frames of the same size and place: at rest, blinking, speaking and listening. They were generated on 2026-11-15 with Codex's image generation (model gpt-6.1-sol), run through AOP with the sealed profile, as one 2 by 2 character sheet each on a transparent background:

| Character | Run | How |
| --- | --- | --- |
| fox | 7236f20c-1858-42f0-a1fd-062e90d8f93f | from a prompt: a chibi fox with amber fur and headphones |
| girl | 81ec1002-1016-4437-9e34-9ca8ae65efc9 | from a prompt: a chibi girl with a dark bob, an amber hoodie and a headset |
| robot | 349c342c-90ea-4cd4-9fde-e4ded7a13f43 | from a prompt: a chibi robot with a dark visor face and amber eyes |
| tomato | bc2b2ec6-5dbf-48a6-8173-c18ea8fa1cf2 | an edit of a chibi sprite's sheet (run 090abec5-0edb-4c48-a6ca-7a9ac8840841) into a tomato |

Every prompt asked for the same character at the same size, position and framing in all four cells, so the cells serve as animation frames. Each sheet was cut into its cells, pixels under 40 of 255 opacity were cleared, all four cells were cropped to one box that holds all of them, padded square, scaled to 360 px, and reduced to 256 colours.

## Thinking frames

Each character also has four thinking frames, `NAME-think1.png` to `NAME-think4.png`: looking up to the left and to the right with a hand at the chin, eyes closed, and about to speak, played in turn while gear hears, sends or waits for the agent. They were generated on 2026-11-23 with the same model and profile, one run per character, each given the character's four existing frames as a 2 by 2 sheet (`--input`) and asked for a sheet of the same character in the same style, size, position and framing, with only the eyes, mouth and raised hand changed:

| Character | Run |
| --- | --- |
| fox | 77f99e6c-2398-44de-9fc1-2938d2607bd3 |
| girl | cbdced11-181c-4019-b37d-a8210725d686 |
| robot | eef634ff-cd78-4c5d-a324-4e3edda497ca |
| tomato | 99252fa7-efa1-45a1-ac71-75f7dad6409a |

Each sheet was cut into its cells and cleared under 40 of 255 opacity as before; since the new sheets are not at the old ones' scale, each cell was then scaled and placed where its opaque shape overlaps the character's resting frame most (95% for the robot, 97 to 98% for the others), at 360 px and 256 colours.

## Eight more, generated whole

Eight more characters were generated on 2026-12-02 as whole sheets of all eight frames (a 4 by 2 grid: rest, blink, speak, listen, then the four thinking frames), each model given the four characters' sheets as the style reference and asked to design ten new characters in that style, its own prompts recorded beside its sheets. Both models then scored all twenty blind (the sheets shuffled and renamed), and these eight were picked from the scores and for variety:

| Character | What it is | Made with | Run |
| --- | --- | --- | --- |
| mallow | a lop-eared blue bunny with a yellow scarf | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |
| shroomy | a mushroom with a spotted purple cap | Gemini 4 hydrogen (agy) | bf1c98b9-07c7-45b7-bc81-e72768245a6d |
| steep | a teal teapot | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |
| nori | a young man with swept black hair | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |
| sunday | a grandfather with a white beard and an ochre cardigan | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |
| tansy | a small pink dragon | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |
| zuri | a girl with space buns and star clips | Gemini 4 hydrogen (agy) | bf1c98b9-07c7-45b7-bc81-e72768245a6d |
| ruffle | a golden chanterelle | Codex, gpt-6.2-sol | c8f93e48-1db1-4696-ba9f-351707f8b420 |

Each sheet was cut into its eight cells and cleared under 40 of 255 opacity; all eight cells were cropped to one box that holds all of them, padded square (the character at the bottom), scaled to 360 px and reduced to 256 colours. In zuri's listening frame, a patch of the background left between the raised hand and the neck was cleared. The frames of each sheet overlap the resting frame's shape by 92 to 100%.
