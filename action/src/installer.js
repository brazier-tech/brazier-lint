import * as core from '@actions/core';
import * as github from '@actions/github';
import * as toolCache from '@actions/tool-cache';

import path from 'node:path';

import { createHash } from 'node:crypto';
import { createReadStream } from 'node:fs';
import { access, chmod, mkdtemp, readFile, readdir, rm } from 'node:fs/promises';
import { execFile } from 'node:child_process';
import { promisify } from 'node:util';

const execFileAsync = promisify(execFile);

const OWNER = 'brazier-tech';
const REPOSITORY = 'brazier-lint';
const TOOL_NAME = 'brazier-lint';
const CHECKSUM_FILE = 'SHA256SUMS.txt';

const VERSION_PATTERN = /^v?(\d+\.\d+\.\d+)$/;
const RELEASE_PATTERN = /^v\d+\.\d+\.\d+$/;

const PLATFORMS = Object.freeze({
    'linux-x64': {
        extension: 'tar.gz',
        executable: 'brazier-lint',
        libraryDirectory: 'lib',
        libraryPattern: /^libclang\.so$/
    },

    'windows-x64': {
        extension: 'zip',
        executable: 'brazier-lint.exe',
        libraryDirectory: 'bin',
        libraryPattern: /^libclang\.dll$/i
    },

    'macos-arm64': {
        extension: 'tar.gz',
        executable: 'brazier-lint',
        libraryDirectory: 'lib',
        libraryPattern: /^libclang.*\.dylib$/
    }
});

export function detectPlatform() {
    const platforms = {
        linux: 'linux',
        win32: 'windows',
        darwin: 'macos'
    };

    const os = platforms[process.platform];
    const architecture = process.arch;

    if (!os) {
        throw new Error(
            `Unsupported operating system: ${process.platform}.`
        );
    }

    const platform = `${os}-${architecture}`;

    if (!Object.hasOwn(PLATFORMS, platform)) {
        throw new Error(
            `Unsupported platform: ${platform}. ` +
            `Supported platforms: ${Object.keys(PLATFORMS).join(', ')}.`
        );
    }

    return platform;
}

export function normalizeVersion(version) {
    const value = version.trim();

    if (value === 'latest') {
        return value;
    }

    const match = value.match(VERSION_PATTERN);

    if (!match) {
        throw new Error(
            `Invalid BrazierLint version: ${value}. ` +
            'Expected latest, vX.Y.Z or X.Y.Z.'
        );
    }

    return `v${match[1]}`;
}

function getClient(token) {
    if (!token) {
        throw new Error('A GitHub token is required.');
    }

    return github.getOctokit(token);
}

export async function resolveVersion(version, token) {
    const normalized = normalizeVersion(version);

    if (normalized !== 'latest') {
        core.info(`Selected BrazierLint version: ${normalized}`);

        return normalized;
    }

    core.info('Resolving the latest stable BrazierLint release.');

    const client = getClient(token);

    const { data: latest } =
        await client.rest.repos.getLatestRelease({
            owner: OWNER,
            repo: REPOSITORY
        });

    if (RELEASE_PATTERN.test(latest.tag_name)) {
        core.info(`Resolved BrazierLint version: ${latest.tag_name}`);

        return latest.tag_name;
    }

    const releases = client.paginate.iterator(
        client.rest.repos.listReleases,
        {
            owner: OWNER,
            repo: REPOSITORY,
            per_page: 100
        }
    );

    for await (const response of releases) {
        const release = response.data.find(item =>
            !item.draft &&
            !item.prerelease &&
            RELEASE_PATTERN.test(item.tag_name)
        );

        if (release) {
            core.info(`Resolved BrazierLint version: ${release.tag_name}`);

            return release.tag_name;
        }
    }

    throw new Error('No stable BrazierLint release was found.');
}

async function getRelease(version, token) {
    const client = getClient(token);

    const { data: release } =
        await client.rest.repos.getReleaseByTag({
            owner: OWNER,
            repo: REPOSITORY,
            tag: version
        });

    if (release.draft || release.prerelease) {
        throw new Error(
            `BrazierLint ${version} is not a stable release.`
        );
    }

    return release;
}

