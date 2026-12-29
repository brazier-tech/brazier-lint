import * as core from '@actions/core';
import * as github from '@actions/github';
import artifact from '@actions/artifact';

import path from 'node:path';

import { execFile } from 'node:child_process';
import { promisify } from 'node:util';

import {
    mkdtemp,
    writeFile,
    readFile,
    realpath,
    stat,
    rm
} from 'node:fs/promises';

import {
    resolveVersion,
    detectPlatform,
    installBrazierLint
} from './installer.js';

const execFileAsync = promisify(execFile);

const SUPPORTED_EXTENSIONS = new Set([
    '.cpp',
    '.hpp'
]);

const PLATFORMS = Object.freeze({
    'linux-x64': {
        runner: 'ubuntu-22.04',
        compiler: 'g++'
    },

    'windows-x64': {
        runner: 'windows-2022',
        compiler: 'cl'
    },

    'macos-arm64': {
        runner: 'macos-latest',
        compiler: 'clang++'
    }
});

const INPUT_ARTIFACT_NAME = 'brazier-lint-input';
const REPORT_ARTIFACT_NAME = 'brazier-lint-report';

const INPUT_RETENTION_DAYS = 1;
const REPORT_RETENTION_DAYS = 7;

const MAX_GIT_OUTPUT_SIZE = 128 * 1024 * 1024;
const MAX_PROCESS_OUTPUT_SIZE = 16 * 1024 * 1024;

function getWorkspace() {
    const workspace = process.env.GITHUB_WORKSPACE;

    if (!workspace) {
        throw new Error(
            'The GITHUB_WORKSPACE environment variable is not defined.'
        );
    }

    return path.resolve(workspace);
}

function getRunnerTemp() {
    const directory = process.env.RUNNER_TEMP;

    if (!directory) {
        throw new Error(
            'The RUNNER_TEMP environment variable is not defined.'
        );
    }

    return directory;
}

function getRunAttempt() {
    return process.env.GITHUB_RUN_ATTEMPT || '1';
}

function getInputArtifactName() {
    return `${INPUT_ARTIFACT_NAME}-${getRunAttempt()}`;
}

function getReportArtifactName(platform) {
    return `${REPORT_ARTIFACT_NAME}-${platform}-${getRunAttempt()}`;
}

function isOutsideWorkspace(relative) {
    return relative === '..' ||
        relative.startsWith(`..${path.sep}`) ||
        path.isAbsolute(relative);
}

export function normalizeSourceDirectory(directory) {
    const workspace = getWorkspace();

    const absolute = path.resolve(
        workspace,
        directory || '.'
    );

    const relative = path.relative(
        workspace,
        absolute
    );

    if (isOutsideWorkspace(relative)) {
        throw new Error(
            'The source directory must be inside the repository.'
        );
    }

    return relative.split(path.sep).join('/') || '.';
}

