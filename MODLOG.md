# MODLOG — RE Requiem online co-op (Steam)

Goal: online co-op for Resident Evil Requiem (RE9) over Steam (lobby + P2P), inspired by
"RE2 Co-op: HUNK" v1.4.8 (Nexus residentevil22019/2938, local couch co-op).

## Recon (2026-10-13)

- Game: Resident Evil Requiem, Steam app 3764200, buildid 23634047
  - Path: `E:\SteamLibrary\steamapps\common\RESIDENT EVIL requiem BIOHAZARD requiem`
  - Exe: `re9.exe` (x64, 587 MB, updated 2026-07-01, patch_005)
  - Engine: Capcom RE Engine. Anti-cheat: none found by `um scan`. Owner SteamID in manifest.
- REFramework already installed: `dinput8.dll`, commit 1904b553 (v1.5.9.1 +427, built 2026-03-05).
  - Built BEFORE the 2026-07-01 game patch -> may need the current nightly. Last game run: 2026-03-05.
  - Log file is `re2_framework_log.txt` (sic), config `re2_fw_config.txt`.
  - `Enums_Internal.hpp` (enum dump) is in the game folder: namespaces `app::PlayerDefine`,
    `app::character`, `app::Inventory`, `app::CameraDefine`, enemies `app::cp_*` / `app::Cp_*Define`.
  - autorun already holds REFramework's stock VR scripts (re2_*, re4_*, re8_vr.lua).
