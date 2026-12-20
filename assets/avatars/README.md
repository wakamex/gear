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

## Thirty-seven more, one for each agent

So that every agent in use has a character of its own, 70 more sheets were generated on 2026-12-02 by Codex (gpt-6.2-sol) in seven runs of ten, each given the first four characters' sheets and a brief that describes only their style and the eight-frame layout, the ideas being the model's. Both Codex and Gemini 4 hydrogen then scored all 70 blind, and of each idea that came more than once (five candles, five balls of yarn, four clouds) the best-scored sheet was kept; the five weakest or closest to another were left out, for 37. Each file is named for what it shows, as the models' names repeated. They were processed as the eight above, and every one's frames overlap the resting frame by at least 90%.

| Character | Name the model gave it | What it is | Run | Mean blind score |
| --- | --- | --- | --- | --- |
| hedgehog | Bramble | hedgehog | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 91.5 |
| cactus | Fenn | cactus | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 91.5 |
| cloud | Nimbus | cloud | 066b740e-326a-432d-b47b-8775ea0f189d | 91 |
| skunk | Sable | skunk | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 90.5 |
| octopus | Inky | octopus | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 90 |
| tortoise | Kettleback | tortoise | 066b740e-326a-432d-b47b-8775ea0f189d | 89.5 |
| horn | Fanfare | horn | 066b740e-326a-432d-b47b-8775ea0f189d | 87.5 |
| plant | Frond | potted plant | 90e4b236-5b35-49d2-b6e7-fcaca17a2b16 | 87.5 |
| snail | Mica | snail | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 86.5 |
| origami | Fold | origami | bc3945c0-7b01-43e5-8616-78f41c5a5864 | 86.5 |
| owl | Dusk | owl | bc3945c0-7b01-43e5-8616-78f41c5a5864 | 86 |
| waffle | Biscuit | waffle | 93cad074-8e44-470b-8ddf-42ff28bc1e24 | 86 |
| rock | Cairn | rock | bc3945c0-7b01-43e5-8616-78f41c5a5864 | 85.5 |
| grandma | Purl | grandmother | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 83.5 |
| clam | Nacre | clam | 066b740e-326a-432d-b47b-8775ea0f189d | 83.5 |
| kite | Kite | kite | cb454391-910f-4d67-900a-27cc2523740c | 83 |
| jellyfish | Glimmer | jellyfish | cb454391-910f-4d67-900a-27cc2523740c | 82.5 |
| envelope | Fold | envelope | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 82 |
| manta | Rill | manta ray | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 81 |
| lantern | Wick | lantern | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 80.5 |
| yarn | Purl | yarn | 93cad074-8e44-470b-8ddf-42ff28bc1e24 | 80 |
| crystal | Mica | crystal | 066b740e-326a-432d-b47b-8775ea0f189d | 79.5 |
| spool | Spindle | spool | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 79.5 |
| capybara | Saffron | capybara | cb454391-910f-4d67-900a-27cc2523740c | 79.5 |
| puff | Miso | puff | 90e4b236-5b35-49d2-b6e7-fcaca17a2b16 | 79 |
| volcano | Scoria | volcano | a4541e69-f2fa-47ab-b5d6-6de0c5012474 | 78.5 |
| pangolin | Tuck | pangolin | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 78 |
| anteater | Nori | anteater | 93cad074-8e44-470b-8ddf-42ff28bc1e24 | 77.5 |
| gingerbread | Gable | gingerbread | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 76 |
| penguin | Mainsail | penguin | cb454391-910f-4d67-900a-27cc2523740c | 75.5 |
| elephant | Marlo | elephant | 93cad074-8e44-470b-8ddf-42ff28bc1e24 | 74.5 |
| toucan | Pico | toucan | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 74 |
| dumpling | Crimp | dumpling | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 73.5 |
| domino | Domino | domino | 93cad074-8e44-470b-8ddf-42ff28bc1e24 | 73 |
| accordion | Brio | accordion | 65ddf003-5c1e-49d4-b732-61a7d4487d52 | 72.5 |
| bat | Saffron | bat | 066b740e-326a-432d-b47b-8775ea0f189d | 70.5 |
| block | Click | block | cb454391-910f-4d67-900a-27cc2523740c | 70.5 |

## Eight more, from Gemini 4 hydrogen and Codex side by side

On 2026-12-08 Gemini 4 hydrogen (through Antigravity, whose image tool then returned real transparency) and Codex (gpt-6.2-sol) were each given the same brief as the 37 above and the list of all 49 characters, and made ten sheets each at the same time. Both models scored the 20 blind, shuffled under neutral names. Hydrogen's ten averaged 86.4 from Codex and 78.4 from Gemini, Codex's 86.3 and 73.6; Hydrogen's matched the style and stayed readable at 48 px better, Codex's kept their frames steadier. The eight best that repeat neither each other nor the 49 were kept, processed as above; every one's frames overlap its resting frame by at least 90%.

| Character | Name the model gave it | What it is | Model | Run | Mean blind score |
| --- | --- | --- | --- | --- | --- |
| clock | Ticker the Alarm Clock | an alarm clock | Gemini 4 hydrogen | 5836ac50-daf3-4dec-bea3-a28a15474b17 | 94.0 |
| bee | Buzzy the Bumblebee | a bumblebee | Gemini 4 hydrogen | 5836ac50-daf3-4dec-bea3-a28a15474b17 | 91.0 |
| lemon | Zest | a lemon | Codex (gpt-6.2-sol) | 906002da-9d9b-4aa7-8128-065652d913b2 | 91.0 |
| koala | Kobi the Koala | a koala | Gemini 4 hydrogen | 5836ac50-daf3-4dec-bea3-a28a15474b17 | 89.0 |
| sunflower | Sunny the Sunflower | a sunflower | Gemini 4 hydrogen | 5836ac50-daf3-4dec-bea3-a28a15474b17 | 87.5 |
| lobster | Bobbin Jack | a lobster | Codex (gpt-6.2-sol) | 906002da-9d9b-4aa7-8128-065652d913b2 | 87.0 |
| lamb | Clover | a lamb | Codex (gpt-6.2-sol) | 906002da-9d9b-4aa7-8128-065652d913b2 | 85.5 |
| backpack | Tuck | a backpack | Codex (gpt-6.2-sol) | 906002da-9d9b-4aa7-8128-065652d913b2 | 84.0 |

## A pygmy hippo, from a photo

The pygmy hippo was generated on 2026-12-20 by Codex (gpt-6.2-sol) in one run, fe8f999b-d996-4775-9b43-e6f5146d76bd, given the tomato's sheet as the style reference and a news photo of the Toronto Zoo's pygmy hippo, and asked for the eight-frame sheet of a chibi pygmy hippo: dark grey-purple skin, small ears, and a wide-open pink mouth with stubby cream teeth. It was processed as the eight above; its frames overlap its resting frame by 95.9 to 99.8%.

## The people taken out

The five human characters (girl, nori, sunday, zuri and grandma) were taken out on 2026-12-08: beside the animals and objects, drawn faces this close to real read as uncanny. Their sheets and the runs that made them are in this file's history; the hub gives the conversations that had them other characters.
