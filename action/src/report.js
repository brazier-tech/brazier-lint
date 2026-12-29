import * as core from '@actions/core';
import * as github from '@actions/github';
import artifact from '@actions/artifact';

import path from 'node:path';

import {
    mkdtemp,
    readFile,
    rm,
    stat
} from 'node:fs/promises';

import { validateReport } from './analyzer.js';
import { publishReview } from './review.js';
import { createTracking } from './tracking.js';

const REPORT_MARKER = '<!-- brazier-lint-report -->';
const INCOMPLETE_MARKER = '<!-- brazier-lint-incomplete -->';

const REPORT_ARTIFACT_NAME = 'brazier-lint-report';

const MAX_COMMENT_LENGTH = 60000;
const MAX_REPORT_SIZE = 64 * 1024 * 1024;

const SUPPORTED_PLATFORMS = new Set([
    'linux-x64',
    'windows-x64',
    'macos-arm64'
]);

export function escapeMarkdown(value) {
    return String(value)
        .replace(/[\r\n]+/g, ' ')
        .replace(/&/g, '&amp;')
        .replace(/</g, '&lt;')
        .replace(/>/g, '&gt;')
        .replace(/@/g, '&#64;')
        .replace(/([\\`*_{}\[\]()|~])/g, '\\$1');
}

function plural(count, singular, pluralForm) {
    return count === 1 ? singular : pluralForm;
}

function formatCount(count, singular, pluralForm) {
    return `${count} ${plural(count, singular, pluralForm)}`;
}

function getRepositoryUrl() {
    const { owner, repo } = github.context.repo;

    const server =
        process.env.GITHUB_SERVER_URL || 'https://github.com';

    return `${server}/${owner}/${repo}`;
}

function getWorkflowUrl() {
    return `${getRepositoryUrl()}/actions/runs/${github.context.runId}`;
}

function getCommitSha() {
    const pr = github.context.payload.pull_request;

    const commit = pr?.head?.sha || github.context.sha;

    if (!/^(?:[a-fA-F0-9]{40}|[a-fA-F0-9]{64})$/.test(commit)) {
        throw new Error('Invalid Git commit SHA.');
    }

    return commit;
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

function getReportArtifactName(platform) {
    return `${REPORT_ARTIFACT_NAME}-${platform}-${getRunAttempt()}`;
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
            'The analysis report contains an invalid source path.'
        );
    }

    const extension = path.posix.extname(file);

    if (extension !== '.cpp' && extension !== '.hpp') {
        throw new Error(
            'The analysis report contains an unsupported file type.'
        );
    }
}

export function parseMatrix(value) {
    if (!value) {
        throw new Error('The analysis matrix is missing.');
    }

    const matrix = JSON.parse(value);

    if (!matrix || !Array.isArray(matrix.include)) {
        throw new Error('Invalid analysis matrix.');
    }

    const platforms = new Set();

    for (const entry of matrix.include) {
        if (!entry ||
            !SUPPORTED_PLATFORMS.has(entry.platform) ||
            !Number.isSafeInteger(entry.fileCount) ||
            entry.fileCount < 1) {
            throw new Error(
                'Invalid platform configuration in the analysis matrix.'
            );
        }

        if (platforms.has(entry.platform)) {
            throw new Error(
                `Duplicate platform in the analysis matrix: ${entry.platform}.`
            );
        }

        platforms.add(entry.platform);
    }

    return matrix;
}

async function downloadReport({
    platform,
    fileCount,
    commit,
    version
}) {
    const artifactName = getReportArtifactName(platform);

    core.info(`Downloading report artifact: ${artifactName}.`);

    const result = await artifact.getArtifact(artifactName);

    if (!result.artifact?.id) {
        throw new Error(
            `Report artifact not found: ${artifactName}.`
        );
    }

    const directory = await mkdtemp(
        path.join(getRunnerTemp(), 'brazier-lint-report-')
    );

    try {
        await artifact.downloadArtifact(
            result.artifact.id,
            {
                path: directory
            }
        );

        const reportPath = path.join(
            directory,
            `${platform}.json`
        );

        const information = await stat(reportPath);

        if (!information.isFile() ||
            information.size === 0 ||
            information.size > MAX_REPORT_SIZE) {
            throw new Error(
                `Invalid analysis report size: ${artifactName}.`
            );
        }

        const content = await readFile(
            reportPath,
            'utf8'
        );

        const report = JSON.parse(content);

        if (!report ||
            report.schema !== 1 ||
            report.platform !== platform ||
            report.commit !== commit ||
            !Array.isArray(report.files)) {
            throw new Error(
                `Invalid or outdated analysis report: ${artifactName}.`
            );
        }

        if (report.files.length !== fileCount) {
            throw new Error(
                `Unexpected file count in ${artifactName}.`
            );
        }

        const files = new Set();

        for (const file of report.files) {
            validateFilePath(file);

            if (files.has(file)) {
                throw new Error(
                    `Duplicate source file in ${artifactName}.`
                );
            }

            files.add(file);
        }

        if (!Array.isArray(report.diagnostics)) {
            throw new Error(
                `Invalid diagnostics in ${artifactName}.`
            );
        }

        for (const issue of report.diagnostics) {
            if (!issue) {
                throw new Error('Invalid diagnostic.');
            }

            validateFilePath(issue.file);

            if (!files.has(issue.file)) {
                throw new Error(
                    'A diagnostic references an unexpected source file.'
                );
            }
        }

        validateReport({
            report,
            files: report.files,
            version,
            exitCode: report.errors > 0 ? 1 : 0
        });

        core.info(
            `${platform}: ${report.files_checked} files, ` +
            `${report.errors} errors, ${report.warnings} warnings.`
        );

        return report;
    } finally {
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
}

export function mergeReports(reports) {
    const diagnostics = [];
    const files = new Set();

    let errors = 0;
    let warnings = 0;

    for (const report of reports) {
        for (const file of report.files) {
            if (files.has(file)) {
                throw new Error(
                    'A source file was analyzed by multiple platforms.'
                );
            }

            files.add(file);
        }

        errors += report.errors;
        warnings += report.warnings;

        for (const issue of report.diagnostics) {
            diagnostics.push(issue);
        }
    }

    diagnostics.sort((a, b) =>
        a.file.localeCompare(b.file) ||
        a.line - b.line ||
        a.column - b.column ||
        a.code.localeCompare(b.code)
    );

    return {
        files: [...files].sort(),
        filesChecked: files.size,
        errors,
        warnings,
        diagnostics
    };
}

async function collectReports({
    matrix,
    commit,
    version
}) {
    const reports = [];

    let incomplete = false;

    for (const entry of matrix.include) {
        try {
            const report = await downloadReport({
                platform: entry.platform,
                fileCount: entry.fileCount,
                commit,
                version
            });

            reports.push(report);
        } catch (error) {
            incomplete = true;

            core.warning(
                `Unable to collect ${entry.platform} report: ${error.message}`
            );
        }
    }

    const merged = mergeReports(reports);

    const expectedFiles = matrix.include.reduce(
        (total, entry) => total + entry.fileCount,
        0
    );

    if (merged.filesChecked !== expectedFiles) {
        incomplete = true;
    }

    if (merged.diagnostics.some(issue => issue.code === 'BL-CLANG')) {
        incomplete = true;

        core.warning(
            'Clang could not fully analyze one or more source files. ' +
            'Review tracking has been disabled for this run.'
        );
    }

    return {
        ...merged,
        incomplete
    };
}

function getReportTitle({
    incomplete,
    filesChecked,
    errors,
    warnings
}) {
    if (incomplete) {
        return '⚠️ Analysis incomplete';
    }

    if (filesChecked === 0) {
        return '⚪ No C++ files changed';
    }

    if (errors > 0) {
        return '🔴 Changes required';
    }

    if (warnings > 0) {
        return '🟡 Changes recommended';
    }

    return '🟢 All checks passed';
}

function getReportDescription({
    version,
    incomplete,
    filesChecked,
    errors,
    warnings
}) {
    const linter = `**BrazierLint ${escapeMarkdown(version)}**`;

    if (incomplete) {
        return `${linter} could not complete the analysis. ` +
            'Check the workflow logs for more information.';
    }

    if (filesChecked === 0) {
        return `${linter} found no C++ files to analyze.`;
    }

    const filesText = formatCount(
        filesChecked,
        'file',
        'files'
    );

    const findings = [];

    if (errors > 0) {
        findings.push(
            `**${formatCount(errors, 'error', 'errors')}**`
        );
    }

    if (warnings > 0) {
        findings.push(
            `**${formatCount(warnings, 'warning', 'warnings')}**`
        );
    }

    if (findings.length === 0) {
        return `${linter} checked ${filesText} and found no issues.`;
    }

    return `${linter} checked ${filesText} and found ` +
        `${findings.join(' and ')}.`;
}

export function formatTrackingStats(stats) {
    if (!stats) {
        return '';
    }

    if (stats.new === 0 &&
        stats.resolved === 0 &&
        stats.remaining === 0) {
        return '';
    }

    if (stats.new === 0 &&
        stats.remaining === 0 &&
        stats.resolved > 0) {
        return `🟢 **${stats.resolved} resolved**`;
    }

    return [
        `🆕 **${stats.new} new**`,
        `🟢 **${stats.resolved} resolved**`,
        `🟡 **${stats.remaining} remaining**`
    ].join(' · ');
}

function encodeFilePath(file) {
    return file.split('/')
        .map(part =>
            encodeURIComponent(part)
                .replaceAll('(', '%28')
                .replaceAll(')', '%29')
        )
        .join('/');
}

function formatDiagnostic(issue, commit, tracking) {
    const filename = path.posix.basename(issue.file);

    const location = escapeMarkdown(
        `${filename}:${issue.line}:${issue.column}`
    );

    const code = escapeMarkdown(issue.code);
    const message = escapeMarkdown(issue.message);

    const encoded = encodeFilePath(issue.file);

    const url =
        `${getRepositoryUrl()}/blob/${commit}/${encoded}#L${issue.line}`;

    let status = '';

    if (tracking?.enabled) {
        status = tracking.isNew(issue)
            ? ' · 🆕 New'
            : ' · Remaining';
    }

    return `- **${code}** · [${location}](${url})${status}  \n  ${message}`;
}

function createDiagnosticSection({
    diagnostics,
    severity,
    icon,
    commit,
    availableLength,
    tracking
}) {
    const issues = diagnostics.filter(
        issue => issue.severity === severity
    );

    if (issues.length === 0) {
        return '';
    }

    const label = formatCount(
        issues.length,
        severity,
        `${severity}s`
    );

    const body = [
        '<details>',
        `<summary>${icon} <strong>${label}</strong></summary>`,
        ''
    ];

    let length = body.join('\n').length;
    let displayed = 0;

    for (const issue of issues) {
        const entry = formatDiagnostic(
            issue,
            commit,
            tracking
        );

        if (length + entry.length + 256 > availableLength) {
            break;
        }

        body.push(entry, '');

        length += entry.length + 2;
        displayed++;
    }

    if (displayed < issues.length) {
        const remaining = issues.length - displayed;

        body.push(
            `*${remaining} additional ` +
            `${plural(remaining, 'diagnostic is', 'diagnostics are')} ` +
            'available in the workflow artifacts.*',
            ''
        );
    }

    body.push('</details>', '');

    return body.join('\n');
}

export function buildReport({
    version,
    commit,
    filesChecked,
    errors,
    warnings,
    diagnostics,
    incomplete,
    tracking = null,
    includeState = false
}) {
    const title = getReportTitle({
        incomplete,
        filesChecked,
        errors,
        warnings
    });

    const description = getReportDescription({
        version,
        incomplete,
        filesChecked,
        errors,
        warnings
    });

    const commitUrl =
        `${getRepositoryUrl()}/commit/${commit}`;

    const footer =
        `Commit [\`${commit.slice(0, 7)}\`](${commitUrl}) · ` +
        `[View workflow run](${getWorkflowUrl()})`;

    const body = [];

    if (includeState) {
        body.push(REPORT_MARKER, '');

        if (incomplete) {
            body.push(INCOMPLETE_MARKER, '');
        } else if (tracking?.stateMarker) {
            body.push(tracking.stateMarker, '');
        }
    }

    body.push(
        `## ${title}`,
        '',
        description,
        ''
    );

    if (!incomplete && tracking?.enabled) {
        const stats = formatTrackingStats(tracking.stats);

        if (stats) {
            body.push(stats, '');
        }
    }

    const availableLength =
        MAX_COMMENT_LENGTH -
        body.join('\n').length -
        footer.length -
        512;

    if (availableLength < 0) {
        throw new Error(
            'Tracking state exceeds the maximum report size.'
        );
    }

    const errorBudget = warnings > 0
        ? Math.floor(availableLength * 0.75)
        : availableLength;

    const errorSection = createDiagnosticSection({
        diagnostics,
        severity: 'error',
        icon: '🔴',
        commit,
        availableLength: errorBudget,
        tracking
    });

    if (errorSection) {
        body.push(errorSection);
    }

    const warningBudget =
        availableLength - errorSection.length;

    const warningSection = createDiagnosticSection({
        diagnostics,
        severity: 'warning',
        icon: '🟡',
        commit,
        availableLength: warningBudget,
        tracking
    });

    if (warningSection) {
        body.push(warningSection);
    }

    body.push(
        '---',
        '',
        footer
    );

    const markdown = body.join('\n');

    if (markdown.length > MAX_COMMENT_LENGTH) {
        throw new Error(
            'The generated report exceeds the maximum comment size.'
        );
    }

    return markdown;
}

function canPublishComment() {
    const pr = github.context.payload.pull_request;

    if (!pr) {
        return false;
    }

    const { owner, repo } = github.context.repo;

    if (pr.head.repo?.full_name !== `${owner}/${repo}`) {
        return false;
    }

    if (pr.user?.login === 'dependabot[bot]') {
        return false;
    }

    return true;
}

async function isCurrentCommit(client, commit) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const { data } = await client.rest.pulls.get({
        owner,
        repo,
        pull_number: pr.number
    });

    return data.state === 'open' &&
        data.head.sha === commit;
}

async function publishComment({
    client,
    markdown
}) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const { data: comment } =
        await client.rest.issues.createComment({
            owner,
            repo,
            issue_number: pr.number,
            body: markdown
        });

    core.info(
        `Published BrazierLint report: ${comment.html_url}`
    );

    return comment;
}

async function publishSummary(markdown) {
    await core.summary
        .addRaw(markdown)
        .write();

    core.info(
        'GitHub Actions summary published successfully.'
    );
}

function setReportOutputs({
    version,
    commit,
    filesChecked,
    errors,
    warnings
}) {
    core.setOutput('version', version);
    core.setOutput('commit-sha', commit);
    core.setOutput('files-checked', filesChecked);
    core.setOutput('errors', errors);
    core.setOutput('warnings', warnings);
}

function checkAnalysisResult({
    result,
    analysisResult,
    failOnWarnings,
    matrix
}) {
    if (matrix.include.length === 0) {
        return analysisResult === 'skipped' ||
            analysisResult === 'success';
    }

    if (analysisResult === 'success') {
        return true;
    }

    const expectedFailure =
        result.errors > 0 ||
        (failOnWarnings && result.warnings > 0);

    return analysisResult === 'failure' && expectedFailure;
}

async function prepareTracking({
    client,
    token,
    report
}) {
    if (!client || report.incomplete) {
        return null;
    }

    try {
        return await createTracking({
            client,
            token,
            diagnostics: report.diagnostics,
            commit: report.commit,
            incomplete: report.incomplete
        });
    } catch (error) {
        core.warning(
            `Unable to initialize review tracking: ${error.message}`
        );

        return {
            enabled: false,
            outdated: false,
            stats: null,
            stateMarker: INCOMPLETE_MARKER
        };
    }
}

async function publishPullRequestReport({
    client,
    report,
    tracking
}) {
    if (tracking?.outdated ||
        !await isCurrentCommit(client, report.commit)) {
        core.info(
            'Skipping publication for an outdated pull request commit.'
        );

        return;
    }

    let synchronizationFailed = false;

    if (!report.incomplete && tracking?.enabled) {
        const synchronization = await tracking.synchronize();

        if (synchronization.outdated) {
            core.info(
                'The pull request changed during synchronization.'
            );

            return;
        }

        if (synchronization.failed > 0) {
            synchronizationFailed = true;

            core.warning(
                'Some review threads could not be synchronized. ' +
                'The previous tracking state will be preserved.'
            );
        }
    }

    if (!await isCurrentCommit(client, report.commit)) {
        core.info(
            'The pull request changed before report publication.'
        );

        return;
    }

    const commentTracking = synchronizationFailed
        ? {
            ...tracking,
            stateMarker: INCOMPLETE_MARKER
        }
        : tracking;

    const markdown = buildReport({
        ...report,
        tracking: commentTracking,
        includeState: true
    });

    await publishComment({
        client,
        markdown
    });

    if (report.incomplete ||
        synchronizationFailed ||
        !tracking?.enabled) {
        return;
    }

    if (tracking.reviewDiagnostics.length === 0) {
        core.info(
            'No new inline review comments are required.'
        );

        return;
    }

    await publishReview({
        client,
        diagnostics: tracking.reviewDiagnostics,
        version: report.version,
        commit: report.commit,
        escapeMarkdown,
        createReviewMarker: tracking.createReviewMarker
    });
}

export async function publishReport() {
    const token = core.getInput('token', {
        required: true
    });

    const requestedVersion = core.getInput('version');
    const matrixInput = core.getInput('matrix');

    const detectionResult = core.getInput('detection-result');
    const analysisResult = core.getInput('analysis-result');

    const failOnWarnings =
        core.getBooleanInput('fail-on-warnings');

    const commit = getCommitSha();

    const version = /^v\d+\.\d+\.\d+$/.test(requestedVersion)
        ? requestedVersion
        : 'unknown';

    let result = {
        files: [],
        filesChecked: 0,
        errors: 0,
        warnings: 0,
        diagnostics: [],
        incomplete: false
    };

    core.startGroup('Collect BrazierLint reports');

    try {
        if (detectionResult !== 'success') {
            throw new Error(
                'Source file detection did not complete successfully.'
            );
        }

        if (version === 'unknown') {
            throw new Error(
                'The resolved BrazierLint version is missing.'
            );
        }

        const matrix = parseMatrix(matrixInput);

        result = await collectReports({
            matrix,
            commit,
            version
        });

        if (!checkAnalysisResult({
            result,
            analysisResult,
            failOnWarnings,
            matrix
        })) {
            result.incomplete = true;
        }

        core.info(`Files checked: ${result.filesChecked}`);
        core.info(`Errors: ${result.errors}`);
        core.info(`Warnings: ${result.warnings}`);
    } catch (error) {
        result.incomplete = true;

        core.warning(
            `Unable to collect analysis reports: ${error.message}`
        );
    } finally {
        core.endGroup();
    }

    const report = {
        version,
        commit,
        ...result
    };

    setReportOutputs(report);

    const client = canPublishComment()
        ? github.getOctokit(token)
        : null;

    const tracking = await prepareTracking({
        client,
        token,
        report
    });

    if (!tracking?.enabled) {
        core.setOutput('new-issues', 0);
        core.setOutput('resolved-issues', 0);
        core.setOutput('remaining-issues', 0);
    }

    const summary = buildReport({
        ...report,
        tracking,
        includeState: false
    });

    await publishSummary(summary);

    if (client) {
        await publishPullRequestReport({
            client,
            report,
            tracking
        });
    } else {
        core.info(
            'Pull request comments are unavailable for this workflow run.'
        );
    }

    if (result.incomplete) {
        core.setFailed(
            'BrazierLint analysis was incomplete.'
        );
    } else if (result.errors > 0) {
        core.setFailed(
            `BrazierLint detected ${result.errors} errors.`
        );
    } else if (failOnWarnings && result.warnings > 0) {
        core.setFailed(
            `BrazierLint detected ${result.warnings} warnings.`
        );
    } else {
        core.info('BrazierLint checks passed.');
    }

    return {
        ...report,
        tracking: tracking?.stats ?? null
    };
}