- `steam_api64.dll` (game's own) flat API exports, used by our plugin:
  - `SteamAPI_SteamMatchmaking_v009`, `SteamAPI_SteamFriends_v017`, `SteamAPI_SteamUser_v021`,
    `SteamAPI_SteamUtils_v010`, `SteamAPI_SteamNetworkingMessages_SteamAPI_v002`,
    `SteamAPI_SteamNetworkingUtils_SteamAPI_v004`, plus `SteamAPI_ISteam*_*` methods.

## Reference mod: RE2 Co-op HUNK 1.4.8 (studied, NOT copied — no reuse permission)

- Files: `reframework/autorun/re2coop_main.lua` (23k lines, 1.25 MB), `plugins/re2coop_pads.dll`
  (extra pads), a font. Extracted to scratchpad only.
- Technique: spawns P2 from a player prefab (`ObjectRoot/Prefab/Character/Player/pl4000.pfb`) with
  `via.Prefab` + instantiate; tags player/weapon component update methods by owner and answers
  P2's input queries from pad 2 (static InputSystem reads the "active" pad).
- RE2 types: `app.ropeway.PlayerManager`, `app.ropeway.InputSystem`, `app.ropeway.EnemyManager`,
  `app.ropeway.gamemastering.MainFlowManager`, `via.SceneManager`.

## Route (chosen)

REFramework Lua (game logic: puppet, sync) + native REFramework plugin `re9coop_net.dll`
(Steam lobby + ISteamNetworkingMessages via the game's own steam_api64.dll flat API, exposed to
Lua). No callbacks registered with Steam: call results are polled with
`ISteamUtils::GetAPICallResult`; sessions are accepted implicitly by sending first.
Reason: REFramework is the community loader for RE Engine; Lua can't open sockets, a plugin can.

## Engine facts found live (2026-10-13, REFramework nightly 01432 d052e8fd, TDB 83)

- REFramework monolithic build (one `dinput8.dll` for all RE Engine games) works on the 2026-07-01 game
  patch. Lua API has no `sdk.get_tdb()` / `get_managed_singletons()`: the plugin exposes
  `re9coop_net.dev_dump_types()` / `dev_singletons()` (178,177 types dumped to `_deps/re9_types.txt`).
- Singletons: `app.CharacterManager` (players/enemies/NPC contexts), `app.MainGameFlowManager`,
  `app.CameraSystem`, `app.InventoryManager`, `app.PrefabInstantiateManager`, `app.LevelFlowManager`...
- Player: `CharacterManager:get_PlayerContextFast()` -> `app.PlayerContext` (parent `app.CharacterContext`):
  `get_GameObject()`, `get_Position()`, `get_Rotation()`, `get_KindID()` (ToString "cp_A100"),
  `get_IsFPSCharacter()`, `get_Common()` (IsRun/IsCrouch/IsShooting/EquipWeaponID...).
  Grace = `cp_A100`, model `ch0200`; Leon = `cp_A000` (model presumably `ch0100`); `cp_A200` exists too.
- Characters are NOT runtime prefabs: they live in per-chapter pool scenes
  (`MainGame/<Chap>/<Chap>_CharacterPool`, file `gameassets/character/scene/<chap>/<chap>_characterpool.scn`).
  `MainGame` holds a folder per chapter (Chap1_00 ... Chap5_05, FF_01/02); only the current one is active.
- Look = "montage" parts: child GameObjects `01 02 09 10 14 21 40 50` with meshes
  `Character/ch/ch02/0200/<slot>/00/ch0200_<slot>_00.mesh` + `.mdf2`; part prefabs
  `character/ch/ch02/0200/<slot>/ch0200_<slot>_000.pfb` (each has JointConstraints + ChildSecondary).
- Skeleton: root has `via.motion.DummySkeleton` with `Character/ch/ch02/ch02.refskel` -> 68 joints
  (`root, C_Prop_Root_A, Hip, R_Leg_Upper ...`). Part meshes carry extra helper joints that their
  JointConstraints derive from the parent's 68.
- **via.Prefab in RE9 is not a ResourceHolder** (parent System.Object), so REFramework's
  `create_holder('via.Prefab')` returns nil. Working recipe: `sdk.create_instance('via.Prefab', true)`,
  write `+0x10` = `sdk.create_resource('via.PrefabResource', path)` address, `+0x18` = managed string of
  the path, `+0x20` = 1; then `set_Standby(true)`, wait `get_Ready()`, `instantiate(via.vec3)`.
  `get_Exist()` = file is in the pak (path case doesn't matter); bogus paths give false.
- Puppet recipe (verified on screen): `via.GameObject.create(name)` + `createComponent(DummySkeleton)`
  with `create_resource('via.motion.SkeletonResource', refskel):create_holder('via.motion.SkeletonResourceHolder')`
  -> 68 joints; instantiate the 8 part prefabs and `setParent(via.Transform, System.Boolean)` them under
  it; writing the root's joint local rotations poses the whole body (0.3 ms for 68 joints in Lua).
  GOTCHA: `obj:call('nonexistent signature', ...)` silently returns nil; `set_Parent(Transform, Bool)`
  does not exist (use `setParent` or `set_Parent(Transform)`).
- Time: `via.Application.get_UpTimeSecond` via `sdk.call_native_func`.
- Pak: KPKA v4.2, feature flags 0x28 (encrypted TOC). Not unpacked; path list from
  Ekey/REE.PAK.Tool `Projects/RE9_STM_Release.list` (incomplete: no player .pfb inside).

## Crash log

- 2026-10-13 20:37:26 — c0000005 in a worker thread (stack near `HashSet<via.motion.JointConstraints>`),
  3.4 s after REFramework "Reset scripts". The dev bridge state held hand-built `via.Prefab`s that had
  been put on standby (`set_Standby(true)`); resetting the Lua state released them. Working theory: the
  loader keeps raw pointers to standby prefabs -> use after free. Fix: prefabs that go on standby are
  cached per path and held with `add_ref_permanent` (never freed); prefabs only used for `get_Exist()`
  stay collectable (240 of those were freed earlier without trouble). Don't use "Reset scripts" while
  testing; restart the game instead. After a crash the game recompiles shaders (~2-3 min).

- 2026-10-13 20:52:46 — APPCRASH c0000005 at re9.exe+0xcde323 (no REFramework dump), ~2 s after
  calling the local weapon's `app.EPVExpertMuzzleFlashCustom:play(puppetWeaponGO, nil)`; the puppet weapon
  is a bare GameObject (Transform + Mesh). Never hand game effect components a foreign GameObject.

- 2026-10-13 21:01:54 — c0000005 in `app.ShellManager.setupShell` ~1 s after calling
  `ShellGenerater.requestShellInstance(vec3, Quaternion, info)` with `getShellRequestInfo()`'s default
  object (Owner/GenerateOwner set by us, MultiStatus nil). Don't fake bullets.
- 2026-10-13 ~20:57 — not a crash, a game over: zombie spawned with drivers "disabled" through
  `set_Enabled` (doesn't exist on drivers: they're `app.CharacterDriver`, switch is `set_IsEnable`)
  grabbed and killed Grace. Game over -> Continue restores the last save (ammo etc.).

## Enemy recon (Chap3_02)

- `CharacterManager:get_EnemyContextList()` -> 40 `app.EnemyContext` per chapter, spawned or not.
  ID = `app.ContextID` wrapping a `System.Guid` from the scene data (same on both PCs).
  `get_KindID()` (cp_B000 zombie, cp_B001..7, cp_C100...), `get_IsSpawn()`, `get_IsDead()`,
  `get_HitPoint()` (`get_CurrentHitPoint`, `addDamageHitPoint(int, bool, bool)`), `get_GameObject()`.
- Spawn control (scene component, e.g. `app.Cp_B000SpawnParam` : `app.CharacterSpawnParamBase`) from
  `CharacterManager:getSpawnDataRef(id):get_SpawnControl()`: `requestSpawn()`, `requestSuspend()`,
  `requestKill()`, `requestResume()`, `getSpawnInstance()` -> GameObject. Verified spawn + kill.
- AI off: `ctx:get_CharacterUpdaterBase():get_ThinkDriver():set_IsEnable(false)` (+ LockOnTargetDriver).
  Zombie then stands still (0 drift over 4 s). Keep AttackDamageDriver on (it also takes damage).
  A freshly spawned enemy stays `DrawSelf=false` if AI is off from frame 1: set it true.
- `GameObject:set_UpdateSelf(false)` freezes an enemy completely; writing joint local rotations then
  poses it (zombie mirrored Grace: 64 of its 78 joints share player joint names). But a frozen enemy
  takes NO hits (no damage calls at all).
- `CharacterManager:requestWarp(id, Nullable<vec3>, Nullable<Quaternion>)` with plain vec3/quat from
  Lua -> enemy flung to ~1e27. Set the Transform position directly instead.
- Damage pipeline: `app.HitController.requestDamage(attackerHC, u32 hash, DamageUserData, string, vec3,
  WeaponID[, HC])`, `callbackDamageCalc(DamageInfo)`, `app.HitPoint.addDamageHitPoint(int, bool, bool)`.
- **Verified client-puppet recipe (21:08-21:12):**
  1. `spawnControl:requestSpawn()`; wait until `getSpawnInstance()` exists AND `get_HasCompletedSpawn()`
     AND `go:get_UpdateSelf()` (3-4 frames). Turning AI off earlier blocks spawn completion (the enemy
     stays asleep at its spawn point, and the spawn later overwrites our position/draw).
  2. AI off: updater `get_ThinkDriver()` + `get_LockOnTargetDriver()` `:set_IsEnable(false)`. Keep
     AttackDamageDriver ON. `app.CharacterOutOfAreaDriver` (component) `set_IsEnable(false)` and force
     `set_UpdateSelf(true)` / `set_DrawSelf(true)` every frame, or a far enemy falls asleep again.
  3. Move with `CharacterManager:requestWarp(id, Nullable<vec3>, Nullable<Quaternion>)` built by hand:
     `ValueType.new(System.Nullable`1<via.vec3>)`, byte 0 = 1, value floats at +16 (quat x,y,z,w at
     +16..+28). Plain Transform:set_Position is undone by the CharacterController; PostureData is
     rewritten from the transform; CharacterController:warp() didn't help on a corpse.
  4. Pose: write joint local rotations in `re.on_application_entry("LateUpdateBehavior")` (after the
     enemy's own Motion) — sticks while its idle animation runs.
  5. Client hits register on such an enemy: one revolver round -> `HitPoint:addDamageHitPoint(1579, false,
     true)` + `addDamageReactionHP(900)` on that enemy's HitPoint (address matches ctx:get_HitPoint()),
     HP 580 -> 0, dead. No requestDamage/callbackDamageCalc in that path. So: pre-hook these two on
     puppet HitPoints, forward to host, SKIP_ORIGINAL.
- Testing ammo: this save has 1 revolver round (arm0400 is the revolver). Pause menu "Перезапустить" ->
  Up -> Enter restores it (~20 s).

## Shot recon (pistol arm0400, Grace, Chap3_02)

- One shot = `EPVExpertMuzzleFlashCustom.play(GO, Nullable<int>)` once on `arm0400`, plus
  `soundlib.SoundContainer.trigger(u32 id, GO a, GO b, u32, bool, u32, CallbackType, 4x Action)` calls:
  shot-only ids on arm0400 2306885167, 3161648387, 4147811264, 502346124, 727472596; aim raise/lower
  1618725184 / 1659952173 (also seen without firing); empty-gun click 1829826749 (a=arm0400 b=cp_A100);
  bullet `PoolingObject_PlayerStraightShell_0` 1292272569. Shells: `app.ShellGenerater.requestShellInstance`.
- WinDrive: `mdown 960 540 right` (aim) + `click 960 540` (fire) + `mup right`.

## Automation notes (1920x1080 borderless)

- Title: Enter -> "Основной сюжет" -> Enter = "Продолжить" (loads last save, ~20 s).
- REFramework menu: Insert. ScriptRunner header (150, 492); "Reset scripts" (178, 518) — avoid.
- Dev bridge: `python tools/bridge.py "<lua>"` (runs on UpdateBehavior, globals in `dev`).

## v0.1.0 status (2026-10-13 20:50) — verified on one PC

- Steam: real friends-only lobby created under app 3764200; loopback send/recv OK. Two-PC P2P NOT
  verified yet (user has one PC).
- Self test ("echo" via the plugin's loopback, 150 ms delay): puppet built from the local costume
  (8 parts + ch02.refskel), follows walking/strafing with leg animation, gun mesh on R_Wep, name tag
  above `Head_0`. Screenshots: scratchpad e5/e6/e7.
- Package: `dist/RE9_Coop_Online_v0.1.0.zip` (autorun lua + plugin dll + README). `um publish check`
  "game file copied verbatim" failures are false positives: our own installed mod files.
- Shaders recompile on every launch until the game exits cleanly once (shader.cache2 still from March):
  kill = no save. Quit from the game menu.


## v0.3.0 status (2026-10-13 21:30) — verified on one PC with the built-in test mode

- v0.2 shots: muzzle hook (`EPVExpertMuzzleFlashCustom.play` on our gun) -> MSG_SHOT -> puppet point
  light on R_Wep for 60 ms (light object created on the echo after a real shot). Gun sounds: hook
  `SoundContainer.trigger(u32, GO a, ...)` where a == our gun -> MSG_SOUND(id) -> partner side plays
  `SoundContainer.trigger(u32, vec3, GO, u32, CallbackType, 4x Action)` on its own gun's container at
  the puppet's R_Wep. Audio capture proved the positional call plays (-54 dB -> -14 dB, 1.5 s tail).
- v0.3 shared enemies, test mode (`dev/test_enemy_echo.lua`: enemy A's stream goes through the
  loopback and drives enemy B as the guest copy): B copied A walking at Grace with arms out; with A
  calm, a revolver shot at B was caught (B HP stayed 580), sent as 2 damage messages, applied to A
  (580 -> 0, dead), and B then collapsed copying A's death. Screens: scratchpad t1, t7-t10.
- Gotchas found during the test:
  - A wave spawner (`cp_B000SpawnParam_隔離病棟最後WAVE_B00`) calls `requestSuspend()` ->
    `executeSuspend()` -> `invalidateSpawn()` on its enemy about every 10 s on the guest. The mod
    now refuses `CharacterSpawnParamBase.requestSuspend()` / `(ContextID)` for puppets the host still
    reports (its own calls pass via `foes.self_call`).
  - A put-away enemy comes back with `requestResume()`, not `requestSpawn()` (which is a no-op once
    HasCompletedSpawn is true). The mod alternates the two.
  - Warping an enemy into wall geometry makes it sink through the floor (CharacterController pushes it
    out downwards). Real host positions are valid, so only the test offset was affected.
- Two-PC test still to do (user has one PC).


## v0.4 WIP status (2026-10-13 21:45)

- Enemy ownership model (nearer player runs the enemy, lobby owner arbitrates, presence reports,
  handover keeps HP) implemented; test-mode regression passed (hit on copy B killed original A).
  Owner rule: 11/11 offline cases (`tools/luacheck/luacheck.exe --run tools/test_owner_decision.lua`).
  Two-PC behaviour (arbitrate/presence/handover) untested.
- **Lights created with `createComponent(via.render.SpotLight/PointLight)` don't work**: their float
  setters (Intensity/Cone/Spread/Radius) read back 0.0, while the same plain `call('set_Cone', 31.0)`
  works on the game's own flashlight light. So the v0.2 muzzle-flash light and the v0.4 partner
  flashlight are invisible. `sdk.float_to_ptr` is WRONG here (wrote 0.0). Next: instantiate the
  game's pool prefab `appsystem/character/characterprefab/playercommon/prefab/playerflashlightpoolobject.pfb`
  (has a configured SpotLight + PointLight) for puppets instead.
- Grace's flashlight can't be switched on in Chap3_02 (`FlashLightBlackboardUnit.Core:
  set_SwitchLightRequestImmediately(Nullable<bool>)` ignored, `_IsLighting` reset each frame).


## v0.4.0 status (2026-10-14 01:20) — verified on one PC

- Lights fixed: runtime `createComponent` lights ignore intensity/cone; puppets now instantiate the
  game's `AppSystem/Character/CharacterPrefab/PlayerCommon/Prefab/PlayerFlashLightPoolObject.pfb`
  (root SpotLight 10000/30 deg, children PointLight 100, LightShaft, LensFlare). Plain setters work on
  it. Muzzle flash = its PointLight, warm (1, .72, .38), 2000, r 5 m, 60 ms (screens l4). Flashlight =
  its SpotLight placed from the pose's light block (screen l5: beam on the pillar ahead of the echo).
  NB `sdk.float_to_ptr(x)` as a float argument writes 0.0 — pass plain Lua numbers.
- Teleport to partner: `requestWarp(player ctx id, Nullable pos, Nullable rot)` 1 m behind; landed
  within 1 cm.
- Doors: 57 `app.GmDoorV3` per chapter, id = `GimmickCore:get_ContextID()`. A push is one
  `addForce(RequestInfo{ActionType, Force, ForceDir})` (class, not value type). Replay with
  `sdk.create_instance("app.GmDoorV3.RequestInfo")` opened Gm01_102 remotely. Hook -> MSG_DOOR ->
  loopback -> addForce again: sent 1 / applied 1, no echo resend.
  `IGimmickDoor.requestInteractOpen(...)` did nothing on a far door.
- Pickups: 181 `app.ItemCore` (with InteractActionItemPickupHolder); id = `ItemCore:get_ContextID()`.
  Real pickup (ink ribbon, F) = `pickup` -> `onPickup` -> `notifyPickupped(true)`. Removing:
  `ItemCore._Context:set_IsSpawn(false)` -> item hidden by the game (Draw false).
- Chapter jump candidates (not used): `MainGameFlowManager:setOverrideNextJumpScene(string)` +
  `requestContinueToTransitionGame()`.
- FPS camera keeps its own yaw after a player warp: WinDrive `rel` turns of >600 px per event are
  unreliable; step in <=600 px chunks (45.5 px per degree at default sensitivity).


## v0.5.0 status (2026-10-14 08:00)

- Gimmicks: `GimmickManager._GimmickContextCache` (684 contexts in Chap3_02, 558 with GmBaseData;
  full scan 8 ms -> 60 per frame). `GimmickContext:store()` returns COPIES; `restore(SaveData)` returns
  true and replaces the live StructureData objects. But a running gimmick rewrites its data from its
  runtime state within a frame (door Gm01_144: `_IsLock` back to true; its lock is the key gimmick
  Gm02_013 next to it). Tried and failed to change a running lock: restore, live set_field + onDirty,
  `GimmickCore.setup()`, `GmDoorV3.assignDataContainer`, `requestInfo(0,0,Normal)`,
  `StructureDataContainer.insertStructureData` (made `_IsDone` stick, not the lock),
  `GimmickManager.requestGimmickForceEnd`. So gimmick data sync only helps gimmicks that aren't
  loaded; the mod ignores its own rewrite for 3 s after applying (no ping-pong).
  `via.Serializer.serializeJsonInternal(obj, nil, nil)` returned "null"; no deserializer in the TDB.
- Story: `LevelFlowManager._ProgressiveNumberList` Dictionary<uint,int> (637 flows; read via
  `_entries[i].key/value/hashCode`, `_count`). Hooked `setProgressiveNumber(UInt32, Int32)`; replay with
  `requestChangeProgressiveNumber`. Not exercised end to end (needs two players).
- Chapter jump verified: `MainGameFlowManager:setOverrideNextJumpScene("Chap3_03")` +
  `LevelFlowManager:requestGameJump()` loaded the next part (player folder Chap3_0304, its cutscene
  started). No save was written (killed the game during the cutscene). Saves backed up first.
- Cutscene flag: `app.TimelineEventMediator:get_IsPlayingCutScene()` true during that cutscene.
- Public lobby (`host(2, 2)`, plugin 0.2.0) created; `sdk.copy_to_clipboard(id)` puts the lobby ID on
  the clipboard (checked with Get-Clipboard).
- Lua main chunk hit the 200-locals limit: the doors/pickups, gimmick and story sections are now
  `do ... end` blocks exporting only what other code uses.

## v0.6.0 status (2026-10-14 21:20)

- Dead enemies: when the runner's copy reports F_DEAD, the other game releases its puppet (AI back)
  and deals lethal damage through `HitPoint.addDamageHitPoint` (bypassing the forward hook). One-PC
  echo test: zombie B (copy of A) -> `get_IsDead` true, HP 0, death animation; both bodies on the floor.
- Item box: inventories per `InventoryManager._Inventories` key (`_User:ToString()` + `_BoardType`):
  None/2 (ShareItemBox), User00/1, User01/1 (ItemBox, 1x100 list, every panel 1x1). Read with
  `getPanelStates()` (ItemID `_Name`, stock, position, rotation, loaded ammo via
  `ContainItemState._AmountData._ItemID/_Stock`). Changes as ops, applied with
  `addPanel(ItemID, Int32, via.Int2, RotateType, ItemStockChangedEventType)`, `reloadDirect`,
  `removePanel(PanelKey, EventType)`. `ItemStockChangedEventType` is an enum class: static objects
  Default, Discard, Reloaded, Unloaded, Switched, Moved, Craft, Backup, Missable, Append, CarryOver.
  `addPanelImpl(PanelItemSaveData)` and `restoreFrom` throw.
- CRASHES (c0000005 in runtime code ~re9.exe+0x555xxxx-0x558xxxx; stack via tools/dump_stack.py +
  method address map: `LockOnTargetDriver.onUpdateScanPhase` -> `CharacterRoleActionDriver
  .get_IsRoleMode` -> `BitArrayApp.isTrue` on a worker thread): changing any inventory (add or remove,
  any event type, mergeOrAdd/consumeStock too, even Grace's own box) from REFramework callbacks
  (pre UpdateBehavior, post LateUpdateBehavior, post BeginRendering) crashed within seconds in ~1 of 3
  ops. The same ops run inside a hook of `app.GuiAutoSaveFlowController.update()` (GUI update, every
  frame): 26 ops in a row incl. reloadDirect and removing loaded guns, no crash. Rule: change
  inventories only from inside the game's GUI update.
- Full box flow (simulated partner): partner's loaded gun + ammo put in; our own removal sent (no
  echo); partner's removal applied; join merge adds the owner's items, sends back ours; stable.
- Saves: `app.SaveServiceManager` slots via `_SaveSlotInfoDict` (key `_SlotId`, value
  `_SerialNumber`): -1 system (data00-1), 0, 1, 10, 11. `_CurrentSaveSerialNumber` moves on every save
  (system ones too). The game's autosave: `GuiManager.<AutoSaveFlow>` (`GuiAutoSaveFlowController`),
  `requestAutoSave(GuiAutoSaveFlowRequestArgs)`; default args = Auto (2) / EmptyOrOldest (2049).
  Phases: Idle 0, Update 1, RequestGameSave 2, GameSaveWait 3, ... The guest's save reached
  `requestSave(Auto, 2049)` (blocked by the dev save guard: dev bridge skips game-slot saves while
  re9coop_bridge/block_saves.flag holds "1"). Boot writes a System save (`requestSaveCore(System, 0)`).
- Follow: with a fake host in Chap3_03, the countdown showed, then the jump loaded Chap3_0304. Chapters
  now compare by "Chap<N>_<NN>" so a folder name (Chap3_0304) and its chapter (Chap3_03) match.
- Live locks: `GmLockV2._GmLockData` is the same object as the context's StructureData (so writing it
  directly reaches the running gimmick; `restore` swaps in copies). Setting `_UnlockCount` to max makes
  `get_IsUnlock()` true, but `_IsCurrLock` stays true (updateLockSync re-derives it); the running state
  only flips through the key-use scene (`GmUseKeyItemV3`). Not shipped.
- Occasionally `scene:findComponents(Type)` hands back a non-array; lookups are pcall'd now.

## v0.6.1 status (2026-10-14 21:50) — live locks and gimmicks

- `GmLockV2` unlocks on interact triggers named in `_UnlockParams[i]._TriggerName` (bound through
  `IInteractTriggerInitializer.initializeInteractTrigger`). Triggers live in holder components on the
  same GameObject (`InteractTrigger*Holder._Triggers`: KeyInput "Interact", KeyItemInventory
  "UseKeyItem_Success/Failed/None", "Inventory_Open/Close", GimmickEvent "TurnOff", "SuccessEnd",
  GmStructureData "MotionEnd", "Unlock"...). 2064 triggers in Chap3_02.
  Gm02_028: unlock on "UseKeyItem_Success"; Gm02_021 (security lock of gate Gm01_148): "TurnOff" (sent
  by the key scene's end); Gm02_042: "MotionEnd".
- Calling `InteractTrigger.onProcessEvent(go)` on that trigger (go = the gimmick's GameObject) opens
  the lock the game's way: `_GmLockData._UnlockCount` 1/1, `_IsDone`, target `_IsLock` false, no
  player scene. Gate Gm01_148 then opened with F (door `IsDoorOpen` true).
- `GimmickContext.restore()` replaces the SDC's StructureData objects, but running components keep
  references to the old ones (`GmLockV2._GmLockData` / `GmSwitchV2._GmSwitchData` == SDC object before
  any restore). Writing fields straight into `StructureDataContainer._Structures[i]` reaches the running
  gimmick: switch Gm19_009 `_GmSwitchData._Index` 0 -> 2, its `_CurrIndex` followed once the player was
  near (gimmicks far away don't update).
- Right after a load, gimmick components' `_Context` is nil for a few seconds: indexes built then miss
  them; the replay retries for 10 s and forces an index rebuild (at most every 2 s).
- Echo: a replay's own trigger chain isn't sent back (5 s per context), each trigger is sent once per
  10 s, and an already open lock isn't opened again.

## v0.7.0 (2026-10-15) — downed / revive, grabs, personal pickups, chapter sweep

- HitPoint: `get_NoDeath()` is an `app.ReferenceCountBoolRequestHolder` (`request(String label, Boolean)`,
  `clear(String)`, `getResult()`): with a request on, 5000 damage left Grace at 1 HP, alive. Also
  `set_Invincible`, `setNoDieCharacter`, `recovery(Int32, RecoveryFactor)` (nil factor works).
- Player restrictions: `upd:get_RestrictBlackboardCore()._Unit (<Unit>k__BackingField)
  :requestRestrictionAction(RestrictionType)`; consumed every frame (`_RequestRestriction` back to 0),
  so request each pre-UpdateBehavior. RestrictionType: Walk 1 Run 2 Move 4 Terrain 8 Hold 16 DispHUD 32
  InventoryOpen 64 Crouch 128 EquipmentWeapon 256 QuickTurn 512 CameraControl 1024 SwitchControl 2048
  SwitchLight 4096 MeleeWepAttack 8192 Stumble 16384 Cover 32768. With 58335 W didn't move Grace.
- Player status: `pc:get_Common()` (PlayerContextUnit_Common): IsCrouch, IsMeleeAttack, IsDamageAction...
  Crouch key on PC: left Ctrl (VK 0xA2).
- Grabs: `app.GrappleFsmController` (pooled component). `requestGrapple(GameObject[], UInt32)` /
  `startGrapple(GameObject[])` with participants [cp_B000_06, cp_A100]; `get_IsPlaying()`;
  `forceEndGrapple(false)` (from the GUI update) freed Grace at once, zombie unharmed. The player's
  InteractTrigger "GrappleEscape..." flags don't move during a zombie grab.
- Down flow verified: lethal hit -> HP 1 + down; a real zombie bite (800 -> 260 -> lethal) -> down, its
  grab ended; revive -> 280/800; bleed out -> "Вы погибли" game over. Bug fixed: after dying the mod
  re-entered "down" on the dead player (lethal hits keep coming while HP is 0).
- Items: `ItemManager._ItemCatalog:getValue(ItemID, nil)` -> ItemDetailData `_ItemCategory`
  (enum class; ToString): Ammo it40, Heal it00, Material it50, Weapon it10_0x/it10_2x, SubWeapon it20,
  Armor it10_30, Attachment it30_00_1xx.., Charm, KeyItem it60, Map/Flag/Storage/Other it99, Procedure
  it70. 181 ItemCores in Chap3_02 all resolve.
- Chapters (natives/stm/gameassets/content/maingame/scene/*.scn): chap1_00 1_01 1_10, chap3_01 3_02 3_03
  3_0304 3_04 3_05 3_06 3_10 3_20 3_324 3_40, chap4_00 4_10 4_1020 4_20 4_30 4_40 4_4050 4_50, chap5_02
  5_03 5_04 5_05 5_10, ff_01 ff_02. Chap1_10 is Leon (cp_A000, 84 joints): his echo puppet builds (9
  parts) and holds his gun.
- Title screen: left idle it plays the opening (FBI office) in-engine; Esc opens the cutscene menu,
  holding F skips. Driving the title needs a screenshot first.
- Crash during the first sweep (jump Chap1_01 -> Chap1_10, same LockOnTargetDriver stack as the
  inventory crashes) while several dev hooks (fake partner reading the stale player object every
  frame, zombie test hooks) were installed; a clean jump Chap1_10 -> Chap3_01 with the echo puppet on
  went fine.

- SCENE JUMPS CRASH OUTSIDE THE GUI UPDATE: `setOverrideNextJumpScene` + `requestGameJump` issued from
  REFramework callbacks (pre UpdateBehavior via the bridge) crashed 1-5 s later in 3 of ~6 jumps
  (LockOnTargetDriver scan / runtime, same as the inventory crashes). The same jump run inside the
  `GuiAutoSaveFlowController.update` hook: 17 chapter jumps in a row, no crash. The game itself calls
  `LevelFlowManager.requestGameJump` for every move into a game scene (loading a save, the next chapter).
  So the mod now queues everything that changes the world (`ext.later`: chapter jumps for following
  the host, story steps, door pushes, pickups, the guest's save) and runs the queue in the GUI update;
  on `requestGameJump` / `requestLoad` it drops all scene-object indexes and puppets and collects.
- Chapter jumps to Chap5_03 / Chap5_04 straight from Chap5_02 left a black screen (no player, game
  alive): not every chapter can be jumped into out of order.
- `scene:findComponents` / `go:get_Components` sometimes return something that isn't an array:
  `elements(arr)` (pcall'd get_elements) everywhere.
- Item box screen: firing the box's own "Interact" trigger (KeyInputHolder on Gm15_003) opens the
  real box screen (and a first-use tutorial). While it is open: `GmItemBoxV2._StepType` = 3 and
  `GuiItemBoxModel.setup / canStore / collectHasItem` run. Tab ("Положить") stored the medical injector
  into User00/1 (Grace's ItemBox); the mod saw and sent it. A partner op that arrived meanwhile waited
  and was applied after closing; our addPanel'ed ammo shows in the real box screen. Side effect: the
  Steam achievement "С глаз долой" (store an item as Grace) unlocked on the user's account.
- Chapter starts fill boxes on their own (21 box changes over the sweep): only changes made while a box
  is in use (step not None, or the box screen within 3 s) are sent now; box.known resets on scene
  change. Two chapter jumps after that: nothing sent.

## v0.8.0 (2026-10-15) — puzzles either player solves, recipes, bosses

- REFramework sometimes hangs at game start: log ends with "Locking PEB + loader locks" and a list of
  "Suspending <tid>" lines, the window stays black, the bridge never answers. Kill and relaunch;
  `tools/start_game.py` now retries the launch up to 3 times.
- Laser microscope (Gm99_054, Chap3_02 f63b9e78 / fa05b693): using a blood sample (it60_00_064,
  "Проба крови (денатурация)") fires KeyItemInventory UseKeyItem_Success + UseKeyItem_Success1, then
  GmStructureData Gm99_054Start / PuzzleStart and a close-up molecule puzzle ("activate all atoms",
  aim the cursor with raw mouse moves, F converts). Solving it fires GmStructureData Success1 and
  unlocks crafting recipes (pistol ammo, hemolytic injector) — on the solver's side only.
  - Recipes: `ItemManager._UnlockedCraftRecipeIDSet` (HashSet<app.CraftRecipeID>; CraftRecipeID is a
    class with static instances like `recipe40_00_000_01`, ToString gives the name),
    `unsealCraftRecipe(app.CraftRecipeID, System.Boolean)` (true: shows as new), `isSealCraftRecipe`,
    `isNewArrivalCraftRecipe`, `_AcquireItem2UnsealCraftRecipeCatalog` (recipe files).
  - Replaying UseKeyItem_Success on the partner's microscope started its puzzle there with nobody at
    it. Close-up gimmicks carry `InteractActionFixCameraHolder` (locks don't, heart/lung Gm99_104
    doesn't): key-item triggers of gimmicks with a fix-camera holder and no GmLockV2 aren't replayed.
  - The partner's microscope, given the solver's data, shows _IsDone / _IsLock / GmMotionData
    _IsLoopWait = true, and still opens its item screen when used: it isn't stuck.
- Live "area reload" of one gimmick — `GmBase` explicit interface methods
  `app.GimmickCore.IGimmickContextReceiver.finishGimmickContextReceiver()` then
  `...setupGimmickContextReceiver(GimmickContext)` (context from `GimmickCore._Context`; finish clears
  `GmBase._Context`) — runs without errors but breaks the gimmick: using the microscope afterwards hung
  at StepType 1 with a dark screen. Not used.
- Gimmick types with force methods (all of app.Gm*): Gm18_008(_02).forceGimmickEnd,
  GmContainer.forceOpen/Reset, GmSafe.forceOpen/Reset, GmFragileSymbol.forceBroken/Reset,
  GmElevator.forceRequet/forceRequestNextFloor/forceRequestDoor, Gm99_098.requestForceStart.
- Enemy kinds (app.CharacterKindID): A players, B zombies and stalkers, C/D creatures, E/S/T/V/X/Y/Z
  others. No boss flag in the data (EnemyContext has EliteStatus, RoleActionState). Boss / stalker
  traits by type names: B800 (phases, retreat points, wander, door block — a stalker), B700 (battle
  area), C100 (phase driver), C610 (phase attacks), D110 (weak points, stance, battle cycles, an HP
  gauge configuration), D100 (stagger timer).
- Bosses: kinds in `foes.bosses` keep their owner for the whole fight (a handover restarts the AI and
  breaks phases); they only move when the owner's copy is gone and the other player still has one.
- Chapter sweep with enemy kinds (20 chapters, no mod errors; Chap4_00 and Chap5_10 don't load
  directly): one-of-a-kind enemies are B700 (Chap4_10/1020, 10000 HP, with 68 C700), C100 (Chap3_02,
  Chap3_20, 6000 HP), C510 (Chap4_40), C900 (Chap4_50, with 4 C901), B032 and B052 (Chap3_40), B002.
  D000 / D100 / D110 / C610 never showed up in a directly loadable chapter (story-only chapters).
- Boss spawn controls live in their arena's folders (C100: six `app.Cp_C100SpawnParam` around
  院長室前, `Chap3_02_CharacterSpawnParam_00/東エリア/院長室前まわり` and `..._InsanityOnly`). Folders:
  `go:get_Folder()`, `get_Parent` up to "MainGame", `get_Child` / `get_Next` down; `Folder.activate()`
  loads one. The six spawn params share the boss's context (InheritOtherObjectSpawnedContext): before
  one of them spawns it, `CharacterManager.getSpawnDataRef(id)` is nil; `permitSpawn(true)` +
  `requestSpawn()` (GUI update) spawns it.
- BUG FIXED: `spawn_control()` cached a failed lookup as false for good, so an enemy whose spawn
  control loaded after the enemy list was first read (every boss, and enemies of areas loaded later)
  was never puppeted or spawned for the partner. Misses are looked up again after 1 s, hits after 5 s.
- C100 spawns asleep (`GameObject.UpdateSelf` false) until its entrance; `puppetize` waited for it to
  wake. Now the partner's copy is woken when the owner's copy is up (fresh state, spawned flag), then
  puppeted. Test (one PC, loopback, C100 as the copy of zombie a87da8ab): woken and puppeted
  automatically, drawn and warped; a direct addDamageHitPoint(120) and two real pistol shots went to
  the owner's enemy (boss HP stayed 6000); ending the test gave the boss its AI back (it walked off).
- Joint lists are capped at 255 (the count is a byte); C100 has 100, players 68 / 84.

## v0.9.0 (2026-10-15) — game over, cutscenes, partner marker, drops, reconnect

- Game over: "Вы погибли" -> "Продолжить" loads the last SAVE (not a separate checkpoint). With a
  partner up, a player down for 30 s now comes to next to them (teleport + 35% HP). Loads announce
  themselves (MSG.LOADED); the partner who stayed answers STAYED and resends story (MSG.STORY_FWD:
  forward only), gimmicks, box, recipes and its own pickups; a host that just loaded waits 4 s first.
- Cutscenes: `app.TimelineEventMediator` (managed singleton) `skip(System.Object)` is what the pause
  menu calls (caller `GuiPauseMenuController.Unit`); null throws, the mediator itself as the caller
  works. Current event: `_ActiveEvents` (TimelineEventProcess) `<TimelineEventId>k__BackingField`
  (e.g. 312700 = c312s700, 410201). Fades: `app.FadeManager` isFadeOut(FadeType), requestFadeIn;
  FadeType INTER_GAMESTATE 0, GAMESTATE 1, SCENARIO_JUMPER 2, GUI 3, EVENT 4, PLAYER_MODE 5,
  GIMMICK 6, POTOMODE 7, WAITLOAD 8, BATTLE_READY 9. Jumping straight into Chap3_10 and skipping its
  intro (even with the game's own menu) leaves the EVENT fade out in Chap3_02 with no control: an
  out-of-order jump artefact. Jump names: "Chap4_10" works, "Chap4_1020" (a folder) reloads.
- Map: `app.UI2500GuiBehavior` (map screen, open while its GameObject DrawSelf). Player icon
  `_PlayerIconControl` (via.gui.Panel) GlobalPosition in 1920x1080 GUI space; `_PlayerPosition` is in
  map units; `_ZoomMagnification`; `_DisplayRange` (via.gui.Rect, centre 960,588, size 1284x616);
  floor maps: 20.48 map units per metre, world x -> right, z -> down (Chap3_02 calibration).
  NPC icons exist (NpcIconNum 4) but take their positions from the floor data.
- Enemy drops: `ItemManager.requestGenerateItem(ItemAmountData, via.Position, via.Quaternion,
  ItemGenerateRequestType, Action, Action)`; request types Unknown, ReliefCh (enemy), ReliefGm,
  SpawnCh, SpawnGm, DropResource; generated items carry `ItemCore._GenerateType`. Enemy relief drops
  are a lottery per player (`requestLotteryReliefItem`); zombies in Chap3_02 have
  `<IsPermitedItemDropnOnDead>` false and dropped nothing even with it on. `app.ItemAmountData` can't
  be created from Lua (create_instance nil); `Inventory.PanelState.deployAmountData()` gives an
  `app.ItemStockData` (`_ItemID` string, `_Stock`) to fill in with set_ItemID.
- Box race: a partner's "-panel" that no longer matches, for a panel we took out < 10 s ago.
- Reconnect: net plugin states idle / creating / joining / in_lobby / error; ids are strings.
  Tested with `re9coop_net.status / join / friends` stubbed (no real Steam lobby made).
- Leon and Grace together (research, not done): `CharacterManager.getPlayerContextID(kind)` gives an
  id for every playable character in every chapter; the chapter's player comes from
  `app.LevelPlayerCreateController` (`_DefaultPlayer` CreateSetting: `_ControlCharaId` "cp_A100",
  montage 200/2; `_OtherInitPlayerArray`, `createOtherCharacter()`, `suspendOtherCharacter()`), and
  `CharacterManager.SwitchPlayerControlChecker.requestSwitch` moves control. requestSpawn for Leon's id
  in Chap3_02 and an extra CreateSetting + createOtherCharacter() both did nothing (no spawn data /
  resources for him there).
- Tools: `luacheck --globals file.lua` lists every global read/write from the bytecode (GETTABUP /
  SETTABUP on _ENV); globals_check.py uses it. It found `T_MEDIATOR` read out of its scope (the cause
  of a load error) and `rig_enable` called before its local was declared (the puppet's torch stayed on
  when the partner was hidden).

## v0.9.1 (2026-10-15) — puzzles checked one by one

Method: a lock or puzzle solved for real on one side (the game's item screen through the dev bridge:
item given, Interact fired, cursor moved to the item's cell, F), the mod's messages recorded and the
gimmick's state snapshotted (data + every component's plain fields); then the recording played back
on a fresh game as the partner and the same snapshot compared field by field
(tools/solve_gimmick.py, scratchpad gm_snap / partner_check). Then a census of every puzzle type in
every loadable chapter with a "does the runtime follow its data" test (tools/puzzle_probe.lua,
puzzle_sweep.py, puzzle_report.py).

- BUG FIXED, locks never opened live for the partner (since v0.6.1): the partner's state messages
  (UnlockCount 1, IsLock false) arrive before the unlock trigger; lock_open() read the data, took the
  lock for open and skipped the trigger, while GmLockV2._IsCurrLock stayed true and the lock wrote its
  data back. Now: open = `_IsCurrLock` false; an unlock trigger waits 0.5 s after the partner's data
  was written (data written in the same frame made the lock drop the unlock), the data after it waits
  1 s (gim.hold); the count goes one down before the trigger (the lock adds it again on its next
  update: 1 -> 2 otherwise, and a two-key lock would open on one). Verified on 4 real solves: a
  padlock (Gm02_006, unlocks on GmUseKeyItemSuccess) and three security-tag doors (Gm02_012 / 021 /
  027, unlock on TurnOff): every changed field matches the solver except the item screen's own.
- BUG FIXED, item use replayed into puzzles took the partner's controls: Gm99_108 (pencil rubbing)
  replayed UseKeyItem_Success went to step 10 with "move the pencil / shade" prompts on the partner.
  Item use is now replayed only on gimmicks with item slots (GmMultipleUseKeyItem: heart / lung,
  verified again); locks open on their own _UnlockParams triggers (GmUseKeyItemSuccess, TurnOff,
  SetMoon/Sun/Star, Unlock, MotionEnd, SuccessEnd, SuccessTag, UseKeyItem_Success(_Lv2)). A miss in
  the trigger index rebuilds it for any name replayed so far.
- Lock unlock triggers in Chap3_02 (28 locks): see `_UnlockParams._TriggerName`; required items are on
  the KeyItemInventory triggers (`_TargetItemIDStrs`, System.String objects: ToString), e.g. Gm02_006
  it99_50_006, Gm02_012 it60_00_055/068/075, Gm02_016 sun it60_00_048 moon 049 star 050 (bits 4/2/8).
- Gm02_016 (sun / moon / star) is the lock that ends Grace's part of Chap3_02 (into Chap3_10, Leon).
  Partner: data (_SetType, ProgressIndex, UnlockCount) follows; the panel's runtime _SetType doesn't
  (set_SetItemType(data) sets it, unverified on screen).
- GmMotionV2 follows its data live (_Index written -> the motion plays to the end).
- Puzzle census, runtime NOT following data (state only; the partner's copy catches up when the game
  loads): Gm99_081V2, 098, 099, 101, 102, 105, 108, 110 (the hospital, Chap3_02 / 3_20), Gm19_066
  (Chap3_01). Their progress (story steps, global flags, locks) is shared live. GmItemInstallation
  (Chap3_01, 4_1020, 5_02, GetItem) also stays, which is right: the key item stays for the partner.
- Gimmicks never stream out within a chapter (all 374 GimmickCores of Chap3_02 exist at once): "the
  area reloads" means a load. The `.../stXX_YYY_Gimmick_Common/<Group>` folders report inactive while
  their objects live; Folder.activate() does nothing there.
- Warping straight into another room right after a load can drop the player through the world (to
  y -469, then a game over): its collision isn't there yet.

## v0.9.2 (2026-10-16) — solved puzzles look solved for the partner

Method as in v0.9.1, now with the game's own controls on the solver side (a coin locker with the
coin count screen, the two quartz cabinets with A / D / F, the pencil rubbing with the mouse held
down, the hint panel), recordings played back as the partner on a fresh game, and screenshots.

- The running copy of most puzzles reads its data only when it starts, as after a load: onStart(),
  IStructureDataUser.assignDataContainer(SDC), or its own reform method. Called right after the
  partner's data is written (in the GUI update), the puzzle catches up the way a load would
  (gim.catch_up in the mod; only when set up, idle (_StepType 0 or none) and behind the data):
  - Gm02_032 coin lockers: onStart when data _Unlock and runtime not: the glass door goes down
    (local y 0.92 -> -0.08, as on the solver) and the item inside can be taken (hip pouch, steroids,
    unlock manual seen).
  - Gm99_102 sun quartz safe: reformOpenState when data _Success: the door turns 110 degrees; the
    sun quartz and the leather notebook inside can be taken.
  - Gm99_108 pencil rubbing: assignDataContainer when data _Success and runtime not: opening the
    notebook shows the shaded page with MOON SUN STAR MOON and the "chairman's note"; the partner
    gets the document. (onStart doesn't read it.)
  - Gm02_016 sun / moon / star door: onStart when data _SetType differs: the emblems put in show in
    its window (checked with sun, then sun + moon); putting in the star afterwards worked as usual
    (one emblem, no double handling after two restarts).
  - Gm99_099 (a talking "pilot" in a helmet behind a grate, HP 50, Dead 5 / DeadCrash 6): onStart
    when data _State >= 5 sets the runtime dead (_State 5, IsStateDead). Not seen on screen (too
    dark), not killed for real (the revolver had no matching ammo).
- Not needed: Gm99_101 moon quartz cabinet (its GmMotionData index brings the quartz out, the
  partner can take it), Gm99_110 (a hint panel with three code plates: only _HasInteracted), Gm99_105
  (the monitor rewrites its data from its runtime: follows the heart / lung slots).
- Gm99_081V2 is not a puzzle of its own: it is the molecule puzzle inside the laser microscope
  (Gm99_054). Its "PuzzleStart" / "Success1..4" are GmStructureData triggers on its own data
  (PuzzleNo, IsSuccess), its "Success" / "Cancel" send PuzzleEndCommand to Gm99_054Data. Its result
  (recipes) is shared since v0.8.0 and the partner's microscope takes the done state: nothing to do.
- Gm99_099 sits in the cabin of the big machine of the bulldozer scene (Gm99_098; head joint ~4 m up,
  out of sight from the floor): its death is caught up by onStart, and its data trigger "Dead" fires
  in the partner's game from the data alone, for the gimmicks waiting on it.
- Left: Gm19_066 hanging lamps (Chap3_01) light zones for the stalker (GmStructureDataLightZoneSwitcher
  with Cp_B800LightingControl, GmIlluminationData index 1 = zone off); they light from the wall switch
  Gm18_001 (GmSwitchData index 1 -> lamp ProgressIndex 1), which is shared. Their BurnOut
  (_ActionType 4) isn't read by onStart or assign, GmIlluminationV2 writes its data back from its
  runtime, app.DamageInfo can't be created from Lua, and Chap3_01 entered by a chapter jump starts
  with a fixed camera and no control (Esc opens the pause menu, W doesn't move): not reproduced.
- Codes: Gm99_101 Moon Sun Star Moon (buttons 0 Star, 1 Sun, 2 Moon), Gm99_102 Star Sun Moon Sun
  (buttons 0 Sun, 1 Moon, 2 Star): `_CorrectMarks`. Gm99_108 needs 29 of 60 cells
  (`_NumOfPaintedCells`); its pencil item could be skipped by firing UseKeyItem_Success (then Esc).
- BUG FIXED, settings sent as 0: gimmick states are read from store()'s copy, which leaves some
  settings out (they read 0 / false there): GmLockData._MaxUnlockCount (29-40 locks per chapter),
  GmSwitchData._IndexCount / GmMotionData._IndexCount (hundreds), GmDoorData._IsDoubleDoorClose,
  GmElevatorButtonData._IsButtonInteractable, the _PlaceIDHash of safes, containers and symbols
  (census of store() vs the live data in Chap1_01, 3_02, 3_05, 4_10, 5_02). They were written into
  the partner's live data with every state message ("0 keys needed", "0 positions"). Never sent and
  never written now (gim.unsaved). A lock didn't open early from it (sun alone: still locked).
- BUG FIXED, a coin locker sent twice a second for good: GmStructureData triggers fire from data
  conditions; an open locker's "Unlock" fires every frame while Gm02_032Data._Unlock is true and its
  lock adds one each time (UnlockCount 6691 after a minute), so its fingerprint never settled. The
  count is now sent capped at what the lock needs (the live _MaxUnlockCount).
- Gm02_028 (a key lock on the sun quartz safe) is unlocked by the safe's code, with no trigger: on
  the partner its data says open, its _IsCurrLock stays true (lock onStart doesn't change it); the
  safe door and its items are right.
- A chapter jump keeps the stage's gimmick data (data written in Chap3_02 was still there in
  Chap3_20); after a jump the screen can stay black until FadeManager.requestFadeIn.
- In Chap3_02 the side of the sun / moon / star door facing -z (z < 23.5) isn't loaded at the start:
  warping there is a fall; its window is seen from z 25 (its "Item" child at y 5.93).

- Release zip with its dependencies (2026-10-17): the mod needs only REFramework. re9coop_net.dll
  imports KERNEL32 alone (static CRT, /MT) and finds the game's steam_api64.dll at run time;
  REFramework's dinput8.dll imports only Windows DLLs (d3d11 / d3d12 / D3DCompiler_47 and the VR
  loaders openxr_loader / openvr_api are delay-loaded, the VR ones only in VR). The zip now carries
  dinput8.dll of nightly 01432 (d052e8fd, the build every test ran on; SHA-256 70a2a3c2...05ac,
  identical to the installed one) at its root, plus licenses/REFramework_LICENSE.txt (MIT) and
  licenses/REFramework_THIRD_PARTY_NOTICES.txt: REFramework's own src/LicenseStrings.hpp at that
  commit (glm, imgui, cimgui, MinHook, spdlog, Roboto / Noto CJK, OpenVR, sol2, json, Lua, AsmJit,
  bddisasm, OpenXR, ImGuizmo, DirectXTK) and the license files of imnodes, DirectXTK12, safetyhook,
  kananlib and FreeType (FTL) at the revisions its cmake.toml pins. tools/package.py takes the dll
  from _deps/REFramework-nightly/ (downloads the pinned nightly zip if missing) and checks the hash.

## v0.10.0 (2026-10-17) — the guest plays in the host's story; the partner's hair

A two-PC session (a friend's logs): the friend loaded their own save (Leon, Chap4_1020), joined, was
taken back to Chap3_02 (Grace) by the follow, then into Chap3_20 by the host's skipped cutscene, and
was left on a black screen, with no cutscene; the box sync sent their 21 box items into the host's
box; the host saw the friend's Leon bald.

- The partner's hair: Leon's hair is strand hair, a child "ch0100_21_00_Strand_Hair" of part 21
  (via.render.Strands, via.dynamics.GpuStrandsDynamics, app.MontageStrandsDynamicsBinder with
  BindTargetName "10"). The game's costume system binds the dynamics to the face part; a puppet has
  none, so its strands stayed unbound (StrandCount 0, Initialized false) and their bounds blew up to
  +-138 km: bald. Fixed: GpuStrandsDynamics.set_BindingGameObject(GameObjectRef(.ctor(GameObject))) to
  the puppet's own part named by the binder, ResetSimulation two frames after the first pose and after
  any jump of more than 3 m. Verified on the echo (bald before, hair after; nothing else changed).
  Not it: the part-21 mesh (same mesh, material, parts, LOD, material variables as ours: drawn but the
  card hair is hidden while strands are on), the ShellFurMesh parts 01/02/40 (stubble).
  ch0100_41_000.pfb / ch0100_44_000.pfb in the friend's reframework_faulty_files.txt are just prefab
  names the puppet builder tried first (it found _001).
- Saves can't be handed over: DSSS files, encrypted (entropy 8.00 bits per byte), keyed per account.
- New game straight in a chapter: GameDifficultyManager.setNewGameDifficulty(GameDifficultyID.ID00x0),
  TitleFlowController.onNewGame() (it calls SaveServiceManager.requestNewgame, the handlers'
  setupNewgame, LevelFlowManager.requestReset, and sets NewGameSceneName back to Chap1_00), then
  MainGameFlowManager.setNewGameSceneName(chapter): the scene loads after the fade. Tested: Chap3_20
  (Leon, no intro, control, an empty inventory). Quitting to the title already runs requestReset +
  requestNewgame (the title's data is a new game's). The title's GUI update hook runs, so the mod's
  GUI-thread jobs work there. A follow jump from a new game into Chap3_02 also worked (Grace with one
  gun).
- Guest co-op playthrough (cfg.fresh_join): at the main menu the guest sends PLAY_REQ(1); the lobby
  owner answers PLAY (chapter "Chap%d_%d%d", difficulty "ID0030"); the guest starts the new game,
  then on arrival restores its kit from re9coop_coop_<host>.json or asks for one (PLAY_REQ(2) -> KIT,
  JSON: per hand inventory (User00 Grace, User01 Leon) level, money, panels as the box's
  "item|count|rot|ammo@x,y", equip Primary/Secondary and shortcuts Equip_Up..Right2 by slot
  position; applied with setLevel, mergeMoneys, removePanel/addPanel/reloadDirect, setEquip /
  resetEquip, setShortcut). Saves while active: the requestSave(Category...) / requestSaveCore /
  requestSave(Index|Address) requests are skipped unless the category is System (1). A requestLoad
  ends the playthrough (the guest's own save loads). The guest's box takes the owner's as it is
  (extras removed, nothing sent back). On their own save in a lobby the guest gets nothing shared
  (world_shared false) and a hint. Verified on one PC: phase asked -> new game in Chap3_20 on ID0030;
  the game's autosave there (requestSave Auto/EmptyOrOldest, let through by the dev guard in its new
  "2" mode) skipped by the mod, all save files byte-identical after; the host's kit applied (same
  panels, ammo 9/40 on screen; Leon's empty Primary comes back holding the handgun: the game equips a
  gun when there is one, resetEquip doesn't keep it empty), kit stored,
  10 extra rounds given, stored, quit to the title (playthrough ended), joined again: the 10 rounds
  were back. PLAY_REQ / PLAY / KIT also round-tripped through the net plugin's loopback.
- Black screen: FadeManager.isAnyFadeOut with a player, no cutscene, no pause GUI for 8 s, within
  2 minutes of a scene change the mod brought about (follow jump, co-op playthrough start, the
  partner's skip) -> requestFadeIn on fade types 0-8. Seen firing on a forced fade; not armed for the
  game's own fades (it fired once on a normal Continue load before it was limited).
- PROTO 9 (new messages PLAY_REQ 33, PLAY 34, KIT 35).

## v0.10.1 (2026-10-17) — the guest's chapter froze on joining

The first real co-op playthrough (the friend's log and the host's): the guest's new game started in
Chap3_02, the host sent its 86 story steps and 684 gimmick states on arrival, the guest's screen
stayed black (the mod's watchdog faded it in after 8 s) and the guest could neither move nor look
around.
- Reproduced on one PC with the host's real Chap3_02 (AUTO 02, 86 moved flows): a new game in
  Chap3_02 alone plays the chapter's opening cutscene after ~12 s of black, then gives control; with
  the 86 steps applied right on arrival the opening never starts, the screen stays black (40 s+),
  and faded in there is no moving, no camera; a chapter jump doesn't recover it (the flows carry
  over). The same 86 steps applied after the opening: control, no black screen.
- Fixed: the partner's story steps (whole-chapter catch-up and live ones) and gimmick messages wait
  while our game is setting up (no player, a cutscene, a fade); they're applied once it has been free
  for 3 s ("caught up with N story steps"). The guest's kit is applied then too. The co-op
  playthrough skips the chapter's opening cutscene: TimelineEventMediator.skip right as a cutscene
  starts is taken (returns true) but it plays on; 3-4 s in it ends it (what the pause menu does,
  with GuiPauseMenuController.Unit as the caller; the mediator as the caller works the same). The
  black-screen watchdog waits 20 s (8 s cut into the normal opening load).
- End to end on one PC: host reply -> player 12 s -> opening skipped 6 s later -> 86 steps and the
  kit 4 s after that -> moving 2.5 m and turning the camera.
- A test game started with the user's last session less than 10 minutes old hosted a (friends-only)
  lobby by itself (auto-rejoin); left at once, nobody had joined. The dev bridge now sets
  _G.re9coop_test_no_rejoin.

## v0.11.0 (2026-10-18) — the guest loads the host's world

The second real session (host's log, the friend's report): items came back for the guest after
rejoining and every cutscene played again, the guest's box things were gone after rejoining, doors
stuck for the host, enemies stood in different places in the two games. The guest's new game (v0.10)
was a world of its own: the mod only patched parts of it (flows, gimmicks, box), not the items the
host had taken, the enemies killed, the events seen.

- Saves can't be handed over as files: they are encrypted per Steam account (the save service's
  encryption seed is the Steam ID). Not pursued.
- The game's save handlers instead (SaveServiceManager._GameSlotSaveHandlers, 37: CharacterManager,
  EventSaveManager (_EndTimelineEventArray: events seen), ItemManager (_PickedupItemHashes,
  _ItemBackups), GimmickManager, LevelFlowManager, MainGameFlowManager (the scene), ...): each
  implements IGameSlotSaveHandler.createGameSlotSavedata (what a save writes) and
  restoreGameSlotSavedata (what a load reads). Loading any save while every restore gets another
  game's created objects in place of the file's (sdk.hook pre, args[3] replaced) brings that world up
  exactly: a save of Leon in Chap3_20 came up as the captured Chap3_02 with Grace, to the centimetre.
- ext.worldx packs those objects for the network: types and field lists once; numbers, enums and
  structs without references as raw bytes (field offsets get_offset_from_base for objects,
  get_offset_from_fieldptr in structs, array data from 0x20 with the element size); strings and
  references through get_field / set_field (reference counting); arrays of base types keep their
  element type (names like "Dictionary`2.Entry[[A, asm..],[B, asm..]]" turned into "Entry<A,B>" for
  find_type_definition / create_managed_array); dictionaries and hash sets as plain objects (their
  _buckets / _entries copied; comparers left to the constructor). Named-constant objects (static
  fields of their own type, e.g. GuiMapSectionVariationID) go by name and are the same statics on
  the other side (copies broke hash sets keyed by them). Not packed: InventoryManager (it references
  the item catalog; the guest's things come from the kit, the box from the box sync),
  LayeredParamManager (flashlight user data), AchievementManager. 11.9k objects, 707 KB JSON,
  0.3 s to pack, 0.2 s to unpack; packed and unpacked again it matched itself field for field.
- The flow: the guest at the main menu asks (PLAY_REQ start); the host answers PLAY and sends its
  world (MSG.WORLD, 60 KB pieces, two a frame, a piece Steam can't queue yet tried again); a guest
  with a save of their own "Continues" (TitleFlowController.onContinue) with the restores taking the
  host's world; arrival = a new player object; then the kit as before. A guest without a save: the
  v0.10 new game. No world within 40 s: the new game too. The host sends its world again whenever it
  saves; a load in the co-op playthrough (game over, "Load") uses the last one, and asks for a new one.
  Verified on one PC (loopback for the network part, the title flow by feeding the pieces in): 5 s
  from the last piece to the player, control after the game's own fade.
- Rejoin: the lobby owner kept a partner who left as "synced" and sent nothing when they came back
  (story, gimmicks, box, recipes): the guest's box things were missing and their world unpatched.
  Now leaving (drop_peer) or starting a co-op playthrough clears that partner's sync, and the pickups
  made here go with every whole-world send.
- Doors: GmDoorV3.ActionType Lock (3, a locked door's rattle), Const and MotionSync aren't shared any
  more, only pushes (Normal, UniformSpeed), and a partner's push on a door we pushed in the last 1.5 s
  is dropped (ours and theirs fighting). A door locked in the guest's game made the host's rattle shut.
  Not reproduced on one PC.
- PROTO 10 (MSG.WORLD 36).

## v0.11.1 (2026-10-19) — sync check; the partner's frozen pose

Following the Co-op Anything playbook (github.com/cranebeaker/coop-anything, AGENTS.md: record the game's
identity, test co-op with co-op, snapshot shared state from both clients and diff it, mutation twins).

- Game identity: Steam build id 23634047, re9.exe SHA-256 9742b40b5a177cee95015714488fe7bdddbe5348892033b4c807d823a20ee168
  (587,657,120 bytes); PE sections .xcode / .xtext / .udata / .trace / .sxdata (a protector, unknown which).
- Sync check (the oracle): MSG.CHECK_REQ / CHECK; the answer is a JSON digest: story flows (637 in
  Chap3_02), every gimmick's logical-field fingerprint (684, the same gimmick_state the live sync uses),
  items lying about (world.items, ItemContext IsSpawn), enemies from CharacterManager.get_EnemyContextList
  (spawned, dead, HP, position to 0.5 m, who runs it) and each puppet's state (built, visible, joints
  matched, joints per pose, poses kept, age of the last). ~53 KB. The asking side diffs it against its own
  (differing gimmick fields named from its own entries) and writes re9coop_sync_report.txt. Self-test:
  0 differences against itself; mutation twin: exactly the 4 planted differences; loopback round trip.
  An empty Lua table comes back from JSON as nothing: every list is defaulted before comparing.
- The partner's frozen pose (a two-PC report: the friend's Grace moved about in one fixed pose): the
  receiver keyed the copy on the costume only, so a rebuilt player with the same costume but its joints
  in another order kept the old joint map and every pose went to the wrong joints. The joint names are
  now part of the appearance key. On the sender, a new player object at the old one's address was taken
  for the old one for up to 60 s (the scene-change guard compared addresses only): the guard now compares
  the first joint too, and the joints are re-checked every second (count and first joint). Not confirmed
  by a second session yet.
- PROTO 11.

## v0.11.2 (2026-10-19) — doors: the partner's pushes, no re-locking

A two-PC report: the host couldn't push doors open, and some stayed shut.

- The door push hook counted every addForce call as "ours, just now", the door's own closing included
  (it calls addForce all the time): every push of the partner's then fell inside the 1.5 s window and was
  dropped, so the door never opened for them. Only the pushes we share (Normal, UniformSpeed) count now.
- The "settled" gate the story, locks and doors wait for counted a fade as "not settled" for good: some
  rooms keep one of the fade layers down, and the partner's steps and locks never came in. A fade counts
  only for the first 30 s after the player shows up.
- The host takes from the guest only steps forward: a story flow never goes back (it did for the guest's
  own earlier steps), and a gimmick is never locked again, undone, un-interacted or given back its keys
  (GmBaseData._IsLock up, _IsDone / _IsInteracted / _UnlockCount down). The host's game is the world;
  the guest still takes everything from the host. Checked on one PC with injected messages: the guest's
  re-lock of an open lock refused, the host's applied; a guest's step back refused.
- Found while looking: in a host's save made during a session four doors of Chap3_02 (Gm01_066, 074,
  075, 149) are locked in the door's "const" mode (_IsConstMode, _IsAutoClose, _IsLock), with a story flow
  further on than in an older save where two of them were open. Whether the story or the session locked
  them is unknown.

