# AmiNotis QA

Run `make check` on the host. It exercises duplicate IDs, scoped instance
keys, replacement and renewed attention, snapshot-safe acknowledgement,
paging, full unread history, read-first eviction, ISO-8859-1 data, DND,
expiry and independent application totals, exact source filters and registered actions.

On native AmigaOS or FS-UAE assign the executable drawer to `AmiNotis:`.
Run the following with a fresh service and optional history disabled.

```text
Run >NIL: AmiNotis:AmiNotisService
Wait 2
AmiNotis:AmiNotisNativeQA
AmiNotis:AmiNotisNotify APP QA SOURCE A ID job TITLE "Copying" TEXT "50%"
AmiNotis:AmiNotisNotify UPDATE APP QA SOURCE A ID job TITLE "Copied" TEXT "Done"
AmiNotis:AmiNotisNotify STATUS
AmiNotis:AmiNotisNotify HISTORY
AmiNotis:AmiNotisNotify WITHDRAW APP QA SOURCE A ID job
RX AmiNotis:Rexx/PostExample.rexx
AmiNotis:AmiNotisNotify STOP
```

The native QA binary uses two SDK clients and checks discovery, a concurrent
arrival during acknowledgement, a watch reply, and cancellation of a parked
watch. It also disconnects a reader, marks one event read and dismisses
another through a second client, then checks the old watch cursor and the
reconnected snapshot. Repeat with a fresh process for each run.

For the native AmiRocket fixture, set `AmiNotis/AmiRocket` to
`AMIROCKET.2` in ENV, then start a fresh service with an empty inbox and run
`AmiNotisRocketQA`. The test exercises the actual ARexx transport and checks
the initial baseline, a native subscription hint, independent counts,
disconnect and a new baseline on reattach.

Manual scenarios for release QA:

- Launch Dashboard before Service. Start, stop and restart Service from
  Preferences. Check the dashboard reconnects and preserves selection on
  ordinary updates. Exercise on planar and RTG with larger Workbench fonts.
- Post while typing in a different application. Check the popup does not
  activate and expiration leaves the inbox entry. Toggle DND and test the
  configured system alert. Exercise high volume and history capacity.
- Run two AmIRC instances, exercise each hook and check the source filter
  and Open button. Verify existing event scripts still work.
- Attach AmiRocket to a nonzero total, increase it, disconnect, restart,
  then post another event. Verify source count/health and local inbox count
  separately. Simulate a held ARexx request and check other senders work.
- Enable persistence, post, allow a batch write and restart. Test a damaged
  current file with a valid backup and enforce disk-full or write protection.
- Run Installer with and without BOOT on a disposable Amiga volume. Reboot
  and check the startup icon. Reinstall and check settings are preserved.
- For an upgrade, install the published 0.1 package, enable saved history
  and boot startup, leave the gateway running, and post one read and one
  unread event. Customize each installed app icon. Update using 0.2 and
  verify the running state, icons, boot option, and both read states.
  Uninstall, verify the boot entry and executables are gone, reinstall,
  and verify that shared history can still be restored.

To repeat the upgrade scenario, assign `Old:` to the extracted 0.1 drawer,
`New:` to the extracted development drawer, and `QA:` to a writable
fixture drawer containing `AmiNotisPersistQA`, `UpgradeQA.amiga`, and a
custom `Custom.info` that differs from the bundled app icons. Execute
`QA:UpgradeQA.amiga` on a clean, disposable guest. Compare both exported
`Updated*.info` files byte-for-byte with `Custom.info`.
- With the future NovaDock consumer, post while NovaDock is stopped and
  start it afterward. Compare its badge and dashboard against the same
  service load and check reconnection during a restart.

## Persistence and low-memory QA

Use an isolated Amiga or emulator with an empty AmiNotis history. Build
`make native-qa`. Keep `AmiNotis:` assigned to the runtime directory.

With the service stopped and Save history off, run `AmiNotisBench`. It
starts and stops standard and low-memory configurations and restores the
previous memory preference. It prints the change in free public memory,
time from posting to a visible popup, and presenter/writer wake counts
during a two-second idle window. Public memory is a whole-guest snapshot,
and a single popup latency is a smoke measurement. Keep the Workbench screen
and other running apps the same between comparison runs.

With Save history on and an empty inbox, run the following to exercise
clean-stop persistence and manual restore.

```text
AmiNotisPersistQA
AmiNotis:AmiNotisNotify STOP
Wait 3
Run >NIL: AmiNotis:AmiNotisService
Wait 2
AmiNotisPersistQA RESTORE
```

