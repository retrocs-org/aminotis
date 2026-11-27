<?php
declare(strict_types=1);
require_once __DIR__ . '/releases.php';

$catalog = aminotis_release_catalog();
$release = $catalog['release'];

$examples = [
    'Shell' => 'AmiNotis:AmiNotisLog TAG MyBackup Nightly backup complete',
    'ARexx' => <<<'REXX'
ADDRESS AMINOTIS
'APP "MyBackup" ID "nightly" TITLE "Backup complete" TEXT "12 files copied"'
REXX,
    'C SDK' => <<<'CODE'
struct ANRequest request;
an_request(&request, AN_POST);
strcpy(request.event.app, "MyBackup");
strcpy(request.event.event, "nightly");
strcpy(request.event.title, "Backup complete");
strcpy(request.event.body, "12 files copied");
an_submit(&client, &request);
CODE,
];
function html(string $text): string
{
    return htmlspecialchars($text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}
?>
<!doctype html>
<html lang="en">
<head>
    <meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <meta name="description" content="AmiNotis is a standalone notification service and SDK for Classic AmigaOS.">
    <meta name="theme-color" content="#f6f7fb">
    <title>AmiNotis — Notifications for Classic AmigaOS</title>
    <link rel="icon" type="image/png" href="assets/aminotis-mark.png">
    <link rel="stylesheet" href="assets/site.css">
    <script src="assets/site.js" defer></script>
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<header class="mast">
    <div class="frame mast-inner">
        <a class="brand" href="#main"><img class="mark" src="assets/aminotis-mark.png" alt="" width="33" height="33">AmiNotis</a>
        <nav aria-label="Main navigation">
            <a href="#dashboard">Dashboard</a>
            <a href="#integrate">Integration</a>
            <a class="nav-cta" href="#downloads">Downloads</a>
        </nav>
    </div>
</header>
<main id="main">
    <section class="hero frame" aria-labelledby="headline">
        <div class="hero-copy">
            <p class="eyebrow">Classic AmigaOS</p>
            <h1 id="headline">Notifications for your Amiga.</h1>
            <p class="intro">AmiNotis gives Amiga apps one place to send notifications. Read them in the Workbench dashboard or connect a client of your own.</p>
            <div class="hero-links">
                <a class="button" href="#downloads">Download AmiNotis</a>
                <a class="soft-link" href="#integrate">Integration examples</a>
            </div>
        </div>
        <figure class="preview" id="dashboard">
            <a class="capture-link" href="assets/screenshots/dashboard.png">
                <img src="assets/screenshots/dashboard.png" width="640" height="486" alt="AmiNotis dashboard in Amiga Workbench showing sample backup, download, build, and disk notifications">
            </a>
            <figcaption>AmiNotis 0.1 running in Workbench with sample notifications.</figcaption>
        </figure>
    </section>

    <section class="frame native-prefs" aria-labelledby="prefs-heading">
        <div>
            <h2 id="prefs-heading">Preferences on Workbench</h2>
            <p>Start or stop the gateway, configure boot startup, and set its history and memory options. Use the Dashboard or another client for notifications.</p>
        </div>
        <figure>
            <a class="capture-link" href="assets/screenshots/preferences.png">
                <img src="assets/screenshots/preferences.png" width="635" height="250" alt="Native AmiNotis Preferences window in Amiga Workbench" loading="lazy">
            </a>
            <figcaption>Native Preferences running in Workbench.</figcaption>
        </figure>
    </section>

    <section class="integration" id="integrate" aria-labelledby="integration-heading">
        <div class="frame integration-content">
            <h2 id="integration-heading">The connection behind every notification.</h2>
            <p class="integration-intro">Apps send events. AmiNotis shares one inbox with every client.</p>

            <figure class="integration-map" aria-label="Notification sources connect to the AmiNotis bridge, which shares inbox state with multiple clients.">
                <div class="flow-bank flow-sources">
                    <h3>Sources</h3>
                    <ul>
                        <li><strong><a href="https://amirocket.retrocs.org/">AmiRocket</a></strong><small>Unread activity</small></li>
                        <li><strong>AmIRC</strong><small>Message hooks</small></li>
                        <li><strong>Apps and scripts</strong><small>Custom events</small></li>
                    </ul>
                </div>
                <div class="flow-link"><span>ARexx · SDK</span><span class="flow-arrow" aria-hidden="true">→</span></div>
                <div class="flow-bridge">
                    <img class="mark" src="assets/aminotis-mark.png" alt="" width="28" height="28">
                    <strong>AmiNotis</strong>
                    <small>Shared inbox</small>
                </div>
                <div class="flow-link"><span>Exec messages</span><span class="flow-arrow" aria-hidden="true">⇄</span></div>
                <div class="flow-bank flow-clients">
                    <h3>Clients</h3>
                    <ul>
                        <li><strong>Dashboard</strong><small>Read and dismiss</small></li>
                        <li><strong><a href="https://novadock.retrocs.org/">NovaDock</a></strong><small>Planned plugin</small></li>
                        <li><strong>Other clients</strong><small>Custom views and alerts</small></li>
                    </ul>
                </div>
                <figcaption>Read and dismissal changes sync across clients.</figcaption>
            </figure>

            <details class="integration-details">
                <summary>Shell, ARexx and C SDK examples</summary>
                <p>Publish a notification directly or discover the local Exec message port <code>AMINOTIS.SERVICE</code> to read and watch the inbox.</p>
                <div class="terminal">
                    <div class="terminal-top">
                        <div class="lang-tabs" aria-label="Example language">
                            <?php foreach (array_keys($examples) as $index => $name): ?>
                                <button type="button" data-example="<?= $index ?>" aria-pressed="<?= $index === 0 ? 'true' : 'false' ?>"><?= html($name) ?></button>
                            <?php endforeach; ?>
                        </div>
                        <button type="button" id="copy">Copy</button>
                    </div>
                    <?php foreach (array_values($examples) as $index => $example): ?>
                        <pre data-code="<?= $index ?>"<?= $index ? ' hidden' : '' ?>><code><?= html($example) ?></code></pre>
                    <?php endforeach; ?>
                    <p class="copy-status" role="status"></p>
                </div>
            </details>
        </div>
    </section>
    <section class="frame release-section" id="downloads" aria-labelledby="release-heading">
        <div class="release-heading">
            <div>
                <h2 id="release-heading">Download AmiNotis<?= $release !== null ? ' ' . html($release['version']) : '' ?></h2>
            </div>
            <div class="release-links">
                <a class="soft-link" href="https://github.com/retrocs-org/aminotis">View on GitHub</a>
                <?php if ($release !== null && $release['notes']): ?>
                    <a class="soft-link" href="<?= html($release['notes']) ?>">Release notes</a>
                <?php endif; ?>
            </div>
        </div>
        <?php if ($release === null): ?>
            <p><?= $catalog['status'] === 'unreleased' ? 'AmiNotis hasn’t been released on GitHub yet.' : 'GitHub release information is temporarily unavailable.' ?></p>
        <?php else: ?>
            <?php if ($catalog['status'] === 'stale'): ?>
                <p>Showing the last verified GitHub release while GitHub is unavailable.</p>
            <?php endif; ?>
            <div class="release-grid">
                <?php foreach ($release['files'] as $asset): ?>
                    <article>
                        <h3><?= html($asset['title']) ?></h3>
                        <p><?= html($asset['description']) ?></p>
                        <?php if ($asset['url'] !== null): ?>
                            <a class="button" href="<?= html($asset['url']) ?>">Download <?= html($asset['title']) ?></a>
                        <?php else: ?>
                            <span>Awaiting release asset</span>
                        <?php endif; ?>
                        <div class="release-meta">
                            <?php if ($asset['bytes'] !== null): ?><span><?= number_format($asset['bytes'] / 1024) ?> KiB</span><?php endif; ?>
                            <?php if ($asset['checksum'] !== null): ?><a href="<?= html($asset['checksum']) ?>">SHA-256</a><?php endif; ?>
                        </div>
                    </article>
                <?php endforeach; ?>
            </div>
            <?php if ($catalog['earlier']): ?>
                <details class="older-releases">
                    <summary>Earlier releases</summary>
                    <?php foreach ($catalog['earlier'] as $earlier): ?>
                        <div class="older-release">
                            <strong>AmiNotis <?= html($earlier['version']) ?></strong>
                            <span>
                                <?php if ($earlier['files'][0]['url'] !== null): ?>
                                    <a href="<?= html($earlier['files'][0]['url']) ?>">LhA</a> &middot;
                                <?php endif; ?>
                                <a href="<?= html($earlier['notes']) ?>">Release notes</a>
                            </span>
                        </div>
                    <?php endforeach; ?>
                </details>
            <?php endif; ?>
        <?php endif; ?>
    </section>
    <section class="frame getting-started" id="start">
        <h2>Install on Workbench</h2>
        <ol>
            <li>Unpack the runtime LhA and open the <strong>Install</strong> icon in Workbench.</li>
            <li>Open <code>SYS:Prefs/AmiNotisPrefs</code> and select <strong>Start</strong>.</li>
            <li>Open the Dashboard from Workbench’s Utilities drawer and choose <strong>Presentation → Send test notification</strong>.</li>
        </ol>
    </section>
</main>
<footer><div class="frame mast-inner"><a class="brand" href="#main"><img class="mark small" src="assets/aminotis-mark.png" alt="" width="33" height="33">AmiNotis</a><p>Built for Classic AmigaOS 3.x.</p></div></footer>
</body>
</html>
