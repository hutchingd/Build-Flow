# Feature Suggestions (Build Flow Edit)

## 1. Reconnect / Session Resume
- Auto-reconnect clients after short disconnects (network drop, app backgrounding, temporary WebRTC failure).
- Resume from last known sync state and apply only missed changes instead of requiring a full rejoin/resync.
- Add a clear UI state: `Reconnecting...`, `Resyncing...`, `Recovered`.

**Why:** Reduces session loss and frustration, especially on mobile/unstable connections.

## 2. Granular Permissions (Roles)
- Expand beyond Host / View-Only with roles like:
  - Viewer (no edits)
  - Builder (place/delete only)
  - Editor (move/transform/properties)
  - Trusted (full edit access)
- Per-player permission toggles in the player list.

**Why:** Better moderation for public rooms and less grief risk without blocking everyone.

## 3. Object Ownership & Edit History Panel
- Select an object to see:
  - Who created it
  - Who last modified it
  - Last edit timestamp
- Optional “jump to next object edited by player”.

**Why:** Makes collaboration/debugging easier and complements the existing revert/timeline system.

## 4. Live Transform Previews
- Show ghost/preview outlines while another player is actively moving, rotating, or scaling objects.
- Send lightweight “in-progress” preview updates, then commit final state on release.

**Why:** Makes co-editing feel smoother and reduces accidental conflicting edits.

## 5. Sync Health & Manual Resync
- Small status indicator for sync health (connected, lag, queued actions, last snapshot/sync time).
- Add a client action: `Request Resync from Host`.
- Add host action: `Force Resync Player`.

**Why:** Gives users recovery tools when desync happens without restarting the session.

## 6. Chat Quality-of-Life Improvements
- `@mention` highlighting for player names.
- Click a chat message/player name to jump camera to that player’s cursor.
- Local mute/hide chat option per player.
- Optional chat rate limit/spam protection.

**Why:** Improves coordination in larger sessions.

## 7. Safer Public Room Controls
- Room join approval mode (host accepts/denies joins).
- Temporary bans / cooldowns.
- Optional “allow edits only after approval”.

**Why:** Helps hosts run public rooms safely.

## 8. Session Persistence (Host-side)
- Optional autosave snapshots during a session (local or server-side for dedicated servers).
- “Restore last session snapshot” on crash/restart.

**Why:** Protects progress during crashes or host disconnects.

## Suggested Priority (Practical)
1. **Reconnect / Session Resume** (biggest usability win)
2. **Sync Health & Manual Resync** (fast reliability improvement)
3. **Granular Permissions** (moderation)
4. **Object Ownership & Edit History Panel** (uses existing tracking data)
