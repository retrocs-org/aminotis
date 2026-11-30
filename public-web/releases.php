<?php
declare(strict_types=1);

const AN_RELEASE_LIMIT = 1048576;
const AN_RELEASE_TTL = 300;
const AN_RELEASE_RETRY = 60;
const AN_RELEASE_STALE = 86400;

function aminotis_repository(): string
{
    $configured = getenv('AMINOTIS_GITHUB_REPOSITORY');
    return is_string($configured) && preg_match('/\A[A-Za-z0-9][A-Za-z0-9-]*\/[A-Za-z0-9][A-Za-z0-9_.-]*\z/', $configured)
        ? $configured : 'retrocs-org/aminotis';
}

function aminotis_release_fetch(string $repository): array
{
    $url = 'https://api.github.com/repos/' . $repository . '/releases?per_page=30';
    $headers = ['User-Agent: AmiNotis-website', 'Accept: application/vnd.github+json'];
    if (function_exists('curl_init')) {
        $curl = curl_init($url);
        if ($curl === false) {
            return [0, ''];
        }
        $body = '';
        curl_setopt_array($curl, [
            CURLOPT_HTTPHEADER => $headers, CURLOPT_CONNECTTIMEOUT => 2, CURLOPT_TIMEOUT => 4,
            CURLOPT_FOLLOWLOCATION => false, CURLOPT_SSL_VERIFYPEER => true, CURLOPT_SSL_VERIFYHOST => 2,
            CURLOPT_WRITEFUNCTION => static function ($handle, string $chunk) use (&$body): int {
                if (strlen($body) + strlen($chunk) > AN_RELEASE_LIMIT) {
                    return 0;
                }
                $body .= $chunk;
                return strlen($chunk);
            },
        ]);
        return curl_exec($curl) === false ? [0, ''] : [(int)curl_getinfo($curl, CURLINFO_RESPONSE_CODE), $body];
    }

    $context = stream_context_create([
        'http' => ['header' => implode("\r\n", $headers), 'timeout' => 4,
                   'follow_location' => 0, 'ignore_errors' => true],
        'ssl' => ['verify_peer' => true, 'verify_peer_name' => true],
    ]);
    $body = @file_get_contents($url, false, $context, 0, AN_RELEASE_LIMIT + 1);
    $responseHeaders = function_exists('http_get_last_response_headers')
        ? http_get_last_response_headers() : ($http_response_header ?? []);
    preg_match('/\s([0-9]{3})(?:\s|$)/', $responseHeaders[0] ?? '', $status);
    return is_string($body) && strlen($body) <= AN_RELEASE_LIMIT ? [(int)($status[1] ?? 0), $body] : [0, ''];
}

function aminotis_release_payload(array $raw, string $repository): ?array
{
    $tag = $raw['tag_name'] ?? null;
    if (($raw['draft'] ?? null) !== false || ($raw['prerelease'] ?? null) !== false ||
        !is_string($tag) || !preg_match('/\Av?([0-9]+\.[0-9]+(?:\.[0-9]+)?)\z/', $tag, $match) ||
        !is_array($raw['assets'] ?? null)) {
        return null;
    }
    $version = $match[1];
    $base = 'https://github.com/' . $repository;
    $assets = [];
    foreach ($raw['assets'] as $asset) {
        if (!is_array($asset)) {
            continue;
        }
        $name = $asset['name'] ?? '';
        if (is_string($name) && ($asset['state'] ?? '') === 'uploaded' &&
            is_int($asset['size'] ?? null) && $asset['size'] > 0 &&
            ($asset['browser_download_url'] ?? '') === $base . '/releases/download/' . $tag . '/' . $name) {
            $assets[$name] = $asset;
        }
    }

    $files = [];
    foreach ([
        ['.lha', 'Amiga runtime', 'Workbench installer and native tools'],
        ['-sdk.zip', 'Developer SDK', 'C headers, examples and protocol documentation'],
        ['-source.tar.gz', 'Source code', 'Full AmiNotis source and PHP website'],
    ] as [$suffix, $title, $description]) {
        $name = 'AmiNotis-' . $version . $suffix;
        $asset = $assets[$name] ?? null;
        if ($asset === null && $suffix === '-sdk.zip') {
            $name = 'AmiNotis-' . $version . '-sdk.tar.gz';
            $asset = $assets[$name] ?? null;
        }
        $files[] = [
            'title' => $title, 'description' => $description, 'bytes' => $asset['size'] ?? null,
            'url' => $asset['browser_download_url'] ?? ($suffix === '-source.tar.gz' ?
                $base . '/archive/refs/tags/' . $tag . '.tar.gz' : null),
            'checksum' => $assets[$name . '.sha256']['browser_download_url'] ?? null,
        ];
    }
    $published = $raw['published_at'] ?? null;
    $date = is_string($published) && preg_match('/\A(\d{4}-\d{2}-\d{2})T\d{2}:\d{2}:\d{2}Z\z/', $published, $parts)
        ? $parts[1] : null;
    return ['version' => $version, 'files' => $files, 'notes' => $base . '/releases/tag/' . $tag, 'date' => $date];
}

