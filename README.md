# Borges, a pocket AI language tutor

A voice tutor you can talk to and interrupt. It saves the words you miss as flashcards and runs on a $50 board.
It was built with Claude Code and ElevenLabs.

The steps and every prompt are in the post:
[How to build a pocket AI language tutor](https://www.aiformortals.co/blog/pocket-ai-language-tutor)

```
git clone https://github.com/per-simmons/borges-pocket-tutor.git
```

Open the folder in Claude Code and ask it to set up the part you want.

| Folder | What it is |
|---|---|
| `firmware/` | Runs an ElevenLabs voice agent on the ESP32-S3-BOX-3, with the animated character on the screen |
| `flashcards/` | The flashcard and lesson notes pages, plus the three webhook tools the agent calls |
| `website/` | The page with the ElevenLabs widget embedded in it |
| `character/` | Borges, drawn in JavaScript. Open `index.html` to see every animation |
| `case/` | The printable holder (`.stl`) and the Blender file |

Before you deploy `website/` or `flashcards/`, replace the placeholders that start with `YOUR_` or `YOUR-` with your own
agent ID, addresses and database ID.

## Put it on the board

1. Install ESP-IDF 5.5.7 in `~/esp/esp-idf-v5.5.7` (or set `IDF_EXPORT` to your `export.sh`). Claude Code can do this for you.
2. Copy `.env.example` to `.env` and fill in your Wi-Fi and agent ID. The board only joins 2.4 GHz Wi-Fi.
3. Plug the board into your computer with a USB-C data cable, using the port on the screen half.
4. From `firmware/`, run `./go.sh --character --no-monitor`.

The board needs no ElevenLabs API key. Never put one on it.

On the screen: tap the middle to pause or resume, the left side for quieter, the right side for louder. After a
conversation ends, tap anywhere to start a new one, or press BOOT to restart it. Leave the mute button on top alone.

If the board isn't found, hold BOOT, tap RESET, let go of BOOT, and run the command again.

## Set up the flashcard page

It runs on Cloudflare Workers with a D1 database. From `flashcards/`:

1. `npx wrangler d1 create borges-flashcards`, then put the ID it prints in `wrangler.jsonc`.
2. `npx wrangler d1 execute borges-flashcards --remote --file schema.sql`
3. `npx wrangler deploy`
4. Set two long random secrets: `npx wrangler secret put PAGE_ID` and `npx wrangler secret put HOOK_ID`.

Your cards are at `/cards/PAGE_ID` and your notes at `/notes/PAGE_ID`. The webhook links for ElevenLabs are
`/hook/HOOK_ID/save_word` (POST), `/hook/HOOK_ID/save_lesson_notes` (POST) and `/hook/HOOK_ID/get_memory` (GET).
Anyone with a link can use it, so keep the HOOK_ID ones private.
