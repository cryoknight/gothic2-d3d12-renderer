# Phase 1A acceptance (D3D7 on D3D12, `[Renderer] Mode=d3d12`)

Exe: community 2.6 fix + LAA (checksum 0x008A3EA9). GPU: RTX 4060 Ti. 1920x1080 borderless on a 1920x1080 desktop.

## Reference comparison (step 1-2)
Reference set (Mode=gog, 1280x800) in `system\gothic_d3d12_snapshots\reference-gog\`:
menu `080139-014`, market `080248-692`, inventory `080251-048`, dark interior `080411-464`, dialogue `080421-958`.
d3d12 set: menu `080559-305` (imgdiff mean error 0.09), market `080712-856`, inventory `080715-879`,
interior `080744-941`, dialogue `080754-061` (camera differs; checked by eye: textures, fog, lighting, HUD match).
The intro video cannot be snapshotted in gog mode (not presented through the primary's Flip).

## Fixes found in the sessions
| Finding | Fix | Test |
|---|---|---|
| gog-mode snapshots black (GDI cannot see D3D9 fullscreen) | read GOG's back buffer at Flip | test_capture_back_buffer_through_d3d7, test_patch_vtable_slot |
| window bordered at desktop resolution (no SetDisplayMode) | fullscreen coop alone makes the window borderless | test_fullscreen_without_mode_change_is_borderless |
| videos unscaled in the top-left corner | BinkCopyToBuffer import hooked; frame stretched on unlock (scaleVideos) | test_video_frame_is_stretched_on_unlock, test_fit_rect_keeps_aspect |
| Gothic takes focus back after alt-tab | Gothic2.exe's SetForegroundWindow / AttachThreadInput / ShowWindow / SetWindowPos imports refuse to activate while another program is in front (after the game has been in front once) | test_focus_grab_policy, test_focus_guard_show_window_does_not_activate_when_refused, test_patch_import_redirects_calls |
| no 16:9 modes in the video menu | Gothic's own filter: Gothic.ini `[INTERNAL] extendedMenu=1` | (game setting; README) |

## Checklist (step 4)
| Item | Result |
|---|---|
| Menus | OK (user, sessions 1-3) |
| Intro / logo videos | OK, fill the screen (user, session 3) |
| Gameplay outdoors (Khorinis market) | OK (session 1) |
| Gameplay indoors (dark interior) | OK (session 1) |
| Inventory | OK (session 1) |
| Dialogue subtitles | OK (session 1) |
| Colours / brightness | colours OK (user, session 2) |
| Borderless 1920x1080 | OK (user, session 3) |
| No crash, no `unimplemented` in the log | OK (sessions 1-3; only SmartHeap first-chance AVs at quit) |
| Loading screens | OK (user, session 4) |
| In-game cutscene video | not reached; the same Bink path as the intro (OK) |
| Save + load | OK (user, session 4) |
| Alt-tab out and back twice | OK (session 4: coop NORMAL -> FULLSCREEN twice, borderless restored). The game pulling focus back is Gothic's own (SetForegroundWindow/AttachThreadInput, also with GOG's wrapper); focus guard added, see below |
| Brightness slider | OK (session 4: gamma ramp follows the slider) |
| Frame rate not below GOG's wrapper | OK (user: smooth) |
| Quit cleanly | OK (session 3) |