## v0.11.3 (2026-10-19) — doors held by a scene that never plays

The host still couldn't open the security office door of Chap3_02 (the save from the 2026-10-17 session).

- What held it: GmDoorData._IsConstMode and _IsMotionFollowMode, the hold an event puts on a door (the
  door follows the event's motion: _CurrActionType Const, it can't be pushed), set on four doors near the
  start of Chap3_02 (Gm01_066, 074, 075, 149) and on none of the other ~55 doors there; an older save
  of the same chapter has none. The guest of that session started the chapter as a new game, so its
  opening event held those doors; the guest's whole-world resync (sent when the host came back from a
  checkpoint) carried the hold into the host's game, where that event never ran to let go of it, and
  the host's save kept it. Three of them were also locked again (_IsLock), see v0.11.2.
- Those two fields are never sent or written now (each game's own event sets and clears them).
- "Free stuck doors" in the menu, shown while any door here is held and no cutscene plays, in the host's
  game or alone: lets every held door go and unlocks again the ones this playthrough had opened
  (_IsDone); one never opened stays locked. Checked in that save: the same steps by hand let the four
  doors go (Const to Normal, or to Lock for the one never opened), and the player then pushed the
  security office door open to 90 degrees; the block's own code, loaded into that game with its upvalues
  given, counted 0 held doors, then 1 after one was held again by hand, and let it go.
- Flickering prompts (reported in the same session): a 4 s capture shows the button icons in three
  versions frame to frame (normal, faded, black squares with no letters), as generated frames look. The
  game runs with DLSS frame generation (2x); the mod draws nothing in solo play. Unknown yet whether
  frame generation alone causes it, or with REFramework, or something else.

## v0.12.0 (2026-10-19) — the partner's body sounds; switches and crates the game's way

Asked for: everything that can be shared, shared (animation, sound, doors, enemies, bosses, loot).
This version adds what could be built and checked on one PC; see "Next steps" for the rest.

- Body sounds: every sound our player's own sound container starts with our player as the source
  (soundlib.SoundContainer.onPostRequestInfoStart, compared as raw pointers first: every sound in the
  game passes there) goes to the partner as its trigger id (MSG.BODY_SOUND). The partner's game starts
  it through its own player's container with the puppet as the source object
  (trigger(UInt32, GameObject, GameObject, ...), the way the game starts ours): the trigger's joint
  offset resolves on the puppet's skeleton, and the container picks the floor material
  (setMaterialSwitch) and status switches itself. The same character on both sides, so the same trigger
  list; a trigger we don't know is silent. Found on the way: four sdk.hook calls on
  SoundManager.postRequestInfo stopped every one of them firing for the rest of the session.
- Checked with the echo: sounds reached it and played (playing count of our container up to 7 with
  them, 5 without; the 4 s recording has a second step after each of ours); the echo destroyed while 7
  of its sounds played: no crash. Audibility at a distance is not measured (the room's ambience is as
  loud as a step at 3 m).
- Interactions: InteractTrigger.onProcessEvent of a gimmick that moves only itself is replayed on the
  partner's copy: light switches (InteractOn / InteractOff on GmStructureDataSwitcher) and crates
  (Broken on GmDurabilityV2), so they switch, break, drop debris and sound there the game's way. Not on
  anything with a player action or a scene: situations, item use, files, locks, doors, ladders, jack
  actions, the item box, the typewriter, safes, timers, puzzles with a class of their own (app.Gm<nn>_...),
  storages (a drawer's Interact, replayed, changed its data but didn't open: the player's hand opens
  it), and not on collectibles (GmFragileSymbol). The message carries the gimmick's state before the
  interaction; the receiver replays it only from that same state (if the data came first, it's done).
- Checked: 49 replayable triggers in Chap3_02 (7 + 7 switches, 35 crates); a switch-on sent from our own
  state replayed (the switch's data moved as by hand, our player untouched), the same from another state
  skipped; a switch-off fired here sent with its earlier state. A crate's Broken replayed broke it (its
  data, one debris object more, no second item drop); its look not seen (behind a wall).
- Enemies (the "different places" report): the arbiter sends every owner every 5 s besides the changes,
  so an enemy both games ran at its spawn is settled within 5 s; the divergence reported came from a
  0.10 session (the guest's world was its own new game). The sync check reports enemy positions.
- PROTO 12.

## v0.12.1 (2026-10-19) — every false the partner sent came out true; a two-game test stand

- The bug behind the locked and held doors (and much of "everything broke when my friend joined"):
  apply_gimmick read each field of the partner's gimmick message as
  `want = tag == T_BOOL and (v ~= 0) or v`. For a false that is `false or 0`, so 0; and a Lua 0 written
  into a System.Boolean field with set_field reads back true (checked: false, set_field(0) -> true,
  set_field(false) -> false). Since v0.5.0 every false in a partner's gimmick state came out true on
  the other side: locks shut again (_IsLock), doors held by a scene that never plays
  (GmDoorData._IsConstMode, _IsMotionFollowMode), puzzles done (_IsDone), on the guest at every join
  (the host's 684 states) and on the host from every change the guest sent. Fixed (an if, not and/or).
- Found by the new stand: tools/stand.py makes a second game folder (hard links to the 77 GB of game
  files, copies of what the game writes), starts both games with the lowest graphics in a window, the
  save guard and the dev bridge in both, and the network plugin's LAN test mode (re9coop_net 0.3.0):
  with reframework/data/re9coop_bridge/lan.txt the plugin's lobby is two UDP ports on 127.0.0.1, so two
  games on one Steam account can play together; without that file nothing changes. `stand.py coop`:
  the host continues from the latest save and hosts, the guest joins from its title screen.
  tools/bridge.py -g 2 talks to the second game. Both run at once on an RTX 4070 (6.7 GB used at the
  title, GPU 85%). stand.py stop puts the player's own graphics settings back.
- Checked on the stand: the guest's sync check before the fix: 442 of 684 gimmicks different, all of
  them fields true here and false at the host; after it: 0 story flows, 0 gimmicks, 0 items, 0 enemies,
  both copies of the players with 68 of 68 joints matched.

## v0.12.2 (2026-10-19) — out of the world; zombies for both players, grabs seen and ended (stand)

A player's report from the stand: after the guest's game over, "Continue" and everything stood still.

- What happened: the host was down and came to "next to the partner" while the guest was on its game-
  over screen; the guest's last pose was under the map, so the host fell through the world, and the
  host's world the guest loaded on "Continue" had the host's position down there: both fell for good.
- teleport_to_partner (and so "come to next to your partner") goes nowhere when the partner's last
  pose is older than 1.5 s or the partner is off the ground (a new pose flag, 512).
- Out of the world: the spots our player stood on (CharacterController.get_NumContactPrimitives > 0 and
  not moving down faster than 3 m/s, steadily for 1 s: get_Ground and get_NumGroundContactPoints stay
  false / 0 in this game even standing) are kept per chapter across loads and game overs; 40 m below
  where a fall began, outside cutscenes, the player is warped back to a spot from 3 s before the fall
  (further back on a second fall within 20 s: the newest spot can be the ledge the fall began on; a
  guest put past a wall went back there four times and died). A warp needs a rotation too: with none it
  doesn't move the player.
- Checked on the stand: a player moved 60 m under the floor: back within a second. The guest killed,
  "Continue": the host's world loaded, both on the floor, sync check 0 differences.
- Enemies attack both players (stand, the kitchen corridor zombie): each enemy is run by the nearer
  player and goes for them. Guest nearer: the guest's game ran it, it walked 16 m to the guest and hit
  them 3 times; host nearer: 5 hits on the host. A hit shared with the partner standing next to the
  victim was tried and dropped: not wanted, and it took too much (one hit, 600 HP); requestDamage called
  from the GUI update hung the game.
- Grabs: the guest saw the zombie grab and bite the host's character (filmed from 5 m; the zombie's and
  the host's positions in the guest's game within 5 cm of the host's own; the "Host is grabbed" hint);
  a grab isn't a cutscene here (the copy stays shown). The guest's lethal hit on its copy of the zombie
  during the grab killed it in both games and the host's grab ended (rescues 1). The host watching the
  guest's grab is the same code; not filmed (the zombie was killed first).
- tools/fg.ps1: brings one window to the front (um win drive sends input to whichever re9 window is
  in front: with two games, this picks the one).

## v0.12.3 (2026-10-19) — doors by their angle, drawers and levers by their joints

The report: a door the guest opens stays shut at the host, the guest walks through it, and the other
way round; drawers and cabinets open without their movement.

- Doors move with the player's body: walked into, by contact pushes every frame (hundreds of
  GmDoorV3.addForce Normal calls); opened with the interact key, IGimmickDoor.requestInteractOpen puts
  them under external control and the player's hand turns them (alone it gives the door a target of 90
  degrees and nothing moves). One push replayed on the partner's copy moved it 0.2 degrees; an addForce
  UniformSpeed alone doesn't move a door at all. Now the angle is shared (MSG.DOOR_ANGLE): the game
  where a door moves sends _CurrAngle 15 times a second and once when it stops; the other game writes
  it into _CurrAngle and _TargetAngle every frame (eased, at most 360 degrees a second: the door's own
  update turns its hinge joint from them; checked, the Door_R joint turned 45 degrees) and holds an
  open door open (30 s, until it moves again there, or our own player pushes it). Our own door: Normal
  pushes, or requestInteractOpen with our player next to it; not UniformSpeed pushes: a closing door
  pushes itself with those every frame (force 3000, direction -1), and taken for ours they threw away
  every angle the partner sent.
- Drawers, cabinet doors, levers: GmStorageV2 / GmSwitchV2 keep per position the joints they move and
  where to (GimmickParam -> GimmickInterpolationParam: _JointName "Drawer", target _Position); the
  player's action carries the joint there (InteractActionPlayerAction, _TargetJointName "Drawer"). Their
  data alone moves nothing (index, action type, interpolation timer all written: shut). Now the moving
  joints of gimmicks within 8 m of a player are watched and their local position / rotation sent like
  the doors' angle (MSG.GIM_JOINT), written on the partner's copy and held 5 s. A drawer near a player is
  put back to its data's pose every frame while its data says closed (GmStorageData._ActionType 0) and
  stays put once it says opened (2); store() leaves GmStorageData out, so its action goes with the joint.
- Checked on the stand: door: host -60 degrees, guest's copy -41 when read, both shut together after.
  Drawer: 0.3 m out at the host, out at the guest (1.6 m from it), data "opened", still out 8 s later.
  A real hand-opened drawer is not filmed yet (the interact key took the pencil on the desk instead).
- PROTO 13.

## v0.12.4 (2026-10-19) — enemies and bosses go for the player still standing

- owner_decision: one player down and the other not, the one standing runs the enemy (bosses too),
  provided their game has it spawned (here / there): given to a game without one, nobody ran a boss
  whose arena wasn't loaded there. A boss also moves when its runner has left it (20 m off) with the
  other player at it (8 m). Before, a boss stayed with its runner for the whole fight: down
  (invincible) or gone, it ignored the other player. tools/test_owner_decision.lua: 28 cases.
- Checked on the stand with C100 (the Chap3_02 boss: its arena folder 院長室前まわり activated,
  Cp_C100SpawnParam permitSpawn + requestSpawn in both games, as its entrance would): the host's game
  ran it and it put the host down; it went to the guest's game at once and went for the guest. Without
  its arena and spawn in the guest's game (the guest's story behind), the guest never had a copy and
  the boss stayed with the downed host.

## v0.12.5 (2026-10-20) — every boss on the stand, start to death; a dead runner hands over

- Chapter sweep on the stand (tools/stand_sweep.py: the host jumps, the guest follows by itself, a
  sync check, the bosses there, both logs): both games in all 18 chapters the game loads by a jump
  (Chap1_01 .. Chap5_10, Grace's and Leon's), the guest following the host each time, 0 mod errors.
  Not loadable by a jump (the same with one game; ff_01 / ff_02 and Chap5_05 from the one-game sweep
  only): Chap1_00 (-> Chap1_01), Chap3_04 and Chap3_324 (-> Chap3_0304), Chap4_00 and Chap4_20
  (-> Chap4_1020), Chap4_50 (-> Chap4_4050), ff_01 / ff_02 (-> Chap5_10); Chap5_03 / 04 / 05 hang on
  a black load screen.
- LAN test mode (plugin 0.3.1): a message bigger than one datagram (the sync check's answer in big
  chapters, 70+ KB) goes in pieces of 60 KB and is put back together; before, it was dropped and the
  check came back empty from Chap3_03 on. Steam's own path unchanged.
- Sync checks (12 chapters again with the pieces): items and enemies the same in every one. Gimmicks:
  1 to 7 contexts whose saved state has structures in one game only (ReliefItemDropBanData, a few
  "14 fields here, 17 there"), nothing to write them into. Story: 1 to 3 flows; the game sets flows on
  a chapter load without setProgressiveNumber (nothing to send), the host's whole-chapter catch-up
  moves the guest's on but never back, so a flow the guest's own load put further stays further.
- Bosses (tools/stand_boss.py: arena folder, the spawn in the host's game only, both players next to
  it, the runner put down, then the other player's hits on its copy, 4 x 30% of its health): C100
  (Chap3_02), B052 and B032 (Chap3_40), B700 (Chap4_10), C510 (Chap4_40), C610 (Chap5_10), the B800
  stalker (Chap3_03). Each: in the guest's game by the mod, run by the host, to the guest when the
  host went down, the hits on the copy counted in the runner's game (e.g. C510 25000 -> 17500 -> 10000
  -> 2500 -> dead), dead in both. C510 the only one awake without its entrance scene: it walked to its
  runner and the copy followed it. Found and fixed:
  - A boss keeps its own no-death on until its last phase (ReferenceCountBoolRequestHolder NoDeath;
    C610 and B800 before their fights, the game putting it back after a clear). The copy never got
    there: the owner's boss died, the copy's lethal hit left it at 1 HP with its AI back. Now its
    no-death is cleared (applyRequestHashSet with an empty set) in the same frame as the hit, again
    every 0.5 s until it is down (8 tries).
  - An enemy with no spawn control in the guest's game (C100, B700: they come in through one of their
    spawn params) never appeared there: the guest's copy is spawned through the param of its kind
    that manages it (get_ManagedContextID), the one nearest to where the owner has it.
  - A player on the game over screen kept their enemies (they weren't "down"): the partner fought a
    frozen boss until "Continue". A dead player sends pose flag 1024; the arbiter treats it as down:
    their enemies went to the partner within 1.5 s (a zombie, the host killed for real). A downed
    player whose partner is dead has nobody to get them up (game over as for both down); the partner's
    screen says they're back after "Continue".
- stand.py: "Continue" on the title screen again until the title is there (it wasn't yet); the
  REFramework menu closed at start (it took the input); the second game's revive setting had been
  left off by an earlier test.

## v0.12.6 (2026-10-20) — the whole game on the stand: the finale, both endings, a new game together

- The game's scene tables (MainGameFlowController: _NextSceneTable, _ActivateTable,
  _FoundFootageSceneTable, _BattleReadyTargetScene): the story order 1_00 1_01 1_10 3_01 3_10 3_02 3_20
  3_03 3_324 3_04 3_40 3_05 3_06 4_00 4_10 4_20 4_30 4_40 4_50 5_10 5_02, then a branch: 5_03 5_05 or
  5_04, ClearGame. Several scenes play in one chapter folder (Chap3_03 / 3_324 / 3_04 in Chap3_0304,
  4_10 / 4_20 in Chap4_1020, 4_40 / 4_50 in Chap4_4050): the guest followed the folder's name and got
  another scene (Chap3_03 for the host's Chap3_04), with other flows. Now each game sends its scene
  (MSG.SCENE every 2 s, from the session tick: also with no player; _JumpTargetMainSceneName, the
  current name lags) and the guest jumps to the host's scene when it fits the folder. The last battle
  (Chap5_03, a battle-ready scene) gets set_IsBattleReadyJump (a plain jump hung on a black screen),
  found footage (FF_01, FF_02: the names are upper case) setFoundFootageJump. A host in a scene with no
  player of its own (the ending's Chap5_05, ClearGame) sends no poses: the guest goes by the scene.
- The host's whole-chapter story catch-up again 15 s and 45 s later: the guest's own load and opening
  scene moved flows after the first one, not through setProgressiveNumber. With both: 0 story flows,
  0 gimmicks, 0 items, 0 enemies different a minute after each scene change (Chap3_04, 3_324, 4_20, 4_50).
- Story cutscenes for both: a scene a level flow object starts (Simple_CutScene_Progress...) played in
  the host's game only: the guest's game got the flow step, the object came on, its tree never ran
  (the last boss's death scene, whoever ran the boss). The game that plays one sends its id
  (TimelineEventMediator.play, MSG.CUT_PLAY), the other plays it with the same arguments 3 s later
  unless it has played it itself by then.
- The death sync's lethal hit is a plain one first (the outright-kill flag skips the death a hit plays).
- Skipped saves report done: the guest in a co-op playthrough skips its game-slot saves (and the stand's
  guard all saves), but the requester waits for the request's _SaveFinished: the clear screen's "Next"
  did nothing (a typewriter would wait the same way). Now the request says it was taken and its
  _SaveFinished gets Success a frame later; nothing is written.
- A guest with a save of their own joining a host in another state: CharacterManager's restore threw on
  the host's data every frame (a new game's B800 backup with SpawnBanInfos null; a save the game loads
  itself has an empty array there) and the load never ended. Null array fields now come as empty arrays;
  a handler restored more than 20 times in one load gets the guest's own data (and is named). Checked:
  the host's new game, the guest (own save in Chap3_02) joined from the title in 9 s, 0 differences;
  a host in Chap4_10 (Leon), the guest joined in 7 s as Leon, 0 story flows different.
- On the stand: the last boss D100 after its own entrance scene (not spawned by hand) attacked the host,
  went to the guest when the host was down; with both healed, the guest's hits on its copy 20000 ->
  17000 -> ... -> 2000 -> dead in both, its death scene in both; phase two (D110 behind five coils,
  Gm99_093), the ending scene, credits and ClearGame in both games together; the other ending (5_04),
  FF_01 / FF_02 (videos: each game plays them), the prologue by New Game. Achievements stayed locked
  (the stand's guard).
- Test tools: the cutscene skip through TimelineEventMediator.skip (keys opened the pause menu after a
  scene had ended, and F picked "Restart").

## v0.12.7 (2026-10-20) — the first sessions with a friend over Steam

From the logs of two real sessions (2026-10-18 v0.11.0 and 2026-10-20 v0.12.6; the two PCs' clocks
53 s apart):
- The host's world never reached the guest over Steam ("the host's world didn't come" both times,
  the host having sent all 13 pieces): the guest got a new game right in the host's chapter instead,
  so zombies the host had killed were alive there, and Grace had no flashlight (that new game skips
  the scene where she gets it: FlashLightBlackboardUnit.HasFlashLight false, its switching off).
  Cause not found yet (on the stand's LAN it comes in a second). Now: the guest says when the first
  piece comes and how many came, asks again after 30 s with none, waits 2 minutes before the new
  game; the host says how often Steam's queue was full; the plugin (0.3.2) raises Steam's send
  buffer to 16 MB (SetGlobalConfigValueInt32, k_ESteamNetworkingConfig_SendBufferSize) and counts
  refused sends (status.send_fail).
- A guest in a co-op playthrough gets the flashlight and the lighter when the host has them (each
  game sends its two flags with its scene). tools/give_flashlight.lua does it by hand (ScriptRunner >
  Run script) for older versions; checked on the stand: a new game in Chap3_02 had HasFlashLight
  false, after it the flashlight switched on.
- The partner's dead enemies lay there "alive" (groaning): 0.12.6's plain lethal hit first. Regular
  enemies die outright again (a zombie's copy: HP 0, dead, no longer updated, within 2 s); only
  bosses get the plain hit first and their no-death cleared, now with one empty array made once and
  held (add_ref_permanent): the one made for each call was freed by Lua while the game kept it, the
  likely cause of the guest's crash (CharacterMeshControllerBase.lateUpdate, 47 s after the first).
- The sync check leaves its report on both PCs (the request carries our side, the partner compares
  too); a failed digest and a check with no answer in 60 s are said. Protocol 15.
- "Give your partner" in the mod's menu (in a session): healing items, ammo, materials and sub
  weapons from your hands, dropped at your feet as a drop the partner's game makes too, anywhere
  (the item boxes are shared already, at a box). Names from the item catalog in the game's language.
- tools/give_ammo.lua (two stacks of the Requiem revolver's 12.7x55 mm rounds as drops for both),
  tools/flashlight_check.lua (what the player's flashlight is tied to, read only).

## v0.13.0 (2026-12-02) — character selection (Leon / Grace), fresh-join fixes, weapon hand alignment

- **Character selection (P1 / P2 choose independently):** `ext.charsel` lets each player switch between `Story default`, `Leon (cp_A000)` and `Grace (cp_A100)` at runtime in any chapter using RE9's own chapter donor pools (`Chap4_00`/`Chap4_10` for Leon, `Chap3_02`/`Chap1_01` for Grace) and `MontageManager.addRef` preloading (`100:3` / `200:2`), with zero bundled binary assets. Preserves `me.chapter` cleanly, keeps the active inventory/weapons (`PlayerEquipment.setup` + `addWeapon` + `equipWeaponForce`) and flashlight flags, lifts item contain bans (`_IgnoreContainInventories:Clear()`), and blocks story-slot saves while playing a non-story character until `Story default` is restored. Verified on the two-game stand: Host switched `cp_A100 -> cp_A000` (`Chap3_02`, 9 parts) with Guest (`cp_A100`) seeing Leon's puppet (`ready`, 84 joints matched) and Host seeing Grace (`ready`, 68 joints matched), then swapped back (`auto`) and Guest swapped to Leon (`9 parts`, sync check `flows=0, foes=0, gims=0, items=0`).
- **Fresh-join (`fresh_join`) reliability & recovery:**
  - `has_own_save()` now checks `SaveServiceManager.isUsedSaveSlotFromAll` for `Game` / `Auto` categories instead of matching `System` slot IDs (`_SlotId >= 0`).
  - `title_controller()` waits for `TitleFlowController._CurrPhase == 7` (`UpdateTitleMenu`) so `onContinue` / `onNewGame` are not called while title menus are still initializing.
  - Added 1-click `Return to Main Menu & Join Host Fresh` (`ext.fresh_return_to_title()` via `GuiPauseMenuController.Unit:returnToTitle`) and prominent menu/HUD warning whenever a guest joins while already on a loaded save (`ext.fresh_hold()`), plus hiding `Teleport to partner` / `Go to partner's chapter` while held on their own save and allowing guest `auto_rejoin` at the Main Menu.
  - `loading_world` falls back cleanly to `start_new_game` after 35 s if `onContinue` stalls.
  - Verified on the stand: Guest loaded own save -> joined Host (`hold=true, active=false`) -> `fresh_return_to_title()` -> automatically returned to Title, downloaded world, loaded into `Chap3_02` (`hold=false, active=true, phase=playing, subs=34`).
- **Weapon hand alignment (`PROTO 17`):** `read_weapon()` now picks drawn in-hand weapons (`get_DrawSelf()`) rather than holstered hip/back weapons (`C_HipWepChainA_0_1` with `DrawSelf == false`) and packs `ParentJoint`, `LocalPosition`, and `LocalRotation`, applied by `Puppet:set_weapon()`.

## v0.14.0 (2026-12-02) — Title Co-op Lobby, 3D Diorama, Control mode & Top-Right Partner HUD (`PROTO 18`)

- **Co-op entry & 3D Lobby from the Main Menu (`ext.lobby`):**
  - `app.UI1010GuiBehavior` hooks (`updateScrollListItem`, `updateItems`, `onSelectItemDecided`) rename the `_SelectType == 7` (`Store`) entry to `"Co-op"` when `cfg.title_coop_menu` is enabled and launch the borderless left-side Co-op Lobby overlay (`ext.lobby_ui`) directly from RE9's Main Menu without needing the developer `Insert` tree.
  - `app.TitleDioramaControllerV2:update` hook freezes `_MainCamera` on our horizontal level basis (`FOV = 45.0`) and displays 3D `Puppet` models (`cp_A100` Grace at center-left, `cp_A000` Leon or Grace at right) with captured standing idle poses (`68`/`84` joints), subtle breathing (`Spine_1`, `Head_0`, `Hip`), and `draw.world_to_screen` overhead cards (`YOU`, `Waiting for a player...`, or `<Partner> (Ready)`).
  - Cleanly restores `UI1010` (`requestWakeup`), `_MainCamera` (`pos`/`rot`/`fov`), and destroys lobby `Puppet`s before `TitleFlowController.onContinue` / `onLoadGame` / `onNewGame`, `fresh` `start_world_load` / `start_new_game`, `me.go ~= nil`, and `re.on_script_reset`.
  - Added `MSG.LOBBY = 46` (`<BBBB`: character preference, perspective preference, ready state) synced across lobby members.
- **Control mode (`cfg.perspective`) & smoothing defaults:**
  - `ext.apply_perspective()` enforces `Story default` (`clearOverwriteMode`), `Third Person` (`setOverwriteMode(..., 0)`), or `First Person` (`setOverwriteMode(..., 1)`) via `app.CharacterManager:get_SwitchPlayerViewChecker()` + `switchProc()`.
  - Default smoothing updated to `send_hz = 30`, `interp_delay = 0.08`.
- **Top-Right In-Game Partner HUD (`cfg.partner_hud`, `ext.hud_draw`):**
  - Renders a compact dark translucent card in the top-right corner with partner Steam name, `[Leon]`/`[Grace]` badge, color-coded HP bar + %, `DOWNED`/`GRABBED`/ping status, and current area indicator.
- **Live stand verification (`game1` + `game2`):**
  - Confirmed `UI1010` `_SelectType == 7` shows `"Co-op"` on both games; entering Title Lobby built both `lobby_p1` (`9 parts`) and `lobby_p2` (`9 parts`) facing the camera (`R_Leg_Foot x = 779.7 < L_Leg_Foot x = 1010.3`; heads at `x = 856.6` and `1393.3`, `y ~ 267`) and synced `MSG.LOBBY` (`char="cp_A000", persp="tps", ready=true`).
  - Host launched `lobby.launch_continue()` from Title Lobby -> cleanly exited diorama (`lobby_open=false, slots=0`) into `Chap3_02`; Guest exited Title Lobby automatically, loaded `Chap3_02` (`hold=false, active=true, phase="playing"`), swapped to Leon (`cp_A000`, `84 joints`), applied `tps` (`is_fps=false, persp_key="105059121248|tps"`), built puppets on both sides, and passed `hud_draw` (`ok=true`).

## v0.15.0 (2026-12-03) — Native In-Game Co-op Lobby, Inventory Give & Native Partner Revive (`PROTO 19`)

- **Native Main Menu `"Co-op"` entry (keeps `Store` untouched) & Native RE9 Co-op Lobby (`UI1010` + `UI0400` + `TitleDioramaControllerV2`):**
  - Removed the separate ImGui lobby window (`ext.lobby_ui = nil`). The Co-op Lobby now runs directly inside RE9's native `app.UI1010GuiBehavior` (`FluentScrollList`) + `app.UI0400GuiBehavior` (`_DescriptionText`) using `UI1010GuiBehavior:updateItems(app.GuiTitleSelectType[], app.GuiTitleSelectType, System.Boolean)` (gated on `TitleFlowController._CurrPhase == 7` and `UI1010.get_IsActive()`) and row lookup via `via.gui.SelectItem:get_ListIndex()`.
  - Inserts `"Co-op"` as a **new 6th Main Menu row** right before `Exit` without overwriting `Store` (`_SelectType == 7`), and hooks `<setupScrollListHelper>b__9_0` / `onSelectItemDecided` (confirm) and `<setupScrollListHelper>b__9_1` / `onSelectItemCanceled` (cancel; note `b__9_2` is `OnSelectItemChanged`).
  - Fixes `TitleDioramaControllerV2` camera/studio positioning: runs `TitleDioramaControllerV2:update()` normally so `mat_TransitionCapture` and studio lighting remain active, overriding `_MainCamera` in the `update` post-hook (`VerticalEnable = true`, `FOV = 52.0`) onto a **dedicated open studio stage bay** (`x = 6.65, y = 0.00, z = 0.22 / -0.68`, separate from the cluttered main-menu desk diorama at `x = 12..14`) with two spawned `via.render.PointLight` studio lights (`re9coop_lobby_key` + `re9coop_lobby_fill`, destroyed cleanly on exit), Grace & Leon standing side by side with minimal overhead cards, `Scene` preset toggling (`Default Studio` vs `Alternate View` camera + `_SpecialTitleResourceFolderObjs`), and Left/Right stepping (`Character`, `Control Mode`, `Lobby Privacy`, `Scene`).
  - Uses `imgui.get_clipboard()` (instead of non-existent `sdk.get_clipboard()`) in **`Join by Clipboard ID`**.
- **Native In-Game Inventory `"Give to partner"` (`app.UI2200GuiContextMenu`):**
  - Hooks `open(app.UI2200GuiContextMenu.OpenParam)`, `setupCommandListGui`, `isCommandDecidable`, `<setupSimpleListHelper>b__67_0(app.GuiSimpleListHelper.OnDecidedParam)`, `onCommandDecided(app.GuiSimpleListHelper.OnDecidedParam)` (`param:call("get_selectIndex")`), and `close` to inject `CMD_GIVE = 15` (`"Give to partner"`) directly into RE9's in-game Inventory context menu (`mode == 0`) for `Heal`/`Ammo`/`Material`/`SubWeapon`, calling `give.drop_item_by_id(item_id)` to spawn the drop for both players. Replaces the ImGui `"Give your partner"` button tree with an inventory tip.
- **Native World Revive Prompt (`GuiInteractIconBridge` + `UI2010GuiBehavior`):**
  - Replaced crouch-to-revive with holding RE9's Interact input (`F` / `E` / `GuiInputController:isHoldDown(1)`).
  - Opens a native 3D world interact icon at `partner_pos + (0, 0.75, 0)` (`via.Position`, `GroupID = 8`, `InputCommand = 1890601913`, `GuideID = ID043`, `LayoutType = 1`, `IsMulti = false`, `HoldGaugeEnable = true`, `HoldGaugeRate = 0..1`) and overrides `UI2010GuiBehavior:lateUpdate` (`<ActionText>k__BackingField` / `_ActionText0`) to show `"Give a hand"` with native hold progress.
- **Fresh-join `loading_world` guard:** Fixed premature 35 s fallback while `start_world_load` is already actively loading a scene (`title_controller() == nil`), extending the in-load wait to 150 s before aborting.
- **Stand & offline verification:**
  - `luacheck.exe` -> `ok`, `globals_check.py` -> `ok`, `test_owner_decision.lua` -> `28/28 cases pass`.
  - Two-game stand (`game1` + `game2`):
    - Verified Main Menu 6 rows (`Store` `st=7` intact, `"Co-op"` at `idx=4`) and **every Lobby button**: `Start a Session`, `Friends (Refresh)`, `Join by Clipboard ID` (invalid + valid `"4242"`), `Character`, `Control Mode`, `Lobby Privacy`, `Scene` (`scene=1 cam=(9.60,1.12,0.50)` <-> `scene=2 cam=(9.15,1.22,1.32)`), `Invite Steam Friends`, `Copy Lobby ID`, `Leave Lobby`, `Back`, `Cancel (b__9_1)`, and `Continue Last Save` (`-> Chap3_02`).
    - Verified dedicated 3D stage spawns `lobby_p1` & `lobby_p2` (`ready`, `c1=(1065,266)`, `c2=(1402,266)`) with `lights=2` while open and `lights=0` on `Back`; `Chap3_02` 2-player (`cp_A100` + `cp_A000`, `tps`, `hud_ok=true`); `UI2200` all 4 hooks bound (`open=true, setup=true, b67=true, dec=true`); `UI2010` opens native `"Give a hand"` (`ic_handle=true, rn_want=true, rn_near=true, offScr=false, msgs=[Give a hand]`) on downed partner and closes cleanly (`ic_handle=false`) on stand-up.

## v0.16.0 (2026-12-07) — 4-Player Lobby & Co-op, Door Softlock Fix, Leon Chainsaw Fix, Boss Sync Fix (`PROTO 20`)

- **Door softlocks fixed (`world.doors`, `GmDoorData`, `GmDoubleDoorV3`, `world.angle`):**
  - Removed the `world.doors[id] and not full` early return in `apply_gimmick` that was blocking live `GmBaseData._IsLock`, `_IsDone`, `_IsOperable`, `_IsInteractable`, `GmDoorCrashData`, `GmMotionData`, and `GmSwitchData` updates for every `GmDoorV3` (including `GmDoubleDoorV3` left/right door leaves). Instead, `apply_gimmick` only skips `app.structure.GmDoorData` (`_ActionRate`, `_TargetRate`, `_IsConstMode`, `_IsMotionFollowMode`, `_IsWarp`, `_IsAutoClose`, `_IsDoubleDoorClose`), while `GIMMICK_NO_UNDO` protects `_IsLock`, `_IsDone`, `_IsInteracted`, and `_UnlockCount` across live updates and prevents transient `_IsOperable = false` / `_IsInteractable = false` on non-completed doors.
  - Tightened `world.angle` (`LateUpdateBehavior`): immediately yields when a door is locked (`get_IsActionTypeLock`), operate-blocked (`_IsOperateBlock`), under local external control (`_IsExternalControl`), or touched locally (`_IsFirstTouch`), releases closed doors within `0.35 s`, and reduces final hold from `30 s` to `2.5 s` (`8.0 s` only when `_IsAutoCloseEnable` is open).
- **Leon Chainsaw (`app.Gm99_086` in `Chap3_10`) fixed:**
  - Excluded `app.Gm99_086Data` from `gim` gimmick sync (`LOCAL_GIMMICK_STRUCTS`) and skipped `app.Gm99_086` bodies in `trigger_index` / `GIMMICK_TRIGGER` replay so picking up, throwing, exploding with grenades, dropping, or suspending the Cursed Chainsaw no longer despawns/corrupts the chainsaw or blocks cutting open doors for teammates.
- **Marie (`cp_C100`) & Stalker (`cp_B800`) spawning and puppet animation fixed:**
  - Added `cp_B800` to `foes.bosses` alongside `cp_C100`; always include full skeleton `F_POSE` updates for bosses regardless of `cfg.enemy_posed`.
  - `puppetize` now keeps sleeping puppets invisible (`set_DrawSelf(false)`) until woken and immediately warps `e.ctx` to the owner's latest pose before showing, eliminating random `SpawnParam` pop-ins; `set_ai` also disables `TurnDriver`, `EvaluateNarrowAreaDriver`, and `LookbackDriver` (`Cp_C100Updater`) and clears `set_DoorCandidate(nil)` (`Cp_B800UpdaterBase`) on puppets, while raising boss grace windows (`2.5 s` draw/pose, `5.0 s` `guard_suspend`, `8.0 s` orphan timeout).
- **4-Player Lobby & Co-op Sync (`MAX_PLAYERS = 4`):**
  - Expanded Steam lobby creation to `4` players (`ext.MAX_PLAYERS = 4`), updated `lobby_tick` / `lobby_draw` / `camera_basis` (`cpos=(10.55,1.15,0.30)`, `FOV=54.0`, `4` spaced stage slots `lobby_p1..lobby_p4`) and overhead cards (`(host)` / `(Ready)` / `Waiting (N/4)...`).
  - Upgraded `foes` (`arbitrate` with `foes.owner_decision_multi`, per-peer `presence`, `skel_sent`, `dead_sent_peers`, `MSG_ENEMY_OWNERS`, `MSG_ENEMY_DAMAGE` to `st.owner_id`), per-peer full initial sync across `gim`, `story`, `box`, `recipes`, and queued `fresh.outs` world transfers, plus multi-partner `life` revive/rescue (`Give a hand` on nearest downed teammate, wipe only when all teammates in chapter are down/dead).
- **Grace Lobby Pose, Door Angle Sync, `Chap3_01` Swap/Inventory & Exception Guards (post-test fixes in `v0.16.0`):**
  - **Grace Lobby T-pose fixed (`IDLE_PRESETS.cp_A100`):** Replaced the wide-splayed A/T-pose stub joints (`Hip->R_Hand/L_Hand` flared ~0.40 m sideways) with captured live in-game standing idle pose joints (`R_Hand dz=+0.27 m, L_Hand dz=-0.27 m` down by Grace's hips, verified matching across `pup.root` and `ch0200` parts).
  - **Door Angle Streaming & Double-Door Unlock Sync fixed (`world.angle_scan`, `world.angle.pending`, `apply_gimmick`):** Fixed the Lua multiple-assignment precedence bug (`local ok, a = ... or false, nil`, which always threw away `_CurrAngle` as `nil`), added initial pre-opened door angle broadcast (`> 5°`), queued early `MSG.DOOR_ANGLE` packets into `world.angle.pending` while doors stream in (`0.5 s` warm-up refresh), and called `GmDoubleDoorV3.updateDoubleDoorState` on double-door gimmick updates. (Note: verified in `Chap3_10` that `Gm08_022 (27.5, 61.5)` and `Gm08_023 (31.5, 61.5)` are vanilla-locked at save load `t=0`, while `Gm01_172` and `Gm01_066` sync bidirectionally `0° <-> ~90°` between Host & Guest and `Gm08_017` syncs `dblLk=false`.)
  - **`Chap3_01` Grace->Leon Swap, Inventory Protection & `InvalidOperationException` Guards:** Fixed `app.PlayerUpdaterBase.setInputControl()` call (`0` arguments instead of `0`) in `run_swap`, guarded `apply_kit` against wiping non-empty inventories with empty character snapshots (`e.g. User01` saved before Leon starts) while invoking `ext.lift_item_bans()`, updated `give.items` to resolve `PlayerEquipment._Inventory` directly, and wrapped transient `get_GameObject` / `get_Transform` / `get_LocalPosition` calls in `pcall` across `refresh_player`, `msg_pose`, `enemies_update`, `world`, and `nametags`.
  - **Lobby `UI1010` Button Lock & Camera Blur (`DoF` / `MotionBlur`) fixed:** `app.GuiFluentScrollListHelper.setDecide` disables `_InputEnable` and `<InputEnableSystem>k__BackingField` before invoking `UI1010.onSelectItemDecided`, so returning `SKIP_ORIGINAL` from `on_item_decided` locked out all subsequent lobby clicks; added `unlock_ui1010_input(ui)` (`setInputEnable(true, true)` + `set_Interactive(true)`) across `call_update_items`, `sync_ui1010_list`, `lobby.exit`, `on_item_decided`, and `on_item_canceled`. Also disabled `via.render.DepthOfField` (`FNumber = 1.8` blurring stage puppets at `~3.9 m`) and `via.motion.MotionBlur` (frame-smear on lobby camera teleport) on `TitleDioramaControllerV2._MainCamera` in `camera_basis` and `ext.lobby_late`, restoring them on lobby exit.
  - **`GmDoubleDoorV3` Parent/Leaf Sync, `Free stuck doors` (`ext.doors_fix`), & NPC Door Push (`ext.npc_doors_late`) fixed:** Fixed `apply_gimmick` to walk up the parent chain (`cur_go -> parent`, up to `3` hops) so updating a child `GmDoorV3` leaf calls `GmDoubleDoorV3.updateDoubleDoorState()`. Fixed `ext.doors_fix` (`stuck_doors` / `fix.run`) after finding that the user's `Chap3_10` save had `Gm08_023 (31.5, 61.5)` (`Gm01_174`/`Gm01_175`) stuck in `_IsConstMode = true` + `_IsLock = true` with `_IsDone = false` (double/push doors set `_IsInteracted = true`, never `_IsDone = true`), and `Gm08_022 (27.5, 61.5)` stuck with `_IsInteractable = false` + `_IsLock = true` while its leaves (`Gm01_172`/`Gm01_173`) were `_IsInteractable = true` with no `GmLockV2`; `stuck_doors` now detects both (`_IsConstMode == true` and `_IsInteractable`/`_IsOperable == false` on `GmDoubleDoorV3` without an active `app.GmLockV2`) and `fix.run` clears `_IsConstMode`/`_IsMotionFollowMode`, unlocks `GmBaseData` + `_LBaseData`/`_RBaseData` + `GmDoubleDoorV3`, restores `_IsInteractable`/`_IsOperable = true`, and invokes `updateDoubleDoorState()`. Added `ext.npc_doors_late` so actively navigating NPC companions (`NavigationSupporter` `State == 1` along `DirectionVector`) push open unlocked, unblocked doors (`GmDoorV3.addForce`, outward tangent sign from `Rotation * (0,0,1)`) in both solo and co-op (`e.g. cp_E600` opening `Gm08_023` by herself just like `Gm08_022`).
- **Verification (`v0.16.0`):**
  - `luacheck.exe` -> `ok`, `globals_check.py` -> `ok`, `test_owner_decision.lua` -> `34/34 cases pass` (28 2P + 6 multi-player 3P/4P & boss cases).
  - Final two-game LAN stand (`task-4084`): verified Lobby Grace idle pose (`Hip=(6.65,0.94,0.62)`, `R_Hand=(6.68,0.86,0.89)`), Host `Gm01_172` push (`90.0°` on both `game1` & `game2`), Guest `Gm01_066` push (`85.4°` -> `89.1°`), `Gm08_017` double-door unlock (`lk=false, dblLk=false` on both), `apply_kit` empty-wipe guard (`before=6 after=6`), Grace->Leon swap (`kind=cp_A000 inv=6`), `Chap3_01` jump, and `0` errors/warnings in both REFramework logs.
  - Lobby UI & camera blur live verification (`task-4176` on `game1`): simulated real `setDecide` clicks sequentially across Co-op -> Friends -> Character -> Perspective -> Scene -> Start Session -> Character in hosted lobby -> Leave Lobby -> Re-enter Co-op; verified `inEn=true sysIn=true inter=true` persisted after every click, `dof=false mb=false` inside the Co-op lobby (restored `dof=true mb=true` on main menu), and `RE9COOP LOG ERRORS: []`.
  - `Chap3_10` `GmDoubleDoorV3` `Free stuck doors` & NPC auto-open live verification (`task-4520` & `task-4674` on `game1` `Continue` save): `ext.doors_fix.poll()` returned `3` (`Gm01_174`, `Gm01_175`, `Gm08_022`); `ext.doors_fix.run()` logged `freed 3 stuck doors (2 you had opened before are unlocked again)`, dropped `poll()` to `0`, unlocked both `Gm08_022 (27.5)` and `Gm08_023 (31.5)` (`dblLk=false`, `isLkDoor=false` on `Gm01_172..175`), and `cp_E600` automatically walked from `(18.42, 51.53)` through `Gm08_022` (`172=90.0°, 173=-90.0°`) AND pushed open `Gm08_023` (`174=90.0°`) by herself through `(35.38, 61.65)` with `RE9COOP ERRORS: []`.

## v0.16.1 (2026-12-08) — Guest Chapter Init, Movement Unlock & Kit Guard (`PROTO 20`)

- **Root causes identified from `v0.16.0` Japanese Steam logs (`Guest_framework_log.txt`):**
  1. `start_new_game` (`has_own_save() == false`) previously called `tfc:call("onNewGame")` before `mg:call("setNewGameSceneName", chapter)` without clearing `_OverrideNextJumpScene` or hooking `LevelFlowManager:requestReset` / `SaveServiceManager:requestNewgame` / `TitleFlowController:onNewGame` into `scene_leaving()`, and `refresh_player()` only checked `go_addr` and joint addresses (never folder-path chapter changes `fchap ~= me.chapter`), allowing `me.chapter` to stick on the outgoing chapter (`Chap1_01` while `MainGame/Chap3_01` loaded in live test `watch_ng_load.py`).
  2. Premature `fresh.phase = "arrived"` on the wrong outgoing scene triggered `skip_cutscene()` immediately before `story.follow`'s `requestGameJump()`, leaving `FadeManager` blacked out for 20 s (`the screen stayed black: faded it in`) and player movement/input locked (`PlayerUpdaterBase.get_IsOccupiedByOther()` / `LevelFlowManager` locks).
  3. `load_kit(host)` ignored `d.chapter`, restoring later-chapter equipment (e.g. `Chap3_01` Hotel gear) into a New Game (`Chap1_01`) or earlier saved chapters, while `fresh_late` lacked a `PLAY_KIT` fallback when entering Leon's chapters (`User01`) with an empty hand inventory.
- **Fixes in `re9coop_main.lua` (`VERSION = "0.16.1"`):**
  - `refresh_player()` re-evaluates `fchap` from `go:get_Folder():get_Path()` every `0.5 s` (outside custom character swaps) and `scene_leaving()` also hooks `requestReset`, `requestNewgame*`, and `onNewGame`.
  - `start_new_game()` clears `OverrideNextJumpScene` / `IsBattleReadyJump` / `FoundFootageJump`, records `fresh.expect_chapter`, sets `NewGameSceneName` both before and after `onNewGame()`, and re-applies `fresh.expect_chapter` inside `MainGameFlowManager.setupNewgame`; `fresh_late` & `story.follow` hold `"arrived"`, `skip_cutscene`, and chapter jumps until `fresh.expect_chapter` arrives or `me.loaded_at` stabilizes (`8 s`).
  - `fade_watch()` triggers at `15 s`, invokes `FadeManager.clearAllFade(0.3, "re9coop")`, and adds an `8 s` stuck-input watchdog (`unlock_stuck_player`: clears `IsLevelFlowInteractLock` / `IsLevelFlowPauseLock`, calls `PlayerUpdaterBase:setInputControl()`, and clears stuck `PlayerOccupyBlackboardUnit` handles when not in a cutscene, pause, downed state, death, or grab).
  - `load_kit(host, target_chapter)` rejects kits from later chapters (`chap_rank(target) < chap_rank(saved)`) or restores into `Chap1_00`/`Chap1_01` from later chapters; `fresh_late` + `MSG.KIT` request and apply `fresh.fill_user` (`PLAY_KIT` for the active character only) if both saved and current inventories are empty outside `Chap1_00`/`Chap1_01`.
- **Verification (`v0.16.1`):**
  - Offline checks: `luacheck.exe` -> `ok`, `globals_check.py` -> `ok`, `test_owner_decision.lua` -> `34/34 cases pass`.
  - Live stand (`game1` + `game2`):
    - `load_kit` live check: `Chap1_01=nil`, `Chap1_10=nil`, `Chap3_01=valid`, `Chap3_10=valid` against a saved `Chap3_01` kit.
    - Case A (`game1` in `Chap3_10` Leon + `game2` joining with stale `Chap3_01` kit and empty `User01`): arrived `ch=Chap3_10 kind=cp_A000 ph=playing u1=5 occ=false fade=false`.
    - Case B (`game1` jumped to `Chap1_01` + `game2` joining with stale `Chap3_01` 3-item kit): arrived `ch=Chap1_01 ph=playing occ=false fade=false ilock=false plock=false`, stale 3-item `Chap3_01` kit rejected.
    - Case C (`game1` in `Chap1_01` + `game2` `via=newgame` path with stale `Chap3_01` kit): `t=8s Chap1_01 arrived via=newgame` -> `t=20s ph=playing cut=false occ=false fade=false ilock=false plock=false`, `GAME1 RE9COOP ERRORS: []`, `GAME2 RE9COOP ERRORS: []`.

## Next steps
- [ ] Two-PC test over Steam (friend with the game): lobby, invite, P2P, puppet both ways.
- [ ] v0.2: muzzle flash / gun sound / flashlight on the puppet (find the game's shot effect call).
- [ ] v0.3: host-authoritative enemies (`CharacterManager:get_EnemyContextList()`), client damage
      forwarded to host.
- [ ] v0.4: doors / pickups / chapter flow follow the host.

## v0.17.0 (2026-12-09) — Direct connection (LAN / Radmin VPN), shared NPCs, JP-tester crash & "Missing file" fixes (`PROTO 21`, net `0.4.0`)

- **Tester report (Japanese Steam version, v0.16.1, 2026-12-09):** host + guest logs and sync reports.
  - **`[Missing file] Character/ch/ch02/0200/15/ch0200_15_000.pfb ...` on screen**: REFramework's overlay for every
    path `Puppet.new` probed (`prefab_candidates`: `<var>0`, `000`, `001..012`). Not regional: the slots without a
    `_000` prefab (Grace 15/45/48, Leon 08/41/44, ch0150-0153 08/09; from `_deps/lists/RE9_STM_Release.list`) and mesh
    variants like `40/03` -> `_030` simply don't exist. Now `_000` (or the known first prefab of those slots) comes
    first and a missing path is remembered (`Puppet.pfb_missing`) and never tried again.
  - **Guest crash `c0000005` at 22:43:27** (15 min after "loading the host's world again", 20 s after going down):
    `System.String.Equals` called from `app.LockOnTargetDriver.onUpdateScanPhase`. `W.decode` wrote
    `sdk.create_managed_string` results into the restored objects (CharacterManager and the other managers) without
    a reference the game keeps; Lua's GC freed them later. Same failure as the per-call empty arrays of v0.12.6.
    Strings are now made once per text and held for good (`perm_string`, `add_ref_permanent`). Not verified in game
    yet (needs a long session after a world load).
  - **`CharacterOccupyBlackboardUnit.clearOccupyTarget` NullReferenceException (guest, 22:15:29)**: the stuck-input
    recovery passed `nil`; it now passes `get_OccupyTarget()` and only when there is one.
  - Host `via.Joint.get_LocalPosition` / `GameObject.get_Transform` InvalidOperationException at 22:27:45: puppet joints
    read the frame the scene changed, inside `pcall` (logged by REFramework, harmless).
  - **Leon's weapons in the inventory that couldn't be equipped** (hospital, after the kit restore): the restore
    added item panels with no `PlayerEquipment` weapon behind them. `ext.sync_weapons` (end of `apply_kit`) maps each
    panel's ItemID to its WeaponID (`app.ItemUtil.tryGetWeaponID(app.ItemID, app.WeaponID)`: the out param holds an
    object pointer, read with `read_qword(0)` + `sdk.to_managed_object`) and calls
    `PlayerEquipment.addWeapon(app.WeaponID, Action<app.Arms>)` for the missing ones (`addInventoryWeapon` and
    `setup` did not make them). Stand: after `removeAllWeapon` on the guest, `sync_weapons` made 3 of 3
    (arm0007/0300/0400; they show up the next frame).
  - **Chap3_10 differences that stayed (flow 2361143535 100/200, `Gm11_001_01._IsInteractable`, lamps
    `_LightCoopIndex`) for 25 min:** a step or a gimmick change the guest's game missed was never sent again. The
    sync check now repairs: when the host answers (or asks), it sends the guest its flows that are ahead
    (`STORY_FWD`, forward only) and the differing gimmicks whole (`gim.resend`, the join-time queue). Stand: guest
    flow set back 300 -> 200 and a lamp changed by hand (sent nowhere); one sync check -> host "sent your partner 1
    story step(s) and 1 gimmick state(s)", guest back at 300 and the lamp at the host's values, next check 0 / 0.
  - **Controls lost after the fuse (menu and inventory still worked):** not reproduced (the fuse `it60_00_040` lies
    on an upper floor the stand couldn't reach by warp). The input-lock watchdog (`LevelFlowManager` interact / pause
    lock, `IsOccupiedByOther`) only ran for 2 minutes after a scene change the mod made; it now runs the whole shared
    session too and lets go after 30 s outside cutscenes, and the Insert menu has **Unstick my controls**.
- **Host crash `c0000005` on the stand (2026-12-09, 5 s after a cutscene skip in Chap3_10):** `apply_damage` from the
  partner's kill -> `HitPoint.addDamageHitPoint` -> `Cp_B000Updater.onDeadEquip` -> `Equipment.removeWeapon` ->
  `MeshController.transmissionPropertyChanged` -> `List<ITimelineEventActorItem>.get_Count`: the doctor of the scene
  was still being taken out of it. The partner's damage and kills (`apply_damage`, `kill_step`, `requestKill` of a
  dead one) now wait while a cutscene plays here and for 5 s after (`ext.cutscene_near`; kills try again).
- **Doors in Chap3_10 shut again on every load, the nurse (cp_E600) stopped at Gm08_023:** the player's save holds
  the old scene holds (`Gm01_174/175 _IsConstMode` + locks, see v0.16.0); "Free stuck doors" fixed them only until
  the next load without a save. Now `ext.doors_fix.auto_late` frees them once per load, 8 s after the game settles:
  the host (or alone) the v0.16.0 way, a guest only its own holds (never sent; the locks come from the host). Stand:
  host "freed 3 door(s) ... (2 unlocked again)", guest freed its 3 holds, the doors matched, the guest's nurse
  walked through Gm08_022 and Gm08_023 by herself.
- **Shared NPC companions (`ext.npc`, `MSG.NPC` 47 on the enemy channel, `PROTO 21`, `cfg.npc_sync`):** each game
  used to run its own nurse (stand: host's by the elevator, guest's leading the guest to Gm08_023). Now the host's
  game runs every NPC of `CharacterManager.<NPCContextList>` and sends it 15 times a second to the players in its
  chapter: place, facing, `NavigationSupporter` state / direction, and its skeleton with a hash of the joint names
  (cp_E600: 78 joints). A guest's copy with a fresh state becomes a puppet: `set_ai` off plus `NPCActionDriver`,
  `CharacterRoleActionDriver`, `NPCLockOnTargetDriver`; warped (`requestWarp`) before animation, posed after it.
  In a cutscene (either side) or with no word from the host for 2 s, it gets its own AI back.
  - Doors: a puppet pushes none (`ext.npc_doors_late` skips it; its pushes fought the host's angles and swung
    Gm08_023's leaves the other way). The guest's copies of doors the nurse went through swung shut by themselves
    once the host's angle stopped coming, while the host's nurse kept hers open: a door drive with a puppet within
    2.5 m holds the host's angle until the host's door moves again; when the host's game locks the door behind her
    (Gm08_023: ActionTypeLock + lock, a locked door's angle isn't sent) the guest's is shut too.
  - Stand (Chap3_10, 4 runs): guest standing next to the nurse, host away -> both nurses stay at (18.4, 51.5);
    host walks up -> both lead to (29.6, 61.5), through Gm08_022 and Gm08_023 to (44.8, 61.4) / (50.4, 63.4), the
    same place in both games within 0.3 m; door leaves Gm01_172..175 the same in both at the end. Guest: 1 puppet,
    ~1300 states received, warped and posed every frame, no errors. Not tested: cutscenes with the nurse, NPCs in
    other chapters, 3-4 players.
- **The partner's weapon on their copy: not seen, or at an odd angle ("broken animation", user on the stand):**
  `Puppet:set_weapon` looked the weapon's parent joint up in `self.jmap`, a list by joint number, with the joint's
  name, so it was never found and every weapon went to `R_Wep` with the local offset it had from its own joint. A
  weapon that isn't in the hand (Leon's hatchet `arm0300` / `wp4000` on `C_HipWepChainA_0_1`, a pistol coming out of
  the holster on `R_Prop_Hip_A`) stuck out of the copy's hand or sat inside its body. Now the joint is looked up by
  name (`self.jnames`, the copy's 84 joints include `R_Prop_Hip_A`, `C_HipWepChainA_0_1`, `L_Wep`); a joint the copy
  doesn't have puts the weapon in the hand with no offset.
- **The copy's weapon now moves its own parts (slide, trigger, magazine, cartridges):** the weapon is a bare mesh
  with the same bones as the real one (22 for `wp0111`, 26 for `wp0102`, 4 for `wp4000`) that stayed in their rest
  pose. Each pose (`msg_pose`) now ends with the weapon bones that are off the pose they had when the weapon came
  into the hand, and for 1 s after one goes back (`me.weapon_bones`: marker `0x57`, bone count, then index,
  position in 0.1 mm, rotation); the copy sets them (`Puppet:set_weapon_bones`) when its weapon has as many bones,
  and puts the ones no longer sent back to rest. A still weapon adds nothing to the pose. The copy's weapon gets
  its bones only once it has been drawn on screen (none before: it waits). Stand: the guest fired three shots and
  reloaded; on the host's copy the slide went back (z 0.0644 -> 0.0375), the trigger turned (x 0.153, 0.125) and
  3-6 bones moved during the reload, 22/22 bones.
- **The copy's weapon was missing or sunk into the palm:**
  - The guest saw no weapon on the host's copy. The model made for the copy while the host's world loaded never
    loaded (`MaterialNum` 0, no bones). The copy now takes our own loaded model when we carry the same weapon,
    and a weapon with no bones after 2 s is made again (up to 3 times).
  - The host saw the guest's weapon deep in the palm. The pose carries only rotations, and the animation moves
    the weapon's joint `R_Wep` by about 8 cm (`-0.073,0.037,-0.005` for the pistol). The weapon-bone block of the
    pose (`0x57`) now starts with that joint's position, and the copy sets it.
  - Stand, normal join: both copies 22 bones, `R_Wep` within 1 mm of the real one, pistol in hand both ways.
- **The guest couldn't draw a weapon after a fresh start:**
  - The title menu now and then ignores Continue (the stand's host too). After 35 s the guest gave up on the
    host's world and started the chapter fresh. The story steps caught up from the host only set flags, so the
    opening's `Calm` mood request (`MentalStateDriver`, weapon put away) stayed, and the change to the pistol
    hung (`PlayerEquipment._isChangeEquipWeapon` true, `EquipWeaponID` Invalid).
  - Continue is now asked again every 10 s, up to 3 times, before the fallback (45 s).
  - The sync check carries the mood requests. The guest lets go of the ones the host no longer has, and after a
    fresh start the first check runs at 5 s instead of 60.
  - With `Calm` gone the change still hung there: a second cause, not found. As a way out, a guest whose weapon
    stays stuck for 15 s after a fresh start goes back to the menu once and joins again through the host's world.
    Not tested on the stand: the fresh start didn't come up again.
## v0.17.1 (2026-12-11) — Story steps that crossed, NPCs follow the nearest player, one enemy health, 3-player cutscenes, key item copies (`PROTO 22`, net `0.4.0`)

- **Cutscenes played several times with three players (v0.17.0 tester, prologue flashback FF_01):**
  - A game played a partner's story cutscene (`CUT_PLAY`) unless it had played it itself in the 10 s before
    the message. Each game's own story then started the same scene later (a long one: more than 10 s), sent it
    again, and the others played it again. After the flashback all three stood frozen: the level flow's
    interact lock came back every 8 s after the watchdog let it go (the host's log, 23:42-23:46), right after
    a partner's scene had played and been skipped there.
  - Now a scene played here in the last 10 minutes (ours or a copy) isn't played from a partner's word, and
    no copy starts while another scene plays.
  - Our own story starting a scene we've had as a copy is skipped at once with the game's own skip (the story
    gets its end) and not sent. Only a scene we sent ourselves counts as sent: one the host played before the
    lobby opened still goes out.
  - Stand (Chap1_01, 2 players): the host played 111000 and the guest copied it. The guest's own start of it
    was skipped ("skipped a cutscene you've already seen with your partner") and not sent, and the host
    didn't play it again.
  - The freeze itself wasn't reproduced.
- **The wire cutters hung in the air after a partner cut the wire (v0.17.0 tester, prologue):**
  - The wire on the hotel door is a lock opened with an inventory item (`Gm02_026`, `app.GmUseKeyItemV3`).
    Its staging shows the item (`_ItemObj`: the cutters `sm90_096_00`, with their own motion; on the key door
    `Gm02_044` the key `sm90_103_00`), and the end of the using player's action hides it. When a partner used
    it, the lock's state and motion came here, showed the item, and nothing here ended to hide it.
  - Now an item shown for 4 s by a lock that our player isn't holding (`_OccupyHandle`, `_CurrStagingParam`)
    is hidden. Staging that keeps the item on purpose (`_IsKeepItemDraw`) is left alone.
  - Reaching it on the stand: the new game's main flow `Chap1_01_Main` (murmur3 UTF-16, seed -1: 2074505493)
    set step by step with `requestChangeProgressiveNumber`, skipping cutscenes. 300 takes the player to the
    alley and 700 into the hotel lobby; warps then work in short hops (upstairs after 1000). Pushed too far,
    the host died.
  - Stand (2 players, hotel): both games listed the two lock items. On the guest, both shown were hidden
    after about 4 s. On the host, the key shown while its lock menu was open (lock occupied) stayed up past
    7 s, and was hidden once the menu closed.
  - A real cut wasn't done. The cutters are `it60_00_076` and can be given with `addPanel`. With the story
    pushed forward step by step, the hotel isn't in a state where the wire can be cut: upstairs is only half
    loaded, the host can't get up there, the lock's menu doesn't open, and standing on the landing
    (-60.1,4.5,84.4) brings a game over (`OccurrenceInfo_OnDecideGameOver`, with HP full and invincible).
    "Continue" then loads the latest save, which is the player's own save, since the stand blocks saves.
- **A key item given twice to the guest (found on the stand):**
  - The guest's hands held 5 copies of Grace's photo (`it60_00_083`), one more for each new co-op start
    with the same host, until the inventory was full.
  - The cause: a guest's things are kept per host (`re9coop_coop_<host>.json`) and put back on joining
    ("your things from the last co-op session are back"). Then the host's story reaches the point where
    the game hands that item out, and gives it again. The next save of the things keeps the extra copy.
    Any rejoin, game over or "Restart" that goes back to before such a grant does the same.
  - Now the key items in the hands right after the things are put back are the count to keep. A key item
    from those things that shows up once more is taken out again (checked every 2 s), unless a pickup from
    the floor (`notifyPickupped`, 5 s) or the item box (10 s) just happened. Key items the things didn't
    hold are left alone.
  - "Key item": `_ItemCategory` or `_ItemSortCategory` is KeyItem (the photo is category Other, sorted
    as a key item).
  - Stand (kit with one photo, new game, story stepped to 500): before, the guest ended with 2 photos.
    Now: "the story gave you it60_00_083 again ...: took the extra copy out (1)", one photo left. The wire
    cutters given afterwards (not in the kit) stayed.
  - Copies already saved in a guest's things (before this fix) stay.
- **Prologue: the photos on the bed did nothing (no flashback) when the guest made the discoveries.** Two games
  that step the same story flow at the same moment crossed: the guest walked into the hotel lobby (main flow
  2074505493, 700 -> 750) while the host's game, its player far behind and warped there, stepped 700 -> 400. Each game
  took the other's step (the guest back to 400, the host on to 750), and from then on the guest's next steps were
  undone the same way. The photos' investigation (`Gm11_003`, CRPoint1) only sets its gimmick to progress 1; the story
  never reached the step that reacts to it (stuck at 760, a game alone is at 1100 there).
  - Fix (`apply_story`): a step back from the host on a flow our own game stepped less than 10 s ago, to the value we
    still hold, is that crossing: the guest keeps its step ("story: kept your step ..."), which reaches the host and
    moves it on. Older or other steps back from the host are still taken (checkpoint loads, the game's own rewinds).
  - Stand, with a flow log on both games: before, 760 for good and the photos silent. After, the crossing happened 6
    times on the way, both games reached 1200 and the flashback played; all 637 flows equal.
- **Flashback (FF_01): the guest's NPC stood somewhere else.** The guest's copy of cp_E700 played its own event
  motion (1100, root in the world) and was put back up the stairs every frame, past the warp to the host's place
  (the host's copy stood by the players in 1300). Turning off the guest's SequenceTrackUpdater, Cp_E700Updater,
  AdjustTerrain, MotionFsm2 or the TimelineEventActorNpc changed nothing; with `via.motion.Motion` off it stood at
  the host's place. Fix (`npc.late`): after animation a puppet is set again to the host's place and facing.
  Stand: the guest's NPC stands where the host's does.
  - Not a bug, but worth knowing: the NPC follows and waits for the host's player only. When the host went back
    down the stairs, flow 2650085793 went 400 -> 300 (the game's own) and the NPC came back down to wait; it led on
    once the host walked ahead.
  - After the flashback (story 1800), no freeze and no repeated cutscenes. The enemy that comes next killed both
    players; the game-over Continue went back to the stand's last save (blocked saves), the guest followed.
- **NPCs follow any player, not only the host's (`PROTO 22`, `MSG.NPC_OWNERS = 48`).** An NPC is run like an enemy
  by the player nearest to it: the lobby owner decides twice a second (3 m of hysteresis, a downed player never
  gets it, no change during a cutscene) and sends the list to everyone in the chapter. The owner's game runs its AI
  and sends it 15 times a second; every other game shows a puppet (pinned after animation, see above). The NPC
  leads, waits for and reacts to its owner, so a guest who walks ahead takes it along.
  - Stand (Chap3_10, the player's save, nurse cp_E600): host 9 m away, guest put next to her -> the guest's game
    took her within 0.5 s and she led the guest to the doors (18.4 -> 29.6); host's copy followed (same place).
    Host put next to her, guest away -> back to the host, she went on leading. No errors in either log.
- **One health for every enemy:** a copy now follows its owner's health all the time (down only, every 0.25 s; the
  death still comes over as before). It used to keep full health until the enemy changed hands. Stand (Chap3_10,
  cp_B000, 580): 200 damage on the host's (owner's) -> the guest's copy 380; 100 on the guest's copy -> sent to
  the host, both 280.
- **Chapter sweep after these changes (`tools/stand_sweep.py`, the two stand games, host jumps, guest follows):**
  0 story flows differ in every chapter both games reached (Chap1_01, 1_10, 3_01, 3_02, 3_03, 3_0304, 3_05, 3_06,
  3_10, 3_20, 3_40, 4_10, 4_1020, 4_30, 4_40, 4_4050, 5_02, 5_10), 0 items, 0 enemies, no mod errors; 1-3 gimmicks
  (objects present on one side only, one `_ControlIndex`). Not reached by test jumps, as before: Chap1_00, 3_04 (both
  players died on landing), 3_324 (the sweep looks for the folder name; both were there and caught up), 4_00, 4_20,
  4_50, 5_03-05 (hang even with one game), ff_01, ff_02. The prologue and FF_01 were played by hand this session.
- **Direct connection (no Steam): `re9coop_net` 0.4.0, `direct.cpp`:** UDP to the host's address (default port
  27450). JOIN/WELCOME/REFUSE, roster every second, PING/PONG, DATA with per-link reliable sequence numbers, ACKs
  (in-order up to + early ones), resends (150 ms + 2x ping, window 384), messages split into 1150-byte pieces sent as
  consecutive reliable datagrams; the host relays guest -> guest messages (src kept). Up to 3 guests, 15 s timeout.
  A direct host's "lobby id" is `0xD1 << 56 | ip << 16 | port`, so `net.join(id)`, Copy/Join by Clipboard and the
  reconnect code work unchanged; `net.join("26.1.2.3:27450")` also works. Our id in direct mode is a random number
  kept in `reframework/data/re9coop_direct_id.txt` (two games on one Steam account are still two players).
  - Lua: `ext.host_direct`, `ext.join_any`, `ext.direct_addrs`; title lobby rows `Start a Direct Session (LAN /
    Radmin VPN)`, `Join by Clipboard (Lobby ID or IP)`, `Copy Your Address`; Insert menu section with port, name,
    address; `Start a Session` falls back to a direct session when Steam isn't available; `cfg.last_direct` for
    reconnecting.
  - Offline test `tools/direct_test` (host + 2 guests on 127.0.0.1, 15 % of datagrams dropped): all three PASS —
    300/300 numbered reliable messages in order each way and guest -> guest through the host, a 300 KB message intact.
  - Checks: `luacheck` ok, `globals_check` ok, `test_owner_decision` 34/34. In-game test of the direct mode on the
    two-game stand: not done yet.

## v0.17.2 (2026-12-14) — Story key items shared to every player in the chapter (`PROTO 22`, net `0.4.0`)

- **Key items from the story went only to the player who played the scene (3-player tester report, stand).**
  In the prologue hotel, Grace's photo (`it60_00_083`) and a key (`it60_00_089`) went to Guest2, who made the
  discoveries; the host and Guest1 never got them (the story steps came over, the items didn't). Fix
  (`ext.keys_gui`, inside the GUI update, once a second; `MSG.KEY_GIVE = 49`): a key item that shows up in our
  hands with no pickup (5 s) or item box use (10 s) just before is the story's; its name goes to everyone in the
  chapter, and a game that doesn't hold one gets it once ("<name>'s story gave you ..."). Older versions ignore
  the message (no `PROTO` change).
  - 3-player stand (third game `E:\RE9coop_stand\game3`, hard links like game2; direct connection on
    127.0.0.1:27450; guests' old kits put aside): new game, all discoveries by Guest2 -> host and Guest1 got
    083 and 089 within a second, one each, no doubles.
- **The photos on the bed with three players (same 3-player stand, discoveries by different players, then by
  Guest2):** the flashback started; main flow 1200 in all three games; the crossing guard kept Guest2's step 5
  times. The v0.17.1 fix holds with three.