export function normalizePatterns(patterns) {
    return patterns
        .split(/\r?\n/)
        .map(pattern => pattern.trim())
        .filter(Boolean)
        .map(pattern => {
            const normalized = pattern
                .replaceAll('\\', '/')
                .replace(/^\.\//, '');

            if (normalized.startsWith('/') ||
                normalized.startsWith('!') ||
                normalized.split('/').includes('..') ||
                /^[a-zA-Z]:/.test(normalized)) {
                throw new Error(
                    `Invalid platform path pattern: ${pattern}.`
                );
            }

            return normalized;
        });
}

function validatePlatform(platform) {
    if (!Object.hasOwn(PLATFORMS, platform)) {
        throw new Error(
            `Unsupported platform: ${platform}. ` +
            `Supported platforms: ${Object.keys(PLATFORMS).join(', ')}.`
        );
    }
}

function validateCommit(commit) {
    if (!/^(?:[a-fA-F0-9]{40}|[a-fA-F0-9]{64})$/.test(commit)) {
        throw new Error('Invalid Git commit SHA.');
    }
}

function validateFilePath(file) {
    if (typeof file !== 'string' ||
        file.length === 0 ||
        file.includes('\n') ||
        file.includes('\r') ||
        file.includes('\0') ||
        file.includes('\\') ||
        file.startsWith('/') ||
        /^[a-zA-Z]:/.test(file) ||
        file.split('/').some(part =>
            part === '..' || part === '.' || part === ''
        )) {
        throw new Error(
            'An unsupported file path was found in the repository.'
        );
    }
}

function isSupportedFile(file) {
    return SUPPORTED_EXTENSIONS.has(
        path.posix.extname(file)
    );
}

function isInsideSourceDirectory(file, sourceDirectory) {
    return sourceDirectory === '.' ||
        file.startsWith(`${sourceDirectory}/`);
}

async function executeGit(args) {
    const { stdout } = await execFileAsync(
        'git',
        args,
        {
            cwd: getWorkspace(),
            encoding: 'utf8',
            maxBuffer: MAX_GIT_OUTPUT_SIZE,
            windowsHide: true
        }
    );

    return stdout;
}

async function getCommitSha() {
    const pr = github.context.payload.pull_request;

    const commit = pr?.head?.sha || github.context.sha;

    validateCommit(commit);

    const checkedOutCommit = (
        await executeGit([
            'rev-parse',
            'HEAD'
        ])
    ).trim();

    if (checkedOutCommit !== commit) {
        throw new Error(
            `Checked-out commit does not match the requested commit. ` +
            `Expected ${commit}, received ${checkedOutCommit}.`
        );
    }

    return commit;
}

async function getTrackedFiles(commit, sourceDirectory) {
    const output = await executeGit([
        'ls-tree',
        '-r',
        '-z',
        '--full-tree',
        commit
    ]);

    const files = new Set();

    for (const entry of output.split('\0')) {
        if (!entry) {
            continue;
        }

        const separator = entry.indexOf('\t');

        if (separator === -1) {
            throw new Error('Invalid git ls-tree output.');
        }

        const metadata = entry.substring(0, separator);
        const file = entry.substring(separator + 1);

        const [mode, type] = metadata.split(' ');

        if (type !== 'blob' ||
            (mode !== '100644' && mode !== '100755')) {
            continue;
        }

        if (!isSupportedFile(file)) {
            continue;
        }

        if (!isInsideSourceDirectory(file, sourceDirectory)) {
            continue;
        }

        validateFilePath(file);

        files.add(file);
    }

    return files;
}

async function getChangedFiles(base, head) {
    validateCommit(base);
    validateCommit(head);

    const output = await executeGit([
        'diff',
        '--name-only',
        '--diff-filter=ACMR',
        '--find-renames',
        '-z',
        `${base}...${head}`,
        '--'
    ]);

    return new Set(
        output.split('\0').filter(Boolean)
    );
}

export async function collectFiles({
    sourceDirectory,
    changedOnly,
    commit
}) {
    const trackedFiles = await getTrackedFiles(
        commit,
        sourceDirectory
    );

    const pr = github.context.payload.pull_request;

    if (!changedOnly || !pr) {
        core.info('Selecting all tracked C++ source files.');

        return [...trackedFiles].sort();
    }

    core.info('Selecting C++ files changed in the pull request.');

    const changedFiles = await getChangedFiles(
        pr.base.sha,
        commit
    );

    return [...changedFiles]
        .filter(file => trackedFiles.has(file))
        .sort();
}

export function resolveFilePlatform({
    file,
    sourceDirectory,
    patterns,
    defaultPlatform
}) {
    const relative = sourceDirectory === '.'
        ? file
        : file.substring(sourceDirectory.length + 1);

    const matches = [];

    for (const [platform, platformPatterns] of Object.entries(patterns)) {
        const matched = platformPatterns.some(pattern =>
            path.posix.matchesGlob(relative, pattern)
        );

        if (matched) {
            matches.push(platform);
        }
    }

    if (matches.length > 1) {
        throw new Error(
            `A source file matches multiple platform configurations: ` +
            `${matches.join(', ')}.`
        );
    }

    return matches[0] ?? defaultPlatform;
}

export function distributeFiles({
    files,
    sourceDirectory,
    patterns,
    defaultPlatform
}) {
    validatePlatform(defaultPlatform);

    const groups = new Map();

    for (const platform of Object.keys(PLATFORMS)) {
        groups.set(platform, []);
    }

    for (const file of files) {
        const platform = resolveFilePlatform({
            file,
            sourceDirectory,
            patterns,
            defaultPlatform
        });

        validatePlatform(platform);

        groups.get(platform).push(file);
    }

    return groups;
}

export function createMatrix(groups, artifactName) {
    const include = [];

    for (const [platform, files] of groups) {
        if (files.length === 0) {
            continue;
        }

        const configuration = PLATFORMS[platform];

        include.push({
            platform,
            runner: configuration.runner,
            compiler: configuration.compiler,
            fileCount: files.length,
            inputArtifact: artifactName
        });
    }

    return { include };
}

async function removeTemporaryDirectory(directory) {
    try {
        await rm(directory, {
            recursive: true,
            force: true
        });
    } catch (error) {
        core.warning(
            `Unable to remove temporary files: ${error.message}`
        );
    }
}

async function uploadFileLists({
    groups,
    artifactName,
    commit,
    version,
    sourceDirectory
}) {
    const directory = await mkdtemp(
        path.join(getRunnerTemp(), 'brazier-lint-input-')
    );

    try {
        const paths = [];

        const manifest = {
            schema: 1,
            commit,
            version,
            sourceDirectory,
            platforms: {}
        };

        for (const [platform, files] of groups) {
            if (files.length === 0) {
                continue;
            }

            const filePath = path.join(
                directory,
                `${platform}.txt`
            );

            await writeFile(
                filePath,
                `${files.join('\n')}\n`,
                'utf8'
            );

            manifest.platforms[platform] = files.length;

            paths.push(filePath);
        }

        if (paths.length === 0) {
            return;
        }

        const manifestPath = path.join(
            directory,
            'manifest.json'
        );

        await writeFile(
            manifestPath,
            JSON.stringify(manifest, null, 2),
            'utf8'
        );

        paths.push(manifestPath);

        const result = await artifact.uploadArtifact(
            artifactName,
            paths,
            directory,
            {
                retentionDays: INPUT_RETENTION_DAYS
            }
        );

        if (!result.id) {
            throw new Error(
                'Unable to upload BrazierLint input files.'
            );
        }

        core.info(`Uploaded input artifact: ${artifactName}.`);
        core.info(`Artifact ID: ${result.id}.`);
    } finally {
        await removeTemporaryDirectory(directory);
    }
}

function getPlatformPatterns() {
    return {
        'linux-x64': normalizePatterns(
            core.getInput('linux-paths')
        ),

        'windows-x64': normalizePatterns(
            core.getInput('windows-paths')
        ),

        'macos-arm64': normalizePatterns(
            core.getInput('macos-paths')
        )
    };
}

export async function detectFiles() {
    const sourceDirectory = normalizeSourceDirectory(
        core.getInput('source-directory') || '.'
    );

    const changedOnly = core.getBooleanInput('changed-only');

    const defaultPlatform =
        core.getInput('default-platform') || 'linux-x64';

    const requestedVersion =
        core.getInput('version') || 'latest';

    const token = core.getInput('token', {
        required: true
    });

    const patterns = getPlatformPatterns();

    validatePlatform(defaultPlatform);

    core.startGroup('Detect C++ source files');

    try {
        const commit = await getCommitSha();

        core.info(`Source directory: ${sourceDirectory}`);
        core.info(`Commit: ${commit}`);
        core.info(`Changed files only: ${changedOnly}`);
        core.info(`Default platform: ${defaultPlatform}`);

        const files = await collectFiles({
            sourceDirectory,
            changedOnly,
            commit
        });

        const groups = distributeFiles({
            files,
            sourceDirectory,
            patterns,
            defaultPlatform
        });

        const artifactName = getInputArtifactName();

        const matrix = createMatrix(
            groups,
            artifactName
        );

        const hasFiles = files.length > 0;

        core.info(`Selected files: ${files.length}`);

        for (const [platform, platformFiles] of groups) {
            core.info(`${platform}: ${platformFiles.length}`);
        }

        const version = await resolveVersion(
            requestedVersion,
            token
        );

        if (hasFiles) {
            await uploadFileLists({
                groups,
                artifactName,
                commit,
                version,
                sourceDirectory
            });
        } else {
            core.info('No C++ files require analysis.');
        }

        core.setOutput('version', version);
        core.setOutput('matrix', JSON.stringify(matrix));
        core.setOutput('has-files', hasFiles);
        core.setOutput('file-count', files.length);
        core.setOutput('commit-sha', commit);

        core.info('Platform matrix generated successfully.');
        core.info(JSON.stringify(matrix, null, 2));

        return {
            version,
            matrix,
            hasFiles,
            fileCount: files.length,
            commit
        };
    } finally {
        core.endGroup();
    }
}

async function downloadFileList({
    artifactName,
    platform,
    directory,
    commit,
    sourceDirectory
}) {
    if (!/^brazier-lint-input-\d+$/.test(artifactName)) {
        throw new Error('Invalid input artifact name.');
    }

    core.info(`Downloading input artifact: ${artifactName}.`);

    const result = await artifact.getArtifact(artifactName);

    if (!result.artifact?.id) {
        throw new Error(
            `Input artifact not found: ${artifactName}.`
        );
    }

    await artifact.downloadArtifact(
        result.artifact.id,
        {
            path: directory
        }
    );

    const manifestPath = path.join(
        directory,
        'manifest.json'
    );

    const manifest = JSON.parse(
        await readFile(manifestPath, 'utf8')
    );

    if (manifest.schema !== 1 ||
        manifest.commit !== commit ||
        manifest.sourceDirectory !== sourceDirectory ||
        typeof manifest.version !== 'string' ||
        !/^v\d+\.\d+\.\d+$/.test(manifest.version) ||
        !manifest.platforms ||
        !Number.isSafeInteger(manifest.platforms[platform]) ||
        manifest.platforms[platform] < 1) {
        throw new Error(
            'The input artifact contains an invalid or outdated manifest.'
        );
    }

    const fileList = path.join(
        directory,
        `${platform}.txt`
    );

    const content = await readFile(
        fileList,
        'utf8'
    );

    const files = content
        .split(/\r?\n/)
        .filter(Boolean);

    if (files.length !== manifest.platforms[platform]) {
        throw new Error(
            'The input file count does not match the manifest.'
        );
    }

    if (new Set(files).size !== files.length) {
        throw new Error(
            'The input artifact contains duplicate files.'
        );
    }

    const trackedFiles = await getTrackedFiles(
        commit,
        sourceDirectory
    );

    for (const file of files) {
        validateFilePath(file);

        if (!trackedFiles.has(file)) {
            throw new Error(
                'The input artifact contains an untracked or unsupported file.'
            );
        }
    }

    return {
        files,
        version: manifest.version
    };
}

async function validateSourceFiles(files) {
    const workspace = await realpath(getWorkspace());

    for (const file of files) {
        const absolute = path.resolve(workspace, file);
        const resolved = await realpath(absolute);

        const relative = path.relative(
            workspace,
            resolved
        );

        if (isOutsideWorkspace(relative)) {
            throw new Error(
                'A selected source file resolves outside the repository.'
            );
        }

        const information = await stat(resolved);

        if (!information.isFile()) {
            throw new Error(
                'A selected source path is not a regular file.'
            );
        }
    }
}

async function validateCompilationDatabase(directory) {
    const absolute = path.resolve(
        getWorkspace(),
        directory
    );

    const databasePath = path.join(
        absolute,
        'compile_commands.json'
    );

    let information;

    try {
        information = await stat(databasePath);
    } catch {
        throw new Error(
            `Compilation database not found: ${databasePath}.`
        );
    }

    if (!information.isFile() || information.size === 0) {
        throw new Error(
            `Invalid compilation database: ${databasePath}.`
        );
    }

    core.info(`Compilation database: ${databasePath}`);

    return absolute;
}

async function runLinter({
    executable,
    fileList,
    compilationDatabase,
    reportPath
}) {
    const args = [
        '--files-from',
        fileList,
        '-p',
        compilationDatabase,
        '--format',
        'json',
        '--output',
        reportPath
    ];

    try {
        await execFileAsync(
            executable,
            args,
            {
                cwd: getWorkspace(),
                encoding: 'utf8',
                maxBuffer: MAX_PROCESS_OUTPUT_SIZE,
                windowsHide: true
            }
        );

        return 0;
    } catch (error) {
        if (error.code === 1) {
            return 1;
        }

        if (error.code === 2) {
            throw new Error(
                `BrazierLint encountered a technical error. ` +
                `${String(error.stderr || '').trim()}`
            );
        }

        throw new Error(
            `BrazierLint execution failed: ${error.message}`
        );
    }
}

function normalizeDiagnosticPath(file) {
    const workspace = getWorkspace();

    const absolute = path.resolve(
        workspace,
        file
    );

    const relative = path.relative(
        workspace,
        absolute
    );

    if (isOutsideWorkspace(relative)) {
        throw new Error(
            'A diagnostic references a file outside the repository.'
        );
    }

    return relative.split(path.sep).join('/');
}

export function validateReport({
    report,
    files,
    version,
    exitCode
}) {
    if (!report ||
        typeof report !== 'object' ||
        typeof report.version !== 'string' ||
        !Array.isArray(report.diagnostics) ||
        !Number.isSafeInteger(report.files_checked) ||
        !Number.isSafeInteger(report.errors) ||
        !Number.isSafeInteger(report.warnings) ||
        report.files_checked < 0 ||
        report.errors < 0 ||
        report.warnings < 0) {
        throw new Error('Invalid BrazierLint report format.');
    }

    if (`v${report.version}` !== version) {
        throw new Error(
            'The report version does not match the installed linter.'
        );
    }

    if (report.files_checked !== files.length) {
        throw new Error(
            `Incomplete analysis. Expected ${files.length} files, ` +
            `received ${report.files_checked}.`
        );
    }

    const selectedFiles = new Set(files);

    let errors = 0;
    let warnings = 0;

    for (const issue of report.diagnostics) {
        if (!issue ||
            typeof issue.file !== 'string' ||
            typeof issue.code !== 'string' ||
            typeof issue.message !== 'string' ||
            !Number.isSafeInteger(issue.line) ||
            !Number.isSafeInteger(issue.column) ||
            issue.line < 1 ||
            issue.column < 1 ||
            issue.code.length === 0) {
            throw new Error(
                'Invalid diagnostic in BrazierLint report.'
            );
        }

        issue.file = normalizeDiagnosticPath(issue.file);

        if (!selectedFiles.has(issue.file)) {
            throw new Error(
                'A diagnostic references an unexpected source file.'
            );
        }

        if (issue.severity === 'error') {
            errors++;
        } else if (issue.severity === 'warning') {
            warnings++;
        } else {
            throw new Error(
                'Unsupported diagnostic severity.'
            );
        }
    }

    if (errors !== report.errors ||
        warnings !== report.warnings) {
        throw new Error(
            'Diagnostic counts do not match report totals.'
        );
    }

    if ((exitCode === 0 && errors > 0) ||
        (exitCode === 1 && errors === 0)) {
        throw new Error(
            'BrazierLint exit code does not match report contents.'
        );
    }

    return report;
}

async function uploadReport({
    report,
    platform,
    directory
}) {
    const artifactName = getReportArtifactName(platform);

    const reportPath = path.join(
        directory,
        `${platform}.json`
    );

    await writeFile(
        reportPath,
        JSON.stringify(report, null, 2),
        'utf8'
    );

    const result = await artifact.uploadArtifact(
        artifactName,
        [reportPath],
        directory,
        {
            retentionDays: REPORT_RETENTION_DAYS
        }
    );

    if (!result.id) {
        throw new Error(
            'Unable to upload the BrazierLint report.'
        );
    }

    core.info(`Uploaded report artifact: ${artifactName}.`);
    core.info(`Artifact ID: ${result.id}.`);

    return artifactName;
}

function setAnalysisOutputs({
    version,
    filesChecked,
    errors,
    warnings,
    commit,
    reportArtifact
}) {
    core.setOutput('version', version);
    core.setOutput('files-checked', filesChecked);
    core.setOutput('errors', errors);
    core.setOutput('warnings', warnings);
    core.setOutput('commit-sha', commit);
    core.setOutput('report-artifact', reportArtifact);
}

export async function analyzeFiles() {
    const sourceDirectory = normalizeSourceDirectory(
        core.getInput('source-directory') || '.'
    );

    const compilationDatabase =
        core.getInput('compilation-database') || 'build';

    const requestedVersion =
        core.getInput('version') || 'latest';

    const requestedPlatform =
        core.getInput('platform');

    const inputArtifact =
        core.getInput('input-artifact');

    const failOnWarnings =
        core.getBooleanInput('fail-on-warnings');

    const changedOnly =
        core.getBooleanInput('changed-only');

    const token = core.getInput('token', {
        required: true
    });

    const platform = detectPlatform();

    if (requestedPlatform &&
        requestedPlatform !== platform) {
        throw new Error(
            `Platform mismatch. Expected ${requestedPlatform}, ` +
            `received ${platform}.`
        );
    }

    const commit = await getCommitSha();

    const directory = await mkdtemp(
        path.join(getRunnerTemp(), 'brazier-lint-analysis-')
    );

    try {
        let files;
        let version;

        core.info(`Analysis platform: ${platform}`);
        core.info(`Source directory: ${sourceDirectory}`);
        core.info(`Commit: ${commit}`);

        if (inputArtifact) {
            const input = await downloadFileList({
                artifactName: inputArtifact,
                platform,
                directory,
                commit,
                sourceDirectory
            });

            files = input.files;
            version = input.version;

            if (requestedVersion !== 'latest') {
                const expectedVersion = await resolveVersion(
                    requestedVersion,
                    token
                );

                if (version !== expectedVersion) {
                    throw new Error(
                        'The requested version does not match the input artifact.'
                    );
                }
            }
        } else {
            files = await collectFiles({
                sourceDirectory,
                changedOnly,
                commit
            });

            const patterns = getPlatformPatterns();

            files = files.filter(file =>
                resolveFilePlatform({
                    file,
                    sourceDirectory,
                    patterns,
                    defaultPlatform: platform
                }) === platform
            );

            version = await resolveVersion(
                requestedVersion,
                token
            );
        }

        core.info(`Selected files: ${files.length}`);

        if (files.length === 0) {
            core.info('No C++ files require analysis.');

            setAnalysisOutputs({
                version,
                filesChecked: 0,
                errors: 0,
                warnings: 0,
                commit,
                reportArtifact: ''
            });

            return {
                version,
                filesChecked: 0,
                errors: 0,
                warnings: 0
            };
        }

        await validateSourceFiles(files);

        const database = await validateCompilationDatabase(
            compilationDatabase
        );

        const installation = await installBrazierLint({
            version,
            platform,
            token
        });

        const fileList = path.join(
            directory,
            'files.txt'
        );

        const reportPath = path.join(
            directory,
            'report.json'
        );

        await writeFile(
            fileList,
            `${files.join('\n')}\n`,
            'utf8'
        );

        core.startGroup('Run BrazierLint');

        let exitCode;

        try {
            exitCode = await runLinter({
                executable: installation.executable,
                fileList,
                compilationDatabase: database,
                reportPath
            });
        } finally {
            core.endGroup();
        }

        const content = await readFile(
            reportPath,
            'utf8'
        );

        const report = validateReport({
            report: JSON.parse(content),
            files,
            version,
            exitCode
        });

        report.schema = 1;
        report.commit = commit;
        report.platform = platform;
        report.files = files;

        core.info(`Files checked: ${report.files_checked}`);
        core.info(`Errors: ${report.errors}`);
        core.info(`Warnings: ${report.warnings}`);

        const reportArtifact = await uploadReport({
            report,
            platform,
            directory
        });

        setAnalysisOutputs({
            version,
            filesChecked: report.files_checked,
            errors: report.errors,
            warnings: report.warnings,
            commit,
            reportArtifact
        });

        if (report.errors > 0) {
            core.setFailed(
                `BrazierLint detected ${report.errors} errors.`
            );
        } else if (failOnWarnings && report.warnings > 0) {
            core.setFailed(
                `BrazierLint detected ${report.warnings} warnings.`
            );
        } else {
            core.info('BrazierLint analysis completed successfully.');
        }

        return {
            version,
            filesChecked: report.files_checked,
            errors: report.errors,
            warnings: report.warnings,
            reportArtifact
        };
    } finally {
        await removeTemporaryDirectory(directory);
    }
}