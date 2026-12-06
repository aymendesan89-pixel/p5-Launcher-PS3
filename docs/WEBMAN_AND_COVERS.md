# Optional webMAN MOD and game covers

This feature branch adds a cover-art library and an optional webMAN MOD launch request.

- The launcher reads each game's `ICON0.PNG` and decodes common 8-bit PNG formats.
- Covers are loaded in pages of up to 16 into the RSXKit image atlas.
- Pressing X sends the selected game path to the local webMAN MOD `/play.ps3/<path>` command.
- A successful HTTP response means the request was accepted; the user must still start the mounted Disc icon from XMB.
- If webMAN MOD is unavailable, the launcher displays a multiMAN fallback message.
- This has not yet been tested on physical PS3 hardware. A successful CI build is not proof of runtime compatibility.

Supported game locations currently scanned by the launcher:
- `/dev_hdd0/GAMES/<folder>/PS3_GAME`
- `/dev_hdd0/game/<TITLEID>`
- `/dev_bdvd/PS3_GAME`