Sample on the isolated 68000 AmigaOS 3.2.3 emulator:

| Profile | History slots | Popups | Public memory delta | Post to visible popup | Presenter/writer idle wakes |
|---|---:|---:|---:|---:|---:|
| Standard | 64 | 3 | 745,056 B | 707 ms | 0 / 0 |
| Low memory | 24 | 1 | 477,720 B | 129 ms | 0 / 0 |

The preset saves 40 event records in the service allocation when the saved
inbox fits. The public-memory and latency columns reflect one sequential
emulator run and include guest load and cache effects.

## Native desktop and soak

- `AmiNotisUIQA` loads the installed About icon, writes the diagnostics
  report to the Amiga clipboard, reads back FTXT, and checks Workbench
  window and menu bounds. Post an entry titled `Private UI QA token`
  before running it to exercise the privacy check.
- For the restart soak, use an isolated guest with Save history off and
  stop the service first. Run `AmiNotisSoak 12` for 12 cycles. Each cycle
  starts the real service and workers, measures a visible popup, posts from
  multiple source instances, reconnects SDK sessions, marks the inbox read,
  stops the service, and records free public memory and the largest free
  block. The fixture accepts up to 100 cycles.
- `AmiNotisLiveQA` probes already running real AmIRC and AmiRocket clients
  through their local ARexx ports. Configure AmiRocket discovery in
  AmiNotis before starting the service. The fixture checks the adapter
  summary and dispatches an AmIRC SHOW request. Test real server sessions
  and hook behavior separately.
- To verify independent mute persistence, disable Save history, start with
  a fresh service, run `AmiNotisPersistQA`, stop and restart, and run
  `AmiNotisPersistQA VERIFYMUTE`. This verifies that no inbox entry was
  loaded and that the source still suppresses its popup.

Observed soak sample on the 68000 guest (AmigaOS 3.2.3): eight completed
cycles. Cycles 3–8 settled at 660,768 bytes free after shutdown except
cycle 7, which recovered on cycle 8. The largest public block ended at its
initial 374,272 bytes. Popup latency in this sample was 357–1,489 ms.
These are whole-guest measurements and the run is too short to rule out
long-term leaks.

The 1280×720 RTG guest confirmed dashboard and Preferences window bounds,
the About icon asset, and a private-content-free clipboard round trip. It
also confirmed independent mute persistence and consumed the real AmiRocket
DOCKSTATUS result. The official AmIRC 3.9 application did not register its
ARexx port in the isolated guest, leaving the live hook and SHOW unverified.
The Workbench Installer wizard completed a clean install on the 68040
guest and a second run launched from the packaged Install icon. The
installed Preferences icon matched the bundle and staging files were removed.

After the compact layout and memory adjustments, the separate dashboard and
Preferences window checks both passed on the 640×256 planar Workbench.
The clipboard FTXT round trip and About icon load also passed there.

## Advanced inbox and upgrade QA

`AmiNotisAdvancedQA` registers a labeled action, posts two events, selects
the action by key, verifies delivery of its item ID, tests bulk dismiss
and undo, queries adapter status, and erases history. Run only in an isolated
guest because it clears the inbox and saved history. The 68040 guest passed
the fixture and confirmed that the recovery file was removed.

On a disposable 68000 install, a replacement package with a valid Hunk
executable that exited before publishing the service port triggered rollback.
The original service responded after recovery, the startup shortcut
remained, and the standard native SDK smoke test passed.

On the 68040 guest, the recovery fixture restored the previous service and
boot entry after an interrupted commit. Resume recovered an interrupted
staging attempt, completed a fresh upgrade, and removed the staging files.
The native settings transfer fixture passed an export and import round trip
with multiline source rules.

## Subscriber recovery and notification burst

Run `AmiNotisRecoveryQA` on a disposable guest with the service stopped.
It configures quiet hours, posts to a group, checks watch resync across
missed revisions and restart, verifies the saved group count, ends quiet
hours, and checks that the restored digest appears once. All checks passed
on the emulated 68040. A separate install smoke test confirmed that the
installer copied the SDK subscriber and that it printed filtered snapshots
and received posts in two successive service sessions.

On a fresh guest, enable Save history and run `AmiNotisBench BURST` with
the service stopped. The fixture starts the service, checks that the
dashboard opens, and queues 16 posts from four source instances. It samples
public memory and times replies, the first visible popup, the empty
presentation queue, and the next successful history save.

