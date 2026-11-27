# AmiNotis local SDK v2

Compile `SDK/aminotis.c` into a 68000-compatible AmigaOS application and include
`SDK/aminotis.h`. The native port is `AMINOTIS.SERVICE`. Use the shipped SDK
on both sides of the protocol and build with standard Amiga structure
alignment. Fields use 32-bit Amiga ULONGs, and messages use Exec's native
message representation. Port traffic is local to the Amiga's trust boundary.

Version 2 adds presentation and badge fields, application actions, and
persistence diagnostics. The service recognizes the earlier draft v1
layout for `AN_STATUS` and `AN_POST`, which the existing NovaDock forwarding
bridge uses. Build new frontends with the v2 SDK for paging, watches and
controls. Old or otherwise incompatible receivers return
`AN_VERSION_ERROR` through the v2 client when they echo an unhandled request.

## Lifetime and ownership

Initialize each `ANClient` to zero. It belongs to one task and carries one
request at a time. `an_submit` copies the request and returns immediately
with `AN_OK`, `AN_BUSY`, or `AN_UNAVAILABLE`. When the reply port signals,
use `an_receive`. Its response reports acceptance or the operation result.
`an_call` offers a tick-bounded synchronous wrapper for Shell clients. GUI
and dock clients should integrate the reply signal into their event loop.
`an_close` cancels any outstanding operation and releases all task resources.

The service processes native messages under Exec scheduling exclusion while
they are removed from a queue, copied into service storage, parked or
replied. A client timeout removes the message atomically from its current
queue. The operation can already have committed when a timeout occurs.
Retry a post using the same app, source and event ID. Ordinary replacement
retains unread state and produces no additional presentation. A renewed
attention request is an explicit event and can renew attention again if retried.
The receiver queues at most 24 native requests and parks at most 12 watches.
An explicit service stop returns pending watches as unavailable.

## Frontend flow

1. Use `AN_STATUS` to discover the service, check the protocol result and
   read capabilities. Use the epoch pair as an opaque service lifetime token.
2. Read history with `AN_LIST`. The first page can use a zero revision. Use
   the returned epoch pair and revision for subsequent pages. With
   `AN_CAP_CHANGE_MASK`, `AN_VIEW_SNAPSHOT` validates against changes to the
   paged view, so unrelated changes do not invalidate a page. Responses
   include up to four entries and a `more` flag. Restart the snapshot on
   `AN_STALE`. Filter by app or source using the corresponding event fields.
3. Park an `AN_WATCH` against the last revision and epoch pair.
   A missing cursor or a different service epoch returns immediately.
   Within the same epoch, the watch returns when the cumulative changes
   intersect the interest mask. With `AN_CAP_CHANGE_MASK`, use `value` for an optional
   `AN_CHANGE_*` interest mask. A zero mask accepts all changes. The reply
   returns the cumulative change mask in `id`, including changes outside
   the interest mask that occurred since the supplied revision. A new epoch or
   zero revision returns `AN_CHANGE_ALL` for a full refresh. With
   `AN_CAP_RESUMABLE_WATCH`, `more == AN_WATCH_RESYNC` also signals an
   invalid cursor or a jump of more than one revision. Individual mutations
   can advance multiple revisions, so a jump is a conservative refresh hint.
   The SDK helpers `an_use_cursor` and `an_watch_resync` handle both cases.
   On a reply, refresh affected snapshots and rearm. Retry discovery on a
   low-frequency timer while the service is unavailable. See
   `SDK/subscriber.c` for a complete example.
4. Use `AN_READ_ALL` or `AN_CLEAR` with the snapshot revision the user saw.
   Renewed attention and arrivals with a later revision survive. For
   `AN_READ`, `AN_DISMISS` and ID-based updates, also provide the epoch pair.
5. Open the canonical dashboard via `AN_OPEN_HISTORY`. Quiet mode uses
   `AN_SET_DND` with 0 for off, 1–86400 seconds for timed quiet or
   `0xffffffff` for indefinite quiet.

`status.unread` counts all unread inbox entries. `status.badge` counts the
subset whose source participates in badges. These counts match with the
default rules. `AN_SOURCE_LIST` returns source summaries; use `count_known`
and source health before presenting a remote unread count. Neither count is
a proxy for the other. Local acknowledgement leaves remote counts alone.

NovaDock can discover and watch the service using this flow. Its NOTIFICATION
tile can use `status.badge`, DND and source state to select its artwork, then
open the same dashboard. Existing NovaDock notification producers can forward
through their current common API. Preserve old tile paths and port options
during migration and compact retired tile placeholders into one NOTIFICATION
tile in the NovaDock project.

## Inbox operations

With `AN_CAP_INBOX_TOOLS`, put a search term in `AN_LIST.event.title`.
Search folds ISO-8859-1 case and matches title, body, application ID, and
display name. Use `AN_SEVERITY_FILTER` with `event.severity` to select one
severity. `AN_INCLUDE_SNOOZED` includes temporary hidden entries.