function getAsset(release, name) {
    const assets = release.assets.filter(
        asset => asset.name === name
    );

    if (assets.length !== 1) {
        throw new Error(
            `Missing or ambiguous release asset: ${name}.`
        );
    }

    return assets[0];
}

async function downloadAsset(asset, destination) {
    core.info(`Downloading ${asset.name}.`);

    return toolCache.downloadTool(
        asset.browser_download_url,
        destination
    );
}

export function parseChecksum(content, archiveName) {
    const entries = content
        .split(/\r?\n/)
        .map(line => line.trim())
        .filter(Boolean);

    const matches = [];

    for (const entry of entries) {
        const match = entry.match(
            /^([a-fA-F0-9]{64})\s+\*?(.+)$/
        );

        if (!match) {
            continue;
        }

        if (match[2] === archiveName) {
            matches.push(match[1].toLowerCase());
        }
    }

    if (matches.length !== 1) {
        throw new Error(
            `Missing or ambiguous checksum for ${archiveName}.`
        );
    }

    return matches[0];
}

async function calculateChecksum(file) {
    const hash = createHash('sha256');
    const stream = createReadStream(file);

    for await (const chunk of stream) {
        hash.update(chunk);
    }

    return hash.digest('hex');
}

async function verifyChecksum(file, expected) {
    const actual = await calculateChecksum(file);

    if (actual !== expected) {
        throw new Error(
            `SHA-256 checksum mismatch for ${path.basename(file)}. ` +
            `Expected ${expected}, received ${actual}.`
        );
    }

    core.info('SHA-256 checksum verified successfully.');
}

async function getArchive({
    release,
    version,
    platform,
    archiveName,
    temporaryDirectory
}) {
    const archiveAsset = getAsset(release, archiveName);
    const checksumAsset = getAsset(release, CHECKSUM_FILE);

    const checksumPath = path.join(
        temporaryDirectory,
        CHECKSUM_FILE
    );

    await downloadAsset(checksumAsset, checksumPath);

    const checksumContent = await readFile(
        checksumPath,
        'utf8'
    );

    const expected = parseChecksum(
        checksumContent,
        archiveName
    );

    const cacheVersion = version.substring(1);
    const cacheName = `${TOOL_NAME}-${platform}-${expected}`;

    const cachedDirectory = toolCache.find(
        cacheName,
        cacheVersion,
        process.arch
    );

    if (cachedDirectory) {
        const cachedArchive = path.join(
            cachedDirectory,
            archiveName
        );

        core.info(`Found cached BrazierLint archive: ${archiveName}.`);

        try {
            await verifyChecksum(cachedArchive, expected);

            return cachedArchive;
        } catch {
            core.warning(
                'The cached archive is invalid. Downloading a fresh copy.'
            );
        }
    }

    const archivePath = path.join(
        temporaryDirectory,
        archiveName
    );

    await downloadAsset(archiveAsset, archivePath);
    await verifyChecksum(archivePath, expected);

    if (!cachedDirectory) {
        try {
            await toolCache.cacheFile(
                archivePath,
                archiveName,
                cacheName,
                cacheVersion,
                process.arch
            );

            core.info('BrazierLint archive cached successfully.');
        } catch (error) {
            core.warning(
                `Unable to cache BrazierLint: ${error.message}`
            );
        }
    }

    return archivePath;
}

async function extractArchive(archive, platform) {
    const configuration = PLATFORMS[platform];

    core.info(`Extracting ${path.basename(archive)}.`);

    if (configuration.extension === 'zip') {
        return toolCache.extractZip(archive);
    }

    if (configuration.extension === 'tar.gz') {
        return toolCache.extractTar(
            archive,
            undefined,
            'xz'
        );
    }

    throw new Error(
        `Unsupported archive format: ${configuration.extension}.`
    );
}

