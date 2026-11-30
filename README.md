# AmiNotis

A standalone notification service, native inbox and SDK for Classic AmigaOS
3.0 or later on a 68000. AmiNotisDashboard and other frontends use the same
service-owned history. NovaDock can use the SDK independently of the dashboard.

## Start on AmigaOS

Extract the runtime LhA archive to a temporary drawer and open **Install**
from Workbench. The interactive Installer asks for a destination and whether
the service should start with Workbench. From Shell, use `AmiNotisInstall`.
Upgrades stage and validate the incoming files before stopping the service.
The installer probes the replacement and rolls back the installed files and
boot setting if the probe fails. A previously running service is restarted.
The installer uses `.an-stage` and `.an-prev` beside managed files. After a
power loss or aborted installer, run the installer again in the same
destination. Choose **Restore** to keep the recovered version or **Resume**
to recover first and retry from the current package. Shell equivalents are
`RECOVER` and `RESUME`. Keep the recovery files until the installer confirms
success. In the wizard choose **Preview**, or run
`AmiNotisInstall DEST "Work:AmiNotis" NOBOOT PREVIEW` from Shell to list
the planned changes without creating directories or touching installed files.

The service installs into `SYS:AmiNotis` by default. The Dashboard and
its icon go into `SYS:Utilities`, and the guide goes into `HELP:`.
The installer puts `AmiNotisPrefs` and its Workbench icon in `SYS:Prefs`
and preserves `ENVARC:AmiNotis`. After a successful upgrade, it cleans up
recognized copies of the old Preferences files in the application drawer.
It carries over a customized icon when there is no icon in `SYS:Prefs`
and leaves the original customized files in place.
Use `DEST "Work:AmiNotis"` to select another existing parent. Use `BOOT` or
`NOBOOT` to change the Workbench startup shortcut. Preferences has the same
boot toggle.

Open `SYS:Prefs/AmiNotisPrefs`, select **Start**, then enable **Workbench
toasts** and select **Save**. Open the Dashboard from `SYS:Utilities` and
choose **Presentation → Test toast**.

**Open** on a toast selects its notification in the Dashboard. A same-source
summary opens the newest notification it received. **Dismiss** closes the
toast and retains the inbox entry. **Actions** is available for notifications
that expose publisher actions.
From Shell you can run the same workflow directly:

```text
Run >NIL: AmiNotis:AmiNotisService
AmiNotis:AmiNotisNotify APP "MyBackup" ID "nightly" TITLE "Backup complete" TEXT "12 files copied"
AmiNotis:AmiNotisNotify HISTORY
AmiNotis:AmiNotisNotify STATUS
```

Closing Preferences or Dashboard leaves the service running. Stop from
Preferences or with `AmiNotis:AmiNotisNotify STOP`. When using the unpacked
executables directly, keep them together. The first service or UI launch
creates the `AmiNotis:` assign from its program drawer when necessary.

### Check a client integration

For Shell health checks, use `AmiNotis:AmiNotisNotify STATUS MACHINE`.
It prints one line of `key=value` fields and returns 0 for a running
gateway, 5 for a history write failure, 10 if stopped, or 20 if the
health request itself fails.

1. In one Shell, run `AmiNotis:AmiNotisSubscriber MyBackup`. It prints the
   filtered inbox and watches for history and unread changes.
2. In another Shell, run
   `AmiNotis:AmiNotisLog TAG MyBackup Nightly backup completed`.
   The event should appear in the subscriber output and the Dashboard.
3. Open the event in the Dashboard or explicitly mark it read. The subscriber
   prints a fresh snapshot when the gateway signals the acknowledgement.
   Dismiss the event and check that it disappears from the next snapshot.

The SDK subscriber demonstrates paging an `AN_LIST` snapshot, keeping the
gateway epoch and revision, and refreshing after `AN_WATCH`. AmiRocket is an
example source. A future NovaDock client can consume the same shared state.

