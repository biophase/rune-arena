# OGAN · Steam Playtest

**First milestone after Valve approval** — two friends on different home networks install OGAN through Steam, find each other in **Play**, finish a match and start a rematch without sharing addresses or configuring a router.

| Available now | Requires Steamworks access and the next integration |
| --- | --- |
| Offline matches, LAN, a room browser on one computer, private room codes, lobby rematches and bot fill | Real worldwide listings, friends, access checks, profile pictures and overlay invites |
| A host and seven network guests, automated latency tests, a playable two-window test, diagnostic reports | Real Steam identities, relay connections, testing on different ISPs and the Steam client update flow |
| Windows x64 and Linux x64 package builder, artwork and SteamPipe preview files | Assigned IDs, partner SDK, partner dashboard configuration, build submission and tester access |

**There is no live Internet service in this build.** The **Room preview** simulates discovery under your own OS account. Game traffic is real and stays on loopback. LAN is a separate, direct connection for trusted local networks. No account login, external server or port forwarding is needed for either local test.

## Try it today

Run from the repository root after [building](README.md#build). On Windows substitute `build\Release\rune_arena.exe` for `./build/rune_arena`. No SDK is needed.

1. For a solo match choose **Play → Local game → Manage Bots**. For two computers on the same network choose **Play → LAN games** on both. Match the build ID shown on **Play**.
2. To feel a simulated internet connection on a single computer, open a terminal and run
   ```sh
   python3 tools/playtest_pair.py --game ./build/rune_arena --profile wifi
   ```
   This starts two windowed copies with separate settings. In both, choose **Play → Room preview**. Use **Host room → Public → Create room** in the Host window. Select the listing and **Join** in Guest. The host is muted so the audio doesn't double up.
3. For a private test choose **Invite only**, then **Copy code**. On the other side use **Enter code → Paste**. A six-digit code is a temporary local lookup, with no identity check. **Friends** simulates a filter. Only the eventual Steam service can verify real friendships.
4. In **Manage Bots**, toggle **Fill to 8 at start** to play 4v4. Manual bot slots reserve seats, automatic bots occupy remaining places when the match starts. Choose **Start Match**. The host waits for everyone to load the map.
5. In the terminal enter `clean`, `home`, `wifi` or `rough` to switch conditions. `cut` drops traffic for 350 ms, `drop` for 15 seconds, `stats` prints counters and `quit` closes both copies. Try holding a sword mastery for 1.5 seconds, a dense spell fight in tall grass and a kill at the time limit. Change the profile before holding an attack because switching windows can release it.
6. Select **Lobby** on the result screen. The host can start another round while a guest still reads the statistics. If the host leaves, the room ends. Rejoin a fresh room after a disconnect. There is no host migration or mid-round rejoin.

Use **Settings → Debug → Show Network Debug Panel** for live timings. **Copy playtest report** copies a short local report. Include what happened, who hosted and whether both screens agreed. The game keeps recent logs on this computer and never sends them automatically. `./build/rune_arena --log-dir` prints their location on Linux. For the two-window tool see the printed session folder under `build/playtest-pairs/`. The in-game report and `logs/ogan-*.log` omit addresses, player names, room codes and chat. Raw `console.txt` output, settings and screenshots can contain personal details. Review them before sharing.

[Measurements, test commands and known limits](docs/NETWORK_TESTS.md) cover the scripted load tests and the optional open-source Valve socket prototype.

## Prepare a distributable build

Use a fresh output directory for each candidate. The normal CMake build folder includes development assets. **Only the two platform folders inside `content/` belong in depots.** The packaging script collects runtime files, adds licenses, checks the linked builds against this checkout and writes a SHA-256 manifest. The ID in the menu fingerprints code and game rules. The manifest covers every staged file.

```sh
# Local Linux release. Build on Windows with the Visual Studio command in README.
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
python3 tools/prepare_playtest.py --linux build/native --archives --output build/playtest/native
python3 tools/prepare_playtest.py --verify build/playtest/native
```

### Build both platforms on Ubuntu x64

For the Steam Linux build use `bash tools/build_steam_linux.sh`. It downloads and checks Valve's pinned public runtime SDK, then compiles and tests in a temporary offline container. It needs Linux x86-64, enabled unprivileged user namespaces, `bwrap`, **static** BusyBox, `curl`, `sha256sum`, space for a 1.12 GB download and several GiB of temporary memory. The cached SDK stays in `build/steam-linux-sdk/`. Select **Installation → Linux Runtime → Steam Linux Runtime 4.0** for this build in Steamworks. [Valve's Linux build guidance](https://github.com/ValveSoftware/steam-runtime)

```sh
bash tools/build_steam_linux.sh
bash tools/build_windows.sh

# Omit a platform argument for a single-platform local test.
python3 tools/prepare_playtest.py --no-build --linux build/steam-linux --windows build/windows \
  --archives --output build/playtest/candidate
python3 tools/prepare_playtest.py --verify build/playtest/candidate
```

The [Windows cross-build](tools/build_windows.sh) uses the POSIX MinGW-w64 compiler from the local APT repositories. On first use it downloads about 77 MiB on Ubuntu 24.04 and checks each package against the APT metadata. It caches the packages in `build/mingw-sdk/`. Both compilers run in temporary offline containers. No packages are installed system-wide. Use the `bash` commands above for rebuilds, including after a source edit.

`--no-build` is important for both container builds since their CMake paths are internal. Use a configured Release directory containing `CMakeCache.txt`, `ogan-build.txt`, the executable and its adjacent `ogan-linked.txt`. For Visual Studio these last two files live under `Release/`. `--archives` also creates a Linux tarball and Windows ZIP for local checking. Without assigned IDs, `scripts/` contains inert `.vdf.in` templates. The packager has no login or upload function.

### Regenerate the artwork

Run in a graphical session from the repository root.

```sh
cmake --build build --config Release --target playtest_art
./build/playtest_art build/steam-art
```

Review the outputs before using them. The generator combines the OGAN logo with the two AI-assisted illustrations in [docs/steam-art](docs/steam-art). The source illustrations remain outside the game packages.

| Output in `build/steam-art/` | Purpose |
| --- | --- |
| `library_capsule.png`, `library_header.png` | 600×900 and 920×430 |
| `library_hero.png`, `library_logo.png` | 3840×1240 backdrop and 1280×400 transparent logo |
| `app_icon.jpg`, `shortcut.png`, `ogan.ico` | 184×184 community icon, 512×512 shortcut and multi-size Windows icon |

Confirm the current upload slots against Valve's [library](https://partner.steamgames.com/doc/store/assets/libraryassets) and [community](https://partner.steamgames.com/doc/store/assets/community) specifications. The executable icon is also checked in at `cmake/ogan.ico`.

## After approval · first private Steam test

### 1. Set up the Playtest

- [ ] Create the main OGAN app. On **Associated Packages & DLC**, create **OGAN Playtest** as a child. Choose its public name carefully before releasing it. Keep public signups hidden. Record the **child** AppID, a Windows depot ID and a Linux depot ID in private build configuration. Give the developer test accounts access to the child app and depots. [Steam Playtest setup and access](https://partner.steamgames.com/doc/features/playtest)
- [ ] Configure two OS-specific 64-bit launch options from the install root — `OGAN.exe` on Windows and `OGAN` on Linux. Assign the corresponding depot and Linux runtime. Upload the reviewed art to the child app, check the required icons and complete the applicable content survey. Describe any AI-assisted player-facing art or sounds that ship, including any generated artwork used for the Playtest where requested. [Content Survey](https://partner.steamgames.com/doc/gettingstarted/contentsurvey)
- [ ] Download the [Steamworks SDK](https://partner.steamgames.com/doc/sdk) using your partner account. Keep the SDK and Steam credentials outside the checkout. The root supplied below is the folder containing `public/steam/steam_api.h` and `redistributable_bin/`.

### 2. Verify SDK initialization first

The optional build path links the platform library, copies the redistributable next to the executable, calls `SteamAPI_Init`, pumps callbacks during play and shuts down with the game. It still opens the local preview. **Turning this flag on alone does not add Internet play.** The actual partner build has to be tested with Valve's SDK, including whether the supplied Windows import library links with MinGW. The [native Visual Studio build](README.md#build) is also available for that step.

```sh
# Linux, inside the same public runtime used for the plain build
STEAMWORKS_SDK_ROOT=/absolute/path/to/sdk bash tools/build_steam_linux.sh
# Windows x64 cross-build using the same SDK, including its win64 redistributable
STEAMWORKS_SDK_ROOT=/absolute/path/to/sdk bash tools/build_windows.sh
# Alternatively, on Linux or a native Windows x64 development machine
cmake -S . -B build/partner -DCMAKE_BUILD_TYPE=Release \
  -DOGAN_WITH_STEAMWORKS=ON -DSTEAMWORKS_SDK_ROOT=/absolute/path/to/sdk
cmake --build build/partner --config Release --target rune_arena
```

- [ ] Launch through Steam with **`--steam-check`** or, for a developer launch, place a temporary `steam_appid.txt` containing only the child ID in the working directory. Start Steam, sign in with access, and run `./rune_arena --steam-check` from that directory. Verify the printed ID is the child ID and status is online. Exit 0 means initialized and online, 1 means unavailable or offline, 2 means the SDK was compiled out. The package excludes the developer file. [Steamworks API setup](https://partner.steamgames.com/doc/sdk/api)
- [ ] Check the same build with Steam offline. Keep a working Local game and LAN option. Check that clicking **Play** in Steam starts the correct app, opens the overlay, locates assets and writes settings outside the install directory.

### 3. Connect the two missing Steam services

The simulation stays on the hosting player's machine. Separate Steam room discovery from the socket that carries the game. The existing `NetworkManager` owns the match protocol, roster, snapshots and rematch sequence.

- [ ] Add an **Online** choice to [the browser](src/ui/ui_main_menu.cpp) when authenticated. Implement `IDiscoveryService` using [Steam matchmaking](https://partner.steamgames.com/doc/features/multiplayer/matchmaking). Extend [multiplayer.cpp](src/core/multiplayer.cpp) for asynchronous create, list, join and cancellation. Call `CreateLobby` with the requested visibility. Advertise map, mode, seats, protocol, build, joinability and the host's Steam identity. Query worldwide explicitly for public rooms. Merge friends playing the same app by lobby ID. Steam's default distance filter can hide distant games. [Matchmaking API](https://partner.steamgames.com/doc/api/ISteamMatchmaking)
- [ ] Fill the roster from Steam persona names and avatars. Support overlay invitations and joining both in-game and from a cold start via `GameLobbyJoinRequested_t` and `+connect_lobby`. Re-read the owner after joining. Use `NetworkEndpoint::Steam(lobbyID, ownerSteamID)`. Never put host IPs in lobby data or invite text. Retire preview codes for Online. [Friends and invitations](https://partner.steamgames.com/doc/api/ISteamFriends)
- [ ] Implement `INetworkTransport` using Steam's [ISteamNetworkingSockets](https://partner.steamgames.com/doc/api/ISteamNetworkingSockets). Use `InitRelayNetworkAccess`, `CreateListenSocketP2P` on the host and `ConnectP2P` on guests. Use the existing [loopback adapter](src/net/valve_transport.cpp) for message lifetimes and delivery classes. Use Steam's initialized service and callbacks in the partner build. Keep the standalone GNS library out of that binary. Preserve reliable control messages, replaceable updates, bounded packet sizes and the final acknowledgement. Validate relay routing and IP privacy with [Steam Datagram Relay](https://partner.steamgames.com/doc/features/multiplayer/steamdatagramrelay).
- [ ] On the host, verify the authenticated peer is a current lobby member, the lobby ID and build match, a seat is available, and no existing connection owns that identity. Bind seats to the verified peer. Keep movement, cooldowns, damage and victory authoritative. Recheck access after an invite. Reject stale callbacks if the user cancelled. Keep room admission closed while a match is running. On host exit end the room even if Steam chooses a new lobby owner.
- [ ] Test discovery, friends-only visibility and private invites with at least two entitled accounts on separate networks. Use a third unauthorized account for a negative test. Accept when both players reach the same countdown, see matching scores and rematch, and the guest gets a clear outcome if the host quits. Neither side should need to enter an address, forward a port or change a firewall setting. Verify this on clean Windows and Linux installs. Distribution through Steam alone cannot guarantee that no endpoint protection prompt will ever appear.

### 4. Stage and release to the invited group

With actual child and depot IDs in the three shell variables, generate the local scripts on the packaging machine. Use the same partner option for both operating systems.

```sh
python3 tools/prepare_playtest.py --no-build \
  --linux build/steam-linux-partner --windows build/windows-partner \
  --app-id "$PLAYTEST_APP_ID" --linux-depot "$LINUX_DEPOT" --windows-depot "$WINDOWS_DEPOT" \
  --output build/playtest/private-01
python3 tools/prepare_playtest.py --verify build/playtest/private-01
```

- [ ] Inspect `manifest.json`. Confirm `steamworks` is true and the two depots have the correct redistributables. Exclude developer AppID files, logs, personal maps, SDK source, keys and credentials. Review the licenses and rights for all runtime assets before distribution.
- [ ] Use the SDK's SteamCMD with your authorized build account. Run `run_app_build` on the absolute path to `scripts/app_preview.vdf`. Check the file mappings in `steampipe-output/`. The generated script sets `Preview 1` and contains no `SetLive`. This step only produces a local manifest. For an intentional upload, make a separate private copy in the same folder and remove the preview line from the copy. Upload it and choose a restricted test branch in Steamworks. Keep account details out of scripts. [SteamPipe build instructions](https://partner.steamgames.com/doc/sdk/uploading)
- [ ] Install the branch through Steam on clean machines. Verify settings survive an update, Steam starts the right OS build, the build numbers agree and a deliberately outdated guest gets an update message. Check the overlay, repeated invites, cancellation, full rooms, large maps, disconnects, 4v4, final scores and rematches. Test a genuine Windows PC. Wine is a useful additional check.
- [ ] Complete the child Playtest's simplified artwork and build reviews. Once ready, make the tested build available to testers on the intended branch, request **Standard Release** keys for the child and set its status to **Playable**. Give keys only to the initial testers. The parent store page can stay unpublished and signups hidden. A Steam room invitation requires game access. A key grants access to the Playtest, independently of any room invite. [Valve's rules for Playtest keys](https://partner.steamgames.com/doc/features/playtest)
- [ ] For later patches stage a fresh candidate, compare the manifest, test it on a restricted branch, then promote the tested build. Save the previous Steam build ID for rollback. The short OGAN build ID in a bug report identifies the code and rules, while Steam's build ID identifies the uploaded depot set. [Testing on Steam](https://partner.steamgames.com/doc/store/testing) and [Steam branches](https://partner.steamgames.com/doc/store/application/branches)

**First session success criteria** — a friend can install via Steam, find an open game, join a private one by invitation, finish two rounds without mismatched scores and get back to the browser after the host leaves. Collect both diagnostics reports for any failure. Expand to eight people only after that two-person test succeeds.
