<p align="center">
  <img src="https://github.com/hutchingd/Build-Flow/raw/refs/heads/main/assets/New%20Project%2015%20%5B00D1215%5D.png" alt="Build Flow" width="650" />
  <br />

Build Flow is a real-time collaborative level editor mod for Geometry Dash, designed for **RGD (Rick GDPS)**. This version is a modified build for the RGDPS community.

Host a session, invite your friends with a room code, and build levels together in real-time.

## [Join the RGD Discord Server!](https://discord.gg/rickgdps10)

## Features

- **Real-Time Collaborative Editing:** Host a session, share the room code, and build together.
- **Instant Synchronization:** Placement, deletion, rotation, scaling, and movement are updated across all connected clients.
- **Isolated Undo/Redo Stacks:** Action history is tracked per player, meaning your undo/redo actions won't overwrite other players' actions.
- **Player Cursors & Badges:** Track player movements live in the editor. Badges display next to player cursors showing the specific object they currently have selected.
- **Playtesting Icon Sync:** Watch players playtest in the editor.
- **Smart Object Locking:** Automatically locks selected objects to prevent multiple players from editing the same objects, ensuring no race conditions or crashes.
- **Session HUD & Player List:** Keep track of room details with a player list and status overlay showing the active session code. You can also see player cube icons next to their names.
- **In-Game Chat:** Press `/` to quickly send a message in the editor, or use the full chat menu. Messages appear directly above your cursor.
- **Voice Chat:** In-session voice chat with a mic toggle button in the editor toolbar (muted by default). A small left-side indicator shows who is speaking (cube, name, and audio visualizer) and fades out when silent.
- **View-Only Mode:** Lock players into view-only mode to prevent griefing, or set your room to default to view-only for public showcases.
- **Host Freeze Control:** Hosts can freeze/unfreeze players from the player controls. Frozen players see a freeze overlay and can't edit until unfrozen (with an Exit option).
- **Camera Jumping:** Click the view button next to a player's name in the player list to instantly jump to their camera position.
- **Dedicated Servers:** Host headless servers and allow players to connect directly via IP using the Servers menu.
- **Version Mismatch Warning:** Shows a warning popup before joining if your mod version is different from the host’s version.
- **Reconnect Popup:** If connection drops, Build Flow shows a reconnecting popup and automatically tries to reconnect (with timeout).
- **Connection Toasts & Sounds:** Connected/reconnecting/join/leave events show toasts and sound effects for clearer feedback.

## How to Use

### Installation

1. Make sure you have [Geode](https://geode-sdk.org/) installed.
2. Download the latest `.geode` file from the [Releases page](https://github.com/hutchingd/Build-Flow/releases).
3. Place the `.geode` file in your Geometry Dash `geode/mods/` folder.
4. Restart Geometry Dash.

### Using the Mod
1. Open any level in the editor.
2. Click the **Build Flow** button (in the pause menu if you're hosting, or on the "my levels" page if you're joining).
3. Host a room, type in a friend's room code to join them, use the room browser, or click the **Servers** button to join a dedicated server by IP.

## Building from source

You'll need the [Geode SDK and CLI](https://docs.geode-sdk.org/).

```sh
git clone https://github.com/hutchingd/Build-Flow.git
cd Build-Flow
geode build
```

To build for specific platforms (like Android, or Windows on Linux):
```sh
geode build --platform win
geode build --platform android64
```

## Credits

- [xXoanon](https://github.com/xXoanon) — original code author (original MultiplayerEdit / Build Flow base)
- DanzGames — credits/contributions
- ItzApril28 — credits/contributions
- Logo & header artwork by [ArthurSimin](https://github.com/ArthurSimin)