To focus the Dashboard on a noisy source, select it in the source filter
and cycle severity to **Warning and error**. This view filter is local to
the Dashboard.
To keep a rule across restarts, select an event or choose its source,
then use **Dashboard source visibility** in the notification menu.
Choose **All notifications**, **Warnings and errors**, or **Mute in
Dashboard**. Muted sources remain selectable from the source picker.
Use **Inbox → Manage Dashboard source rules** to edit or remove a saved
rule even when that source has no current events.

For a notification that should disappear after a day, post it with a
time to live in seconds:

```text
AmiNotis:AmiNotisNotify APP MyBackup LEVEL WARN TITLE "Backup needs attention" TTL 86400
```

The Dashboard shows the remaining time in the selected item's details.
Use **View → Show / hide expiring notifications** to see only entries with
a deadline. Posts without an expiry are unaffected by this view when it
is off.

## Browse and quiet notifications

Type in **Search** and press Return to filter by title, body, or application.
The dashboard’s **Inbox** menu cycles severity and groups events that share
an app, instance, and grouping key. Select a group’s first row to expand it.

From that menu, snooze a notification for 15 minutes or pause popups and
sound from one instance or an entire app for 15 minutes, an hour, or until
the next local midnight. Snoozing removes the event from the visible inbox
and unread count until it returns. Muting suppresses new popups and sounds
while retaining normal inbox delivery. With **Save history** enabled,
active snoozes survive a service restart. Source mutes are saved separately
and survive even with **Save history** off. Use **Show / hide Snoozed** in
**View** and **Restore snoozed now** in **Inbox** to bring an entry back
early. **Inbox → Muted sources** lists active mutes and lets you clear them. **Source diagnostics** shows source health, remote unread
availability, observation time, and dropped and replaced event counts.

The selected entry’s detail pane shows why its popup was suppressed.
Use **Source** to choose a source from a list. Right Amiga shortcuts
include **F** for search, **G** for source selection, **R** for mark read,
**S** for snooze and **U** for early restore.

From the **AmiNotis** menu, **Copy diagnostics** copies service health, limits,
queue counters and the last successful save to the clipboard. Notification
titles and bodies are omitted. **About AmiNotis** shows the application logo.

The **Low memory** preset takes effect after restart and targets 24 history
entries and one concurrent popup. A larger saved inbox keeps the standard
history allocation to preserve its records. Standard mode uses up to
64 entries and three concurrent popups.

## Bulk actions, quiet hours, and retention

Use **Bulk → Toggle selection** or Right Amiga **B** to mark up to eight
entries, then choose a bulk read, dismiss, or snooze action. Right Amiga
**Z** undoes the latest dismiss or snooze for 30 seconds, including a
batch. Undo lasts for the current service session.

Use Right Amiga **P** or **Inbox → Pin / unpin selected** to protect an entry
from automatic retention and history pressure. **View → Pinned** shows pins.
Pins survive a restart with Save history on. Sender expiry and explicit
dismissal still apply.

**Presentation → Simulate a presentation rule** evaluates an application, instance, severity,
and the next occurrence of an HH:MM time against the active policies.
It reports storage, badge, popup and sound eligibility and overlapping source
rules without posting an event. Live queue pressure can still affect delivery.

**Presentation → Quiet hours and retention** in the dashboard configures a daily schedule, including
one that crosses midnight, and shows the next planned transition. Turn
on **Critical bypass** in a source rule to allow error notifications during
scheduled quiet hours. Manual Do Not Disturb and source mutes still apply.
When scheduled quiet ends, AmiNotis posts a digest of suppressed inbox
events by source. With **Save history** enabled, pending counts and their
window survive a restart with the history snapshot. Open the digest to view
its catch-up window and use
**View → Leave quiet-hours catch-up** to return to the normal inbox.

Set read and unread retention separately in days. Use zero to keep that
class indefinitely within the configured history capacity. Read retention
is measured from the last supported update or acknowledgement.