function aminotis_release_catalog(?callable $fetch = null, ?string $cache = null, ?int $now = null): array
{
    $repository = aminotis_repository();
    $cache ??= sys_get_temp_dir() . '/aminotis-release-' . hash('sha256', __DIR__ . $repository) . '.json';
    $now ??= time();
    $body = is_link($cache) ? false : @file_get_contents($cache, false, null, 0, AN_RELEASE_LIMIT + 1024);
    $record = is_string($body) ? json_decode($body, true) : [];
    if (!is_array($record) || ($record['repository'] ?? null) !== $repository ||
        !is_int($record['checked'] ?? null) || $record['checked'] > $now ||
        !is_int($record['confirmed'] ?? null) || $record['confirmed'] > $record['checked']) {
        $record = [];
    }
    $offline = $fetch === null && getenv('AMINOTIS_RELEASE_OFFLINE') === '1';
    if (!$offline && (!$record || $now - $record['checked'] >=
        (!empty($record['failed']) ? AN_RELEASE_RETRY : AN_RELEASE_TTL))) {
        $fetch ??= 'aminotis_release_fetch';
        [$status, $body] = $fetch($repository);
        $raw = $status === 200 && strlen($body) <= AN_RELEASE_LIMIT ? json_decode($body, true) : null;
        $success = $status === 404 || (is_array($raw) && array_values($raw) === $raw);
        if ($success) {
            $record = ['raw' => $raw, 'confirmed' => $now];
        }
        $record += ['raw' => null, 'confirmed' => 0];
        $record['repository'] = $repository;
        $record['checked'] = $now;
        $record['failed'] = !$success;
        $encoded = json_encode($record, JSON_INVALID_UTF8_SUBSTITUTE);
        if (is_string($encoded) && strlen($encoded) < AN_RELEASE_LIMIT + 1024 && !is_link($cache)) {
            $tmp = @tempnam(dirname($cache), '.aminotis-');
            if ($tmp !== false) {
                @chmod($tmp, 0600);
                if (@file_put_contents($tmp, $encoded) !== false) {
                    @rename($tmp, $cache);
                }
                if (is_file($tmp)) {
                    @unlink($tmp);
                }
            }
        }
    }
    $confirmed = $record['confirmed'] ?? 0;
    $recent = $confirmed > 0 && $now - $confirmed < AN_RELEASE_STALE;
    $releases = [];
    if ($recent && is_array($record['raw'] ?? null)) {
        // An existing cache may contain a single release from the old endpoint.
        $entries = isset($record['raw']['tag_name']) ? [$record['raw']] : $record['raw'];
        foreach ($entries as $entry) {
            $release = is_array($entry) ? aminotis_release_payload($entry, $repository) : null;
            if ($release !== null) {
                $releases[$release['version']] ??= $release;
            }
        }
        uksort($releases, static fn(string $a, string $b): int => version_compare($b, $a));
    }
    $releases = array_values($releases);
    $release = $releases[0] ?? null;
    $available = $recent && !$offline && empty($record['failed']);
    return ['release' => $release, 'earlier' => array_slice($releases, 1), 'status' => $release !== null ?
        ($available ? 'ready' : 'stale') : ($available ? 'unreleased' : 'unavailable')];
}
