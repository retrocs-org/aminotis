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
                <img src="assets/screenshots/dashboard.png" width="636" height="482" alt="AmiNotis Dashboard showing sample backup and disk notifications">
            </a>
            <figcaption>AmiNotis Dashboard in Workbench with sample notifications.</figcaption>
        </figure>
    </section>

    <section class="frame native-prefs" id="workbench-toasts" aria-labelledby="toasts-heading">
        <div>
            <h2 id="toasts-heading">Workbench toasts</h2>
            <p>Enable Workbench toasts in Preferences to see new notifications on your desktop. Open an alert in Dashboard or dismiss it from Workbench.</p>
        </div>
        <figure>
            <a class="capture-link" href="assets/screenshots/toast.png">
                <img src="assets/screenshots/toast.png" width="640" height="488" alt="Workbench desktop with a Nightly backup complete toast and Open and Dismiss buttons" loading="lazy">
            </a>
        </figure>
    </section>

    <section class="frame native-prefs" aria-labelledby="prefs-heading">
        <div>
            <h2 id="prefs-heading">Preferences on Workbench</h2>
            <p>Start or stop the gateway, configure boot startup, and set its history and memory options. Use the Dashboard or another client for notifications.</p>
        </div>
        <figure>
            <a class="capture-link" href="assets/screenshots/preferences.png">
                <img src="assets/screenshots/preferences.png" width="635" height="333" alt="Native AmiNotis Preferences window in Amiga Workbench" loading="lazy">
            </a>
            <figcaption>Native Preferences running in Workbench.</figcaption>
        </figure>
    </section>

    <section class="integration" id="integrate" aria-labelledby="integration-heading">
        <div class="frame integration-content">
            <h2 id="integration-heading">The connection behind every notification.</h2>
            <p class="integration-intro">Apps send alerts to AmiNotis. Dashboard and the NovaDock tile share the same inbox.</p>

            <figure class="integration-map" aria-label="Notification sources connect to the AmiNotis bridge, which shares inbox state with multiple clients.">
                <div class="flow-bank flow-sources">
                    <h3>Sources</h3>
                    <ul>
                        <li><strong><a href="https://amirocket.retrocs.org/">AmiRocket</a></strong><small>Chat and mention alerts</small></li>
                        <li><strong><a href="https://amihass.retrocs.org/">AmiHASS</a></strong><small>Connection and Home Assistant alerts</small></li>
                        <li><strong><a href="https://bitskim.retrocs.org/">BitSkim</a></strong><small>Amiga transfer results</small></li>
                        <li><strong><a href="https://beam68.retrocs.org/">Beam68</a></strong><small>Downloads and manual index results</small></li>
                        <li><strong><a href="https://novadock.retrocs.org/">NovaDock</a></strong><small>Optional dock notices</small></li>
                        <li><strong>AmIRC</strong><small>Message hooks</small></li>
                        <li><strong>Apps and scripts</strong><small>Custom events</small></li>
                    </ul>
                </div>
                <div class="flow-link"><span>Native port · ARexx</span><span class="flow-arrow" aria-hidden="true">→</span></div>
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
                        <li><strong><a href="https://novadock.retrocs.org/">NovaDock</a></strong><small>AmiNotis tile and live inbox</small></li>
                        <li><strong>Other clients</strong><small>Custom views and alerts</small></li>
                    </ul>
                </div>
                <figcaption>Read and dismissal changes sync across clients.</figcaption>
            </figure>

            <details class="integration-details">
                <summary>Set up an app</summary>
                <p>Install AmiNotis 0.2 or later and start the service. NovaDock includes the integration from 0.6. The other examples describe integration builds in development.</p>
                <ul>
                    <li><strong>AmiRocket 0.3</strong> uses the running service by default. Go to Preferences → Notifications to send a test alert or opt in to message previews.</li>
                    <li><strong>AmiHASS 0.4</strong> uses General Settings → AmiNotis alerts. Enable Live updates and turn off Low memory mode to forward Home Assistant persistent notifications.</li>
                    <li><strong>BitSkim 0.3</strong> uses Preferences → Notifications → Use AmiNotis notifications on Amiga. Transfer results are enabled by default when the service is running.</li>
                    <li><strong>Beam68 development build</strong> uses Preferences → Notifications → AmiNotis notifications. It reports manual indexing and Aminet Browser downloads.</li>
                    <li><strong>NovaDock</strong> adds the AMINOTIS tile through Preferences → Organize → Add → Plugin. Enable Send alerts to AmiNotis separately in General Preferences to forward dock notices.</li>
                </ul>
            </details>

            <details class="integration-details">
                <summary>Shell, ARexx and C SDK examples</summary>
                <p>Publish a notification directly or discover the local Exec message port <code>AMINOTIS.SERVICE</code> to read and watch the inbox.</p>
                <p><a href="developers.php">Developer integration guide</a></p>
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
                <?php if ($release !== null): ?>
                    <p>AmigaOS 3.0+ · 68000 or later<?php if ($release['date'] !== null): ?> · Released <time datetime="<?= html($release['date']) ?>"><?= html($release['date']) ?></time><?php endif; ?></p>
                <?php endif; ?>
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
            <p>Upgrading? Open <strong>Install</strong> and choose <strong>Update</strong> to retain your settings and saved history.</p>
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
            <li>Workbench toasts default to off. Enable <strong>Workbench toasts</strong> in Preferences and select <strong>Save</strong>. Open <code>SYS:Utilities/AmiNotisDashboard</code> and choose <strong>Presentation → Test toast</strong>.</li>
        </ol>
        <div class="terminal">
            <div class="terminal-top"><strong>Send a notification from Shell</strong><button type="button" data-copy-command="quickstart-command">Copy</button></div>
            <pre id="quickstart-command"><code><?= html($examples['Shell']) ?></code></pre>
            <p class="copy-status" role="status"></p>
        </div>
        <p>Look for the MyBackup notification in the Dashboard inbox.</p>
    </section>
    <section class="frame getting-started" id="troubleshooting">
        <h2>Troubleshooting</h2>
        <p>Check the gateway from Shell on AmiNotis 0.2 or later.</p>
        <pre><code>AmiNotis:AmiNotisNotify STATUS MACHINE</code></pre>
        <ul>
            <li><strong>Missing AmiNotis: assign.</strong> Open Preferences and select Start. For the default installation, a Shell can also restore the assign with <code>Assign AmiNotis: SYS:AmiNotis</code>. Use your chosen drawer if you installed elsewhere.</li>
            <li><strong><code>state=stopped</code>.</strong> Open <code>SYS:Prefs/AmiNotisPrefs</code> and select Start.</li>
            <li><strong><code>storage=failed</code>.</strong> Check free space and write access on the volume containing <code>ENVARC:AmiNotis</code>. The writer retries while the gateway runs.</li>
        </ul>
        <p>In Preferences, choose <strong>Show service log</strong> to open <code>RAM:AmiNotis-service.log</code>.</p>
        <figure class="diagnostics-preview">
            <a class="capture-link" href="assets/screenshots/diagnostics.png">
                <img src="assets/screenshots/diagnostics.png" width="200" height="202" alt="AmiNotis Diagnostics showing inbox capacity, unread count, sources, drops, and revision" loading="lazy">
            </a>
        </figure>
    </section>
</main>
<footer><div class="frame mast-inner"><a class="brand" href="#main"><img class="mark small" src="assets/aminotis-mark.png" alt="" width="33" height="33">AmiNotis</a><p>Built for Classic AmigaOS 3.x.</p></div></footer>
</body>
</html>