**Gateway → Erase saved history** clears the inbox and asks the writer to
remove saved history and its recovery copy. Source settings and mutes remain.
Check the storage status in Preferences if a write or erase fails.

## Sources and rules

Open **Source settings** from the dashboard’s **Inbox** menu.
Set an application and instance, then choose Enabled, Store, Popup, Sound,
Badge, and Group. Use `*` for a wildcard. Adapter port choices apply at
service startup. Stop and start the service from Preferences after changing a port.

- **AmIRC.** Copy `Rexx/AmiNotisNotify.amirx` to the AmIRC Rexx drawer. In
  Settings → Events, use `AmiNotisNotify.amirx PRIVATE` for Private Msg and
  `AmiNotisNotify.amirx HIGHLIGHT` for Highlite. If an existing event script
  does other work, chain the AmiNotis hook while preserving its originating
  AmIRC ADDRESS. If the event only runs the old NovaDock hook, replace that
  hook invocation. The originating AmIRC port identifies the instance.
  Events carry a type and instance. AmIRC supplies no message body.
- **AmiRocket.** Create `ENV:AmiNotis` and `ENVARC:AmiNotis`, then
  `SetEnv SAVE AmiNotis/AmiRocket AUTO` and restart the service. Use an exact
  ARexx port such as `AMIROCKET.2` to pin an instance, or `OFF` to disable.
  Protocol 2 is required. The adapter establishes a baseline on attach and
  reconnect. A rising total after that generates one updatable summary
  event. The application's total stays separate from inbox unread.
- **Source rules.** Edit `ENVARC:AmiNotis/Rules`, copy it to
  `ENV:AmiNotis/Rules` for the current session, and restart the service.
  Each line is `app source mask`. Use `*` for a wildcard and `-` for an
  empty source. Add 1 (enabled), 2 (store), 4 (popup), 8 (Workbench alert),
  16 (badge), 32 (group), and 64 (critical bypass). The default is 23. Put wildcard lines before
  application-specific lines. Example `MyBackup * 19` stores and counts
  MyBackup notifications with presentation disabled.

Preferences can enable persistent history. The background writer saves changed history in batches roughly every ten
seconds and flushes the latest snapshot on a clean stop. The current and
previous snapshots are validated on startup. Preferences distinguishes
ordinary history restoration from recovery using the previous save. A write failure leaves the in-memory inbox available. Recent
changes that have not reached the writer can be lost on interruption. Text
is stored verbatim in ISO-8859-1.

Use **AmiNotis → Adapter diagnostics** to see AmiRocket polling or subscription
mode and the last status reply. **Test AmIRC hook** asks the local AmIRC
port to run the installed hook. Refresh to see the reply and check the inbox
for **AmIRC hook test**. The test requires the hook in AmIRC’s Rexx drawer.

**AmiNotis → Export settings** saves source rules, adapter ports and quiet
hours and retention to a readable file. **Import settings** validates the
file and shows a preview before applying it. Restart after changing adapter
ports. Notification history and active mute deadlines are outside the export.

If an app’s action expires, the dashboard and popup explain the failure.
Refresh the action list after the sender registers again.

## Build and verify

Use a C89-capable Amiga cross compiler that produces Hunk executables, such
as the Amiga m68k GCC toolchain. `make all AMIGA_CC=/path/to/m68k-amigaos-gcc`
builds the runtime in `build/Amiga`. `make check` runs the host model tests.
`make native-qa` builds a native SDK QA program. `make archives LHA=/path/to/lha`
produces runtime, full source, and SDK archives in `dist`.

Serve the PHP site locally with `php -S 127.0.0.1:8046 -t public-web`.
Deploy its directory as the document root on a PHP server. It has no
package dependencies. The dashboard on the site uses illustrative data.

See [the SDK protocol](docs/PROTOCOL.md) and [the QA checklist](docs/QA.md).

### Grouped posts and subscriber example

Publishers can send a burst as one inbox entry with a running count. Use
the same app, source instance, and group for each post. For example:

```text
AmiNotisNotify APP Backup SOURCE Nightly GROUP Job42 COALESCE TITLE "Started"
AmiNotisNotify APP Backup SOURCE Nightly GROUP Job42 COALESCE TITLE "Finished"
```

The dashboard shows the latest title with a count of two. Use a different
group key for each independent conversation or job.

Run `AmiNotisSubscriber Backup Nightly` from an Amiga Shell to watch
that source. Both filters are optional. The example reopens the snapshot
after a service restart or missed revision and exits with Ctrl-C.
Third-party developers can adapt `SDK/subscriber.c`.


### Job notifications

Use a stable app, source and ID for each job. A running card is quiet and
can carry an optional progress percentage. Completion or failure requests a
popup once per state transition, subject to the normal presentation rules.

```text
AmiNotisNotify APP Backup ID Nightly TITLE "Backing up files" JOB RUNNING PROGRESS 35
AmiNotisNotify APP Backup ID Nightly TITLE "Backup complete" UPDATE JOB COMPLETE PROGRESS 100
```

Use `JOB FAILED` for failures. Add `LEVEL ERROR` when the failure should
participate in error-level rules.


### Action example and busy inboxes

Run `AmiNotisActionExample` from a Shell and open **Actions** on its demo job.
**Retry** updates the same job to running and then complete. **Open log**
prints the demo log in that Shell. The sample renews both action leases,
registers again after a service restart, and removes its actions on Ctrl-C.

The inbox reserves its final two slots for warnings and errors. An error
can displace an unread lower-priority entry when the inbox is full. Pinned
and snoozed entries are protected. The dashboard reports dropped events.

After one hour, successful jobs move out of the main inbox into
**View → Show / hide Completed jobs**. Pinned jobs and unread failures
stay visible. Change the interval in **View → Completed jobs interval**.

See [RELEASING.md](RELEASING.md) to build, verify and prepare a release and its PHP download site.


### Gateway and presentation

The gateway receives and routes events, maintains the shared inbox, and
exposes the same notification data to the dashboard and other clients.
Quiet mode affects bundled Workbench popups and sounds. It leaves inbox
delivery and subscriptions active. Independent clients can honor the
shared quiet status or apply their own presentation policy.

**Workbench toasts** in Preferences controls the separate
`AmiNotisPresenter` daemon. Save applies the switch immediately and the
gateway starts the daemon on later launches when enabled. Turning it off
closes the Workbench toasts while the gateway and shared inbox continue
running. To leave the Dashboard running without its window, choose
**View → Iconify Dashboard** and double-click its Workbench icon to restore it.

For Workbench help, choose **Gateway → AmiNotis Help** in Preferences or
Dashboard, or open `HELP:AmiNotis.guide` in MultiView. The guide
explains the built-in presenter, low-memory mode, quiet mode, and storage.
The Workbench installer and its installer and drawer artwork were adapted
from AmiHASS. See [the accompanying license](docs/AMIHASS-INSTALLER-LICENSE.txt).


### Send events from scripts

`AmiNotisLog` is the small Shell sender included in the runtime. It
is quiet on success and returns an error if the bridge rejects the event.

```text
AmiNotis:AmiNotisLog TAG MyBackup Nightly backup completed
AmiNotis:AmiNotisLog TAG Build LEVEL WARN TITLE "Build warnings" FILE RAM:Warnings.txt
AmiNotis:AmiNotisLog <RAM:Result.txt STDIN TAG MyJob REPORT
```

Use `STDIN` with redirected input or a Shell pipe that feeds standard
input. The command sends one notification with up to 512 bytes of text.
Use `TITLE` to set the subject, `SOURCE` for an instance, `ID` to update
the same event on later runs, and `REPORT` to print the accepted ID.

Preferences provides Save and Close, a local service session log, About,
and diagnostics. Pick Update or Uninstall from the same Workbench
installer. Uninstall keeps the shared settings and history stored in
`ENVARC:AmiNotis`. Session logs use RAM and need no dedicated cache.