| Amiga 500, 68000, AmigaOS 3.2.3, 4 MiB Fast RAM | Observed |
|---|---:|
| Posts stored | 16 of 16 |
| All post replies | 473 ms |
| First visible popup | 719 ms |
| Presenter queue drained | 1.62 s |
| History save observed | 11.62 s |
| Steady public memory delta | 819,720 B |
| Peak sampled public memory delta | 897,544 B |
| Posts omitted from popup queue | 8 |

The guest used a clean Workbench startup. Memory figures include the
dashboard and workers and reflect sampled whole-guest usage relative to
the prelaunch baseline. The history measurement includes the writer's
debounce interval. The presenter limit accounts for the eight omissions
while all 16 notifications remained in the inbox.


## Desktop polish and migration

A native upgrade removed a recognized old Preferences executable and
copied the customized icon into `SYS:Prefs` while retaining the original.
The Amiga 500 burst fixture reported one completed dashboard snapshot
across four history pages, plus one source page, for 16 posts. The native
ARexx interpreter accepted all three hook branches with a test AmIRC
host context and the service inbox received three events. The live client
did not publish its ARexx port in the test guest.

## Action example, inbox priority and preview

On the 68040 guest, a Shell preview listed the target paths without
creating the destination or installing Preferences. A subsequent install
copied the action example. Retry completed the same demo card at 100%,
and Open log returned the expected entry before and after a service restart.

The host store tests cover the two reserved inbox slots, error admission
when the inbox is full, and the transition into the Completed jobs view.


## Bridge and client separation

A disposable Amiga 4000 guest accepted a test post with the gateway
running and no popup client port. Its Preferences window showed the bridge
controls only. The Dashboard iconified to a Workbench AppIcon and reopened
on double-click with its inbox intact.

## Shell logger

On the emulated 68040, the packaged installer installed AmiNotisLog.
The Shell fixture posted words, replaced an event by ID, read multiline
file input and redirected standard input, and verified the three resulting
entries and severity through the Exec SDK. Oversized input was rejected.

## 0.2 low-memory measurements

For a combined restart soak, use a clean disposable guest and enable
`AmiNotis/SaveHistory` and `AmiNotis/WorkbenchToasts` in ENV. Leave the
gateway stopped, open Dashboard, and run `AmiNotisSoak 24 HISTORY`.
Iconify and restore Dashboard while the fixture runs. The fixture sends
19 events per cycle, checks popup visibility and unread counts, and
verifies history restoration on each subsequent gateway start. On a
failure, preserve the guest and record the task, fault address, and
last completed operation before rebooting.

On an emulated Amiga 500 with a 68000 and 4 MiB Fast RAM, the standard
configuration used 458,568 bytes of public memory and the low-memory
configuration used 423,432 bytes, a reduction of 35,136 bytes. Both reported
zero presenter and writer wakes in the two-second idle sample. The single
popup samples were 133 ms and 148 ms respectively. These are whole-guest
measurements from one run. A subsequent 16-post burst stored all 16
notifications and omitted eight popups. All post replies arrived in
758 ms. The first popup appeared after 1.12 s.

Run `AmiNotisBench FULL` on a clean guest with the service stopped and
history saving disabled. It fills the active history capacity, then records
SDK snapshot timings for the full inbox, a one-match search, and a full
refresh. Those timings exclude Workbench redraw time. For redraw timings,
set `AmiNotis/MeasureRedraw` to 1 in ENV before opening Dashboard and
read `RAM:AmiNotis-redraw.log` after refreshing. The log measures rebuilding
the list and updating the GadTools list view, excluding SDK paging.

On a disposable guest, use `tests/StorageFailureQA.amiga` to block the
history staging path after a baseline save. Inspect `failed.txt` and
`recovered.txt` in QA: and compare `baseline` with `during-failure`
byte-for-byte. `after-recovery` should contain the new notification.
The fixture exercises a staging write failure and does not fill the volume.
On the 68040 guest, the gateway reported `storage=failed` while the
staging path was blocked and returned to `storage=enabled` after it was
cleared, without restarting. The Dashboard subsequently built and
redrew the two-row inbox in 1.35 ms.

To isolate a Workbench failure, start with an empty inbox and run
`AmiNotisUIQA` to check window startup. In separate clean boots, test
Dashboard with preloaded entries, gateway restart with Dashboard open,
and installer maintenance. Log the last completed action, task name
and exception code before restarting the guest.
