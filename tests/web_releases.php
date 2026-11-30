<?php
declare(strict_types=1);
require __DIR__ . '/../public-web/releases.php';

function expect(bool $condition, string $message): void
{
    if (!$condition) {
        throw new RuntimeException($message);
    }
}

$repo = aminotis_repository();
$base = 'https://github.com/' . $repo;
$prefix = $base . '/releases/download/v0.1/';
$asset = static fn(string $name, string $url): array =>
    ['state' => 'uploaded', 'name' => $name, 'size' => 1024, 'browser_download_url' => $url];
$raw = [
    'tag_name' => 'v0.1', 'draft' => false, 'prerelease' => false,
    'published_at' => '2026-11-27T01:29:00Z',
    'assets' => [
        $asset('AmiNotis-0.1.lha', $prefix . 'AmiNotis-0.1.lha'),
        $asset('AmiNotis-0.1.lha.sha256', $prefix . 'AmiNotis-0.1.lha.sha256'),
        $asset('AmiNotis-0.1-sdk.zip', 'https://example.org/not-a-release'),
    ],
];
$tmp = tempnam(sys_get_temp_dir(), 'aminotis-fixture-');
try {
    $catalog = aminotis_release_catalog(static fn() => [404, ''], $tmp, 1000);
    expect($catalog['status'] === 'unreleased', 'GitHub 404 should show unpublished');
    $older = ['tag_name' => '0.0.5', 'draft' => false, 'prerelease' => false,
        'assets' => [$asset('AmiNotis-0.0.5.lha', $base . '/releases/download/0.0.5/AmiNotis-0.0.5.lha')]];
    $preview = ['tag_name' => '0.2', 'draft' => false, 'prerelease' => true, 'assets' => []];
    $catalog = aminotis_release_catalog(static fn() => [200, json_encode([$older, $preview, $raw])], $tmp, 1301);
    expect($catalog['status'] === 'ready', 'A published release should become visible after refresh');
    $files = $catalog['release']['files'];
    expect($files[0]['checksum'] === $prefix . 'AmiNotis-0.1.lha.sha256', 'Runtime checksum');
    expect($files[1]['url'] === null, 'Unexpected external URLs are ignored');
    expect($files[2]['url'] === $base . '/archive/refs/tags/v0.1.tar.gz', 'Tagged source fallback');
    expect($catalog['release']['version'] === '0.1', 'Newest stable version is featured');
    expect($catalog['release']['date'] === '2026-11-27', 'Published date is available');
    expect(count($catalog['earlier']) === 1 &&
        $catalog['earlier'][0]['files'][0]['url'] === $base . '/releases/download/0.0.5/AmiNotis-0.0.5.lha',
        'Earlier releases include their runtime and exclude prereleases');
    $raw['assets'][2] = $asset('AmiNotis-0.1-sdk.zip', $prefix . 'AmiNotis-0.1-sdk.zip');
    expect(aminotis_release_payload($raw, $repo)['files'][1]['url'] === $prefix . 'AmiNotis-0.1-sdk.zip', 'SDK asset');
    $catalog = aminotis_release_catalog(static fn() => [503, ''], $tmp, 1602);
    expect($catalog['status'] === 'stale', 'Outage should preserve the last verified release');
    expect(count($catalog['earlier']) === 1, 'Outage preserves earlier releases');
    $raw['prerelease'] = true;
    expect(aminotis_release_payload($raw, $repo) === null, 'Prereleases must not be listed');
    echo "AmiNotis GitHub release tests passed.\n";
} finally {
    unlink($tmp);
}