async function verifyInstallation(directory, platform) {
    const configuration = PLATFORMS[platform];

    const executable = path.join(
        directory,
        'bin',
        configuration.executable
    );

    try {
        await access(executable);
    } catch {
        throw new Error(
            `BrazierLint executable not found: ${executable}.`
        );
    }

    if (process.platform !== 'win32') {
        await chmod(executable, 0o755);
    }

    const libraryDirectory = path.join(
        directory,
        configuration.libraryDirectory
    );

    let libraries;

    try {
        libraries = await readdir(libraryDirectory);
    } catch {
        throw new Error(
            `Library directory not found: ${libraryDirectory}.`
        );
    }

    const library = libraries.find(
        name => configuration.libraryPattern.test(name)
    );

    if (!library) {
        throw new Error(
            `libclang was not found in ${libraryDirectory}.`
        );
    }

    const libraryPath = path.join(
        libraryDirectory,
        library
    );

    try {
        await access(libraryPath);
    } catch {
        throw new Error(
            `libclang is unavailable: ${libraryPath}.`
        );
    }

    core.info(`Found BrazierLint executable: ${executable}`);
    core.info(`Found libclang: ${libraryPath}`);

    return executable;
}

async function verifyVersion(executable, expectedVersion) {
    const { stdout } = await execFileAsync(
        executable,
        ['--version'],
        {
            encoding: 'utf8',
            timeout: 30000,
            windowsHide: true
        }
    );

    const output = stdout.trim();

    const match = output.match(/^BrazierLint (\d+\.\d+\.\d+)$/);

    if (!match) {
        throw new Error(
            `Unexpected BrazierLint version output: ${output}.`
        );
    }

    const actualVersion = `v${match[1]}`;

    if (actualVersion !== expectedVersion) {
        throw new Error(
            `BrazierLint version mismatch. ` +
            `Expected ${expectedVersion}, received ${actualVersion}.`
        );
    }

    core.info(`BrazierLint ${actualVersion} verified successfully.`);
}

export async function installBrazierLint({
    version = 'latest',
    platform = '',
    token
}) {
    const detectedPlatform = detectPlatform();

    if (platform && platform !== detectedPlatform) {
        throw new Error(
            `Platform mismatch. Requested ${platform}, ` +
            `but the current runner is ${detectedPlatform}.`
        );
    }

    const targetPlatform = detectedPlatform;
    const configuration = PLATFORMS[targetPlatform];

    const resolvedVersion = await resolveVersion(
        version,
        token
    );

    const archiveName = `${TOOL_NAME}-${targetPlatform}.${configuration.extension}`;

    core.startGroup(`Install BrazierLint ${resolvedVersion}`);

    let temporaryDirectory;

    try {
        core.info(`Platform: ${targetPlatform}`);
        core.info(`Archive: ${archiveName}`);

        if (!process.env.RUNNER_TEMP) {
            throw new Error(
                'The RUNNER_TEMP environment variable is not defined.'
            );
        }

        temporaryDirectory = await mkdtemp(
            path.join(process.env.RUNNER_TEMP, 'brazier-lint-')
        );

        const release = await getRelease(
            resolvedVersion,
            token
        );

        const archive = await getArchive({
            release,
            version: resolvedVersion,
            platform: targetPlatform,
            archiveName,
            temporaryDirectory
        });

        const directory = await extractArchive(
            archive,
            targetPlatform
        );

        const executable = await verifyInstallation(
            directory,
            targetPlatform
        );

        await verifyVersion(
            executable,
            resolvedVersion
        );

        core.addPath(path.dirname(executable));

        core.exportVariable(
            'BRAZIER_LINT_EXE',
            executable
        );

        core.exportVariable(
            'BRAZIER_LINT_VERSION',
            resolvedVersion
        );

        core.setOutput('version', resolvedVersion);

        core.info('BrazierLint installed successfully.');

        return {
            version: resolvedVersion,
            platform: targetPlatform,
            directory,
            executable
        };
    } finally {
        if (temporaryDirectory) {
            try {
                await rm(temporaryDirectory, {
                    recursive: true,
                    force: true
                });
            } catch (error) {
                core.warning(
                    `Unable to remove temporary files: ${error.message}`
                );
            }
        }

        core.endGroup();
    }
}