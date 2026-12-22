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

## Requirements

- Skyrim SE/AE and matching SKSE64.
- Address Library for SKSE Plugins.
- SkyrimNet 1.4.2 (API v17+) and a configured AI provider.
- Magelight UI 1.5+.

## Limitations

This is an early release. Only one identifiable target is resolved per action. Quest aliases and other protections may prevent an NPC from dying. Killing quest-critical NPCs can break quests; make a save beforehand. The NPC dialogue and the classifier run independently, so dialogue may begin before or after a death. Narrative Kill does not simulate physical combat or animate narrated actions.
