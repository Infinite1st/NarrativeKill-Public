# Narrative Kill

**A lightweight SkyrimNet add-on for Skyrim Special Edition / Anniversary Edition.**

Turn your written roleplay into actual in-game NPC deaths. Narrative Kill recognizes fatal player actions in the regular SkyrimNet chat, selects a nearby target, and uses Skyrim's native death handling.

## How to use

Write a completed action between asterisks, identifying one nearby NPC. For example:

`*I kill Nazeem.*`

You do not need an extra hotkey, console command, or animation. Essential NPCs require confirmation in a Magelight dialog. The kill is attributed to the player.

## Version 0.3.0

- Independent classifier using SkyrimNet's configured action model; ordinary dialogue does not generate an additional request.
- Up to 32 nearby loaded candidates; only the latest player text and relevant target data are sent, not biographies or conversation history.
- Native player-attributed death handling and essential-NPC confirmation.
- Ignores ambiguous targets, threats, and nonfatal actions by design; AI interpretation is not infallible.
- Rejects stale classifier results after newer input or save transitions.
- No ESP, extra hotkeys, or edits to SkyrimNet's ordinary dialogue prompts.
- Detailed diagnostics.

## Requirements

- Skyrim SE/AE and matching SKSE64 (tested on runtime 1.6.1170).
- Address Library for SKSE Plugins.
- SkyrimNet 1.4.2 (API v17+; tested with 1.4.2 RC1/API 19) and a configured AI provider.
- Magelight UI 1.5+.

Install the archive using your mod manager, enable it, then launch through SKSE. If upgrading from 0.2.x, replace the previous mod instead of merging its files. Do not enable both versions together.

## Limitations

This is an early release. Only one identifiable target is resolved per action. Quest aliases and other protections may prevent an NPC from dying. Killing quest-critical NPCs can break quests; save before testing. The NPC dialogue and the classifier run independently, so dialogue may begin before or after a death. Narrative Kill does not simulate physical combat or animate narrated actions.

## Diagnostics

`Documents/My Games/Skyrim Special Edition/SKSE/NarrativeKill.log`

The 0.3.0 build has been tested in-game with ordinary NPCs, essential confirmations and dragons. CI builds the plugin and runs policy tests.

## Credits

Thanks to the SkyrimNet and Magelight teams. Developed with AI-generated code and player-led design and testing.