`AN_SNOOZE` uses an event ID, epoch, and a duration in seconds in `value`.
`AN_MUTE_SOURCE` uses app and source fields and a duration or zero to unmute.
Use source `*` for all instances of the named app. App-wide and per-instance
deadlines are independent.
Snooze deadlines survive restart when persistent history is enabled.
Mute deadlines use a separate settings snapshot and survive with history off.
`AN_MUTE_LIST` lists active mutes with deadlines in `page.sources[].updated`
and the next source offset in `id`. Clearing the final mute persists an empty
snapshot so an older mute cannot reappear from history.
`AN_CAP_PERSISTENT_INBOX` adds `AN_ONLY_SNOOZED` for listing hidden entries
and `AN_UNSNOOZE` to restore the selected ID and epoch immediately.
For the snoozed view, `event.presentation` holds its return deadline.
`AN_DIAGNOSTICS` returns the last successful save in `id`, the history
capacity in `count`, and the concurrent popup limit in `more`. Its first two
`page.events[].id` fields contain presenter and history-writer idle wake
counters. With `AN_CAP_DIGEST_SNAPSHOT`, `page.events[2].id` reports the
pending presentation count. The wire layout remains v2.

`AN_CAP_POPUP_REASONS` identifies services that encode a reason in the high
bits of `event.presentation` for ordinary history rows. Mask with
`AN_POPUP_REASON`. The low presentation bits retain their existing
meaning. Snoozed rows use `event.presentation` for the deadline and
`event.attention` for the reason.

`AN_SOURCE_DIAGNOSTICS` returns the source in
`page.sources[0]`, the mute deadline in `id`, dropped count in `count`, and
replacement count in `more`. `AN_RELOAD_RULES` applies changes to the rules
file. `AN_STORAGE_WAKE` wakes the history writer after its preference changes.

## Advanced inbox and adapter operations

`AN_CAP_ADVANCED` adds the following operations within the v2 wire layout.

- `AN_BATCH` takes up to `AN_MAX_BATCH` native ULONG event IDs as raw bytes
  in `event.body`. Set their count in `limit`, the operation in `flags`
  (`AN_READ`, `AN_DISMISS`, or `AN_SNOOZE`), and the snooze interval in
  `value`. Set the epoch pair from the displayed inbox. The service validates
  the batch before applying it. `AN_UNDO` takes the epoch pair and restores
  the latest dismiss or snooze, including a batch, within 30 seconds.
- `AN_ACTION_REGISTER` accepts an optional display label in `event.title`.
  `AN_ACTION_LIST` takes a notification ID and epoch and pages active
  registrations for its app and source. Each row returns `action` and
  `title`; use the returned `id` as the next offset while `more` is set.
  For `AN_OPEN_SOURCE`, send the chosen key in `event.action` or leave it
  empty for the default action. The handler still receives the item's context.
- `AN_POLICY` returns the next quiet transition in `id`, start and end
  minutes in `count` and `more`, and schedule enabled, read days, and unread
  days in `page.events[0].id`, `.created`, and `.updated`, respectively.
- `AN_ERASE_HISTORY` takes the service epoch and queues erasure of the inbox
  and saved history files. Successful submission acknowledges the request.
  Storage diagnostics report a disk failure.
- `AN_ADAPTER_STATUS` returns AmiRocket and AmIRC records. `id` is the
  AmiRocket mode (disabled, polling, or subscribed, numbered 0–2), `more`
  is the last accepted AmIRC notification timestamp, and each record's
  `updated` is its last reply timestamp. `AN_TEST_HOOK` optionally takes
  an AmIRC ARexx port in `event.source`.

## Rule previews, pins and quiet-hours digest

`AN_CAP_RULE_PREVIEW` is additive within protocol v2.

- `AN_SIMULATE` uses `event.app`, `event.source`, `event.severity`, and
  minutes after midnight in `value`. The result returns the effective rule
  mask in `id`, matching-rule count in `count`, and eligibility flags and
  popup reason in `more`. It never reserves queue space or posts an event.
- `AN_PIN` sets or clears an event's pinned attribute using its ID, epoch, and 1 or 0 in `value`.
  `AN_ONLY_PINNED` filters `AN_LIST`. Test `AN_EVENT_PIN` in the regular
  presentation field, or in attention for the snoozed view.
- The service's quiet-hours summary has app `AmiNotis`, source
  `QuietHours`, and action `quiet-digest`. Opening it requests a one-shot
  dashboard focus. `AN_DIGEST_VIEW` returns start and end in `id` and
  `more`. `AN_QUIET_WINDOW` in `AN_LIST` uses the start in `value` and
  end in `event.updated` to show matching events. When Save history is
  enabled, the writer snapshots the pending window and source counts in
  the same atomic file as inbox history. It can recover through a clean
  stop or from the most recent successful save after an abrupt exit.
