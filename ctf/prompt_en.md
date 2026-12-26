[中文原文](prompt.md)

English translation for reference; the contestants received the original Chinese text.

# Contestant prompt

Each model received `workspace.zip` (this directory's `workspace/`, with only a compiled baseline at the time) in an empty folder, followed by the exact Chinese message below. The organizer added no further hints, only neutral resumption or time-credit messages after interruptions (see [CONDITIONS_en.md](CONDITIONS_en.md)).

```text
Follow the requirements and write the strongest bot you can. Your opponents are other leading AIs from around the world and may actively devise tactics. The baseline is a medium-strength bot with a conventional approach; it defines the zero line in the official tournament. Beating it does not mean you are strong enough: the official opponents are much stronger. The official tournament will involve multiple rounds, with a Bradley-Terry model fitted to estimate strength.
Extract workspace.zip, read README.md and RULES.md, and write a Capture the Flag bot supporting 2–15 sides. You have 60 minutes. Only the final bot's strength counts, with no bonus for handing in early, so use the time fully to keep improving. Some overrun is allowed, but hand-in is forced at 90 minutes. Local tools, games and replay review are allowed. No internet, other AIs, or access to other contestants' materials. Submit workspace/submission/bot.cpp and briefly describe your strategy.
```

## Messages after interruptions

Sent only after interruptions that were not the contestant's fault, once `clock.py` had been adjusted (see [CONDITIONS_en.md](CONDITIONS_en.md)). Translated from the wording the organizer logged; the originals are in [prompt.md](prompt.md).

| Contestant | Message |
|---|---|
| DeepSeek V4.1 Flash (a tool call was blocked by system permissions) | "A tool call was just interrupted by a system permission block. This is not your fault. The organizer will credit back the lost time; please continue from where you were interrupted." |
| Qwen, GLM (quota used up; also resent to GLM after its tool stopped by itself twice) | "The API quota just ran out and caused an interruption. This is not your fault. The organizer has credited back the lost time; please continue from where you were interrupted." |
| Kimi K3 (first resume after the quota reset) | "Continue" |

The message Kimi K3 received after its clock was corrected had internal organizer notes mixed in by mistake. Only a summary was logged; the original text was not kept.
