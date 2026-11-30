<!doctype html>
<html lang="en">
<head>
    <meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>AmiNotis developer integration</title>
    <link rel="stylesheet" href="assets/site.css">
</head>
<body>
<header class="mast"><div class="frame mast-inner"><a class="brand" href="index.php">AmiNotis</a></div></header>
<main class="frame">
    <h1>Integrate with AmiNotis</h1>
    <section>
        <h2>Send a notification</h2>
        <p>Start the gateway from Preferences, then post a sample event from Shell.</p>
        <pre><code>AmiNotis:AmiNotisLog TAG MyBackup Nightly backup completed</code></pre>
        <p>C clients can use <code>AN_POST</code> with the SDK to send structured events. <a href="https://github.com/retrocs-org/aminotis/blob/main/SDK/example.c">C posting example</a></p>
    </section>
    <section>
        <h2>Subscribe to inbox changes</h2>
        <pre><code>AmiNotis:AmiNotisSubscriber MyBackup</code></pre>
        <p>Read a complete paged snapshot with <code>AN_LIST</code>, then watch from its cursor with <code>AN_WATCH</code>. Refresh affected views on a change and rearm the watch. Keep the epoch, epoch fraction, and revision together. <a href="https://github.com/retrocs-org/aminotis/blob/main/SDK/subscriber.c">Subscriber example</a></p>
    </section>
    <section>
        <h2>Sync read state and reconnect</h2>
        <p>Send <code>AN_READ</code> or <code>AN_DISMISS</code> with the event ID and the snapshot cursor the user saw. The gateway publishes the change to other clients. If the gateway restarts, discard the old snapshot and event IDs, discover the service again, and fetch a fresh snapshot before resubscribing. <a href="https://github.com/retrocs-org/aminotis/blob/main/docs/PROTOCOL.md">Protocol and cursor rules</a></p>
    </section>
    <section>
        <h2>Recover from a stale cursor</h2>
        <p>When <code>an_watch_resync()</code> signals a refresh or a paged <code>AN_LIST</code> returns <code>AN_STALE</code>, discard the incomplete view. Start at offset zero with no cursor, page using the cursor from the first reply, and publish the new view only after the last page succeeds. Rearm <code>AN_WATCH</code> from that completed snapshot. On transport failure, retry discovery with a delay.</p>
    </section>
    <p><a href="index.php#downloads">Download the SDK</a></p>
</main>
</body>
</html>