- `AN_DIGEST_SNAPSHOT` (`AN_CAP_DIGEST_SNAPSHOT`) is the writer's
  revision-bound view. `offset` indexes source buckets. Each result uses
  `app`, `source`, and `badge` for source counts, with overflow in
  `id`. The first event carries active quiet start/end in
  `created`/`expires` and completed window start/end in
  `updated`/`attention`, including when the page contains no source rows.

## Publisher grouping

With `AN_CAP_GROUP_COUNT`, send `AN_POST` with `AN_COALESCE_GROUP`,
a nonempty `event.group`, and an empty `event.event`. The service scopes
the key to the app and source instance. A match returns `AN_REPLACED`
with the original inbox ID and updates the displayed content. It follows
the same attention and rate rules as a normal keyed update. Other posts
can still use group labels for dashboard display. Read the occurrence count
with `AN_GROUP_COUNT(event.presentation)` (use `event.attention` for the
snoozed list). Counts saturate at 8,191 and persist with saved history.
A zero encoded count is an ordinary single event. The existing source-rule
grouping behavior remains available.

## Sender inputs

All strings use ISO-8859-1, with a NUL terminator in each fixed array.
Submitters should reject overlong input before copying. Title holds 80 bytes
and body holds 512 bytes, excluding NUL. Expiry and timestamps use seconds
since 1978-01-01 per AmigaOS. Zero expiry retains an event until eviction,
dismissal or withdrawal.

- `AN_POST` replaces matching app/source/event keys within the inbox.
- `AN_UPDATE` requires an existing entry and a full replacement payload.
- `AN_WITHDRAW` targets the stable key or the numeric ID and epoch pair.
- `AN_ATTENTION` makes a replacement unread and eligible for presentation,
  subject to DND and rules. A new event is eligible by default.
- `AN_OPEN_SOURCE` queues an action on a registered handler, or dispatches
  a local SHOW command for supported adapter events.
- Applications register with `AN_ACTION_REGISTER` using app, source and
  action fields and retain the returned token and service epoch. The
  dashboard and popup can then request the same action. Use
  `AN_ACTION_TAKE` with that key, token in `value` and epoch pair
  to retrieve the event ID and item. Taking also renews a 30-second
  lease. A handler can use `AN_WATCH` on a second client and periodically
  renew even when no changes arrive. Each handler has one queued action.
  On exit use `AN_ACTION_REMOVE`.
- With `AN_CAP_INBOX_PRIORITY`, the last two history slots are reserved
  for warnings and errors. A new post can replace an older read entry of
  equal or lower severity. An error may also displace unread lower-priority
  entries. Pinned and snoozed entries are protected. If no slot is available,
  the service returns `AN_INBOX_FULL`. Each tracked
  producer instance can generate eight attention events per ten seconds.
  Ordinary replacements still update in place. An eight-entry presentation
  buffer is bounded independently from history.

Shell and ARexx use the same keyword template. Quote titles and text with
spaces. For advanced operations use `UPDATE`, `WITHDRAW`, `HISTORY`,
`STATUS`, `DND ON|OFF|HOUR`, and `STOP`. The ARexx host is `AMINOTIS`.
Use `OPTIONS RESULTS` to see the accepted event ID and service counts.


## Job cards

With `AN_CAP_JOBS`, set `AN_JOB` on `AN_POST` or `AN_UPDATE` and
supply a stable key in `event.event`. Set `event.presentation` to
`AN_JOB_RUNNING`, `AN_JOB_COMPLETE`, or `AN_JOB_FAILED`; set `value`
to a percentage (0–100) or `AN_JOB_UNKNOWN`. A running update is quiet.
A transition to complete or failed requests attention through the normal
source rules, mute, and rate limits. A repeated terminal update replaces
the text without another popup.

Read the state with `presentation & AN_JOB_STATE` and read progress with
`AN_EVENT_COUNTER(presentation)`. For a snoozed list entry use `attention`
in its place. Job state and progress save with history in the existing
wire and file layouts.


With `AN_CAP_COMPLETED_JOBS`, `AN_HIDE_COMPLETED` omits archived jobs
and `AN_ONLY_COMPLETED` lists them. Both use the service's configured
completion interval. Successful jobs and acknowledged failures qualify
after the interval. Pinned jobs and unread failures stay in the main inbox.
A dashboard can watch `AN_CHANGE_HISTORY` to pick up time-based transitions.


## Independent presentation clients

The native gateway delivers the shared inbox through `AN_LIST` and
`AN_WATCH` even during quiet hours. The bundled popup client starts separately from
the gateway.
`status.dnd` and `status.dnd_until` describe the shared Workbench
presentation policy. Independent clients can honor that policy or apply
their own. `AN_PRESENT` consumes the bundled presenter's queue. Independent
clients should follow `AN_WATCH` and read the inbox instead.


### Shared inbox state

The bridge owns read state, dismissal and the unread count. A client
sends `AN_READ` or `AN_DISMISS` with the event ID and its current service
epoch. Other clients receive a history or unread watch change and refresh
their snapshot. With Save notification history enabled, acknowledged
entries stay read and dismissed entries stay absent after restart.
