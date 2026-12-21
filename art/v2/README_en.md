[简体中文](README.md)

# Character art v2 (from episode 11)

The character illustrations and expression sheets used in the videos from episode 11 (*Boomerang Brawl*, 回旋镖大作战) on. Compared with the set one level up in [art/](../README_en.md) (used in episode 10), GPT's Astra and Sol and Doubao are unchanged, while ten characters got new outfits, props and overall designs; hair colour, hairstyle and each vendor's brand elements stay recognisable. Start with [全家福.jpg](全家福.jpg) (group picture) and the [expression overview](expressions/总览.jpg).

**Credit**: Character design reference: 小叶子XIYZ (Bilibili); art and production: 喵了个猫了个咪了个猫. Released under the [MIT license](../../LICENSE); when you use it, include these two credits and a link to this repository. Model and company names in character names belong to their owners and only say which model a character stands for; they do not imply that these companies endorse or take part in this project. The brand-logo hair ornaments are drawn after each vendor's logo.

## Contents

| Path | Contents |
|---|---|
| [portraits/](portraits/) | Full-size transparent PNG illustrations of 23 characters: the initial 10 (Opus, Fable, DeepSeek, Gemini, Kimi, GLM, Grok, Qwen, MiMo, Ernie), 4 added in Episode 13 (Haiku, Sonnet, Luna, Terra), 8 added for Episode 15 *Wulin Tournament* (MiniMax, Motif, Cohere, K2, Sarvam, Mistral, Helium, Opus56), and the new GPT-6.3 design (`GPT63.png`) |
| [portraits_small/](portraits_small/) | Small (younger) versions of nine: Claude, DeepSeek, Gemini, Kimi, GLM, Grok, Qwen, MiMo, Ernie. In episode 11, Gemini 4 Hydrogen uses `Gemini_小` |
| [expressions/<character>/](expressions/) | Expression sheets for 26 character sets: the initial 10 full-size characters and small Gemini (1024×1024; the initial 10 also include a 640×640 `头像.png` avatar), plus 15 subsequent 768×768 sets of 12 transparent single images each (`01_常态` neutral, `02_开心` happy, `03_得意` smug, `04_生气` angry, `05_伤心` sad, `06_震惊` shocked, `07_无语` speechless, `08_思考` thinking, `09_流口水` drooling, `10_头顶铁盆` basin on the head, `11_尴尬地笑` awkward laugh, `12_犯困` sleepy); [总览.jpg](expressions/总览.jpg), [Gemini_小_总览.jpg](expressions/Gemini_小_总览.jpg) |
| [prompts/portraits/](prompts/portraits/), [prompts/portraits_small/](prompts/portraits_small/) | The English prompts used for the final full-size and small versions, verbatim |
| [prompts/expressions/](prompts/expressions/) | The shared prompt for the expression master sheets (`表情母版说明.txt`; each character appends its own design paragraph), and small Gemini's per-image prompts and generation log |
| [大小版对照.jpg](大小版对照.jpg), [全家福.jpg](全家福.jpg) | Previews (full-size vs small; group picture) |

The classic GPT Astra (full-size) and Sol (small) portraits remain the episode-10 versions in [../portraits/](../portraits/) (`GPT_大_Astra.png`, `GPT_小_Sol.png`), while the redrawn v2-style expressions of classic Astra used in Episode 15 are included in `expressions/Astra/`.

## Subsequent additions and the new GPT-6.3 design

- **Episode 13 (*2v2 Soccer AI Training*) additions**: `Haiku`, `Sonnet`, `Luna` and `Terra` — portraits in [portraits/](portraits/) and 12 expressions each (768×768) in [expressions/](expressions/).
- **Episode 15 (*Wulin Tournament*) additions**:
  - `MiniMax`, `Motif`, `Cohere`, `K2`, `Sarvam`, `Helium` and `Opus56`: portraits in [portraits/](portraits/) and 12 expressions each (768×768) in [expressions/](expressions/), designed by the show following the same design system.
  - `Mistral`: portrait ([portraits/Mistral.png](portraits/Mistral.png)) keeps the Episode 7 (*District King*) original design by the show, paired with a newly drawn 12-expression v2 set in [expressions/Mistral/](expressions/Mistral/).
  - `Astra` ([expressions/Astra/](expressions/Astra/), 12× 768×768): v2-style expressions for the classic green-and-white dress Astra, used in the Episode 15 video for GPT-6.3.
  - `Doubao` ([expressions/Doubao/](expressions/Doubao/), 12× 768×768): derivative expression set created by the show (the official original portrait is not included). **Doubao (豆包): rights to the original character belong to its rights holder; this repository contains only the show's derivative expression set (豆包：原形象权利属于其权利人，本仓库仅含节目衍生差分).**
- **New GPT-6.3 design (Astra63)**: [portraits/GPT63.png](portraits/GPT63.png) (1024×1536 transparent PNG) and matching 12 expressions (768×768) in [expressions/GPT63/](expressions/GPT63/), designed by the show following 小叶子XIYZ's GPT design system.

## How it was made

- The images were generated with OpenAI's image model through Codex's built-in image generation (not via the API; no model name was returned). Several drafts were made, one picked, then the final. The prompts were written by the production team together with Gemini.
- Expression sheets: each character gets a 4×3, twelve-cell master sheet from `表情母版说明.txt`, cut into single images; for the initial ten full-size characters, the avatar is the face from "neutral". The master sheets are not in the repository.
- For the repository, the initial ten full-size sets and small Gemini were scaled from about 1254×1254 to fit within 1024×1024; the Episode 13, Episode 15 and GPT-6.3 expression sets are uniformly scaled to 768×768 transparent PNGs (without separate avatars). Portraits, small versions and avatars keep their original figure resolution (empty horizontal transparent margins were trimmed on a few wide portraits without scaling the character).
- Reference images used during generation (vendor logos, the previous illustrations, drafts) are not bundled: the logos belong to third parties and the drafts were superseded.
