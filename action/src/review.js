import * as core from '@actions/core';
import * as github from '@actions/github';

const REVIEW_MARKER = '<!-- brazier-lint-review -->';

const BATCH_SIZE = 30;
const BATCH_DELAY_MS = 1500;
const MAX_COMMENT_LENGTH = 60000;

function delay(milliseconds) {
    return new Promise(resolve =>
        setTimeout(resolve, milliseconds)
    );
}

function canPublishReview() {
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

export function extractDiffLines(patch) {
    const lines = new Set();

    if (!patch) {
        return lines;
    }

    let currentLine = 0;
    let insideHunk = false;

    for (const line of patch.split('\n')) {
        const match = line.match(
            /^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@/
        );

        if (match) {
            currentLine = Number(match[1]);
            insideHunk = true;

            continue;
        }

        if (!insideHunk) {
            continue;
        }

        if (line.startsWith('-')) {
            continue;
        }

        if (line.startsWith('+') || line.startsWith(' ')) {
            lines.add(currentLine);
            currentLine++;
        }
    }

    return lines;
}

async function getChangedFiles(client) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const files = await client.paginate(
        client.rest.pulls.listFiles,
        {
            owner,
            repo,
            pull_number: pr.number,
            per_page: 100
        }
    );

    const changedFiles = new Map();

    for (const file of files) {
        if (file.status === 'removed') {
            continue;
        }

        if (!file.patch) {
            continue;
        }

        const lines = extractDiffLines(file.patch);

        if (lines.size === 0) {
            continue;
        }

        changedFiles.set(file.filename, lines);
    }

    core.info(
        `Files with available diff lines: ${changedFiles.size}.`
    );

    return changedFiles;
}

export function groupDiagnostics(diagnostics, changedFiles) {
    const groups = new Map();

    let outsideDiff = 0;

    for (const issue of diagnostics) {
        const lines = changedFiles.get(issue.file);

        if (!lines || !lines.has(issue.line)) {
            outsideDiff++;
            continue;
        }

        const key = JSON.stringify([
            issue.file,
            issue.line
        ]);

        if (!groups.has(key)) {
            groups.set(key, {
                file: issue.file,
                line: issue.line,
                issues: []
            });
        }

        groups.get(key).issues.push(issue);
    }

    return {
        groups: [...groups.values()],
        outsideDiff
    };
}

function sortDiagnostics(issues) {
    return [...issues].sort((a, b) => {
        if (a.severity !== b.severity) {
            return a.severity === 'error' ? -1 : 1;
        }

        return a.column - b.column ||
            a.code.localeCompare(b.code);
    });
}

function formatDiagnostic(issue, escapeMarkdown) {
    const severity = issue.severity === 'error'
        ? '🔴 **Error**'
        : '🟡 **Warning**';

    const code = escapeMarkdown(issue.code);
    const message = escapeMarkdown(issue.message);

    return [
        `${severity} · **${code}**`,
        '',
        message
    ].join('\n');
}

export function formatReviewComment({
    issues,
    version,
    escapeMarkdown,
    createReviewMarker
}) {
    const sorted = sortDiagnostics(issues);

    const body = [
        REVIEW_MARKER,
        ''
    ];

    if (typeof createReviewMarker === 'function') {
        const marker = createReviewMarker(sorted);

        if (marker) {
            body.push(marker, '');
        }
    }

    const footer =
        `<sub>BrazierLint ${escapeMarkdown(version)}</sub>`;

    let length = body.join('\n').length;
    let displayed = 0;

    for (const issue of sorted) {
        const diagnostic = formatDiagnostic(
            issue,
            escapeMarkdown
        );

        if (length + diagnostic.length + footer.length + 256 >
            MAX_COMMENT_LENGTH) {
            break;
        }

        if (displayed > 0) {
            body.push('---', '');
            length += 5;
        }

        body.push(diagnostic, '');

        length += diagnostic.length + 2;
        displayed++;
    }

    if (displayed < sorted.length) {
        const remaining = sorted.length - displayed;

        body.push(
            `*${remaining} additional diagnostics are available ` +
            'in the analysis report.*',
            ''
        );
    }

    body.push(
        '---',
        '',
        footer
    );

    return body.join('\n');
}

function createReviewComments({
    groups,
    version,
    escapeMarkdown,
    createReviewMarker
}) {
    const comments = [];

    for (const group of groups) {
        const body = formatReviewComment({
            issues: group.issues,
            version,
            escapeMarkdown,
            createReviewMarker
        });

        comments.push({
            path: group.file,
            line: group.line,
            side: 'RIGHT',
            body
        });
    }

    return comments;
}

async function submitReview({
    client,
    commit,
    comments
}) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const { data } = await client.rest.pulls.createReview({
        owner,
        repo,
        pull_number: pr.number,
        commit_id: commit,
        event: 'COMMENT',
        comments
    });

    return data;
}

async function publishBatches({
    client,
    commit,
    comments
}) {
    let published = 0;
    let skipped = 0;
    let outdated = false;

    for (let i = 0; i < comments.length; i += BATCH_SIZE) {
        const batch = comments.slice(
            i,
            i + BATCH_SIZE
        );

        if (!await isCurrentCommit(client, commit)) {
            core.info(
                'The pull request changed during review publication.'
            );

            outdated = true;
            skipped += comments.length - i;

            break;
        }

        try {
            const review = await submitReview({
                client,
                commit,
                comments: batch
            });

            published += batch.length;

            core.info(
                `Published ${published} of ${comments.length} ` +
                'inline review comments.'
            );

            core.info(`Review URL: ${review.html_url}`);
        } catch (error) {
            if (error.status !== 422) {
                throw error;
            }

            if (!await isCurrentCommit(client, commit)) {
                outdated = true;
                skipped += comments.length - i;

                break;
            }

            core.warning(
                'GitHub rejected a review batch. ' +
                'The affected diagnostics remain available in the summary.'
            );

            skipped += batch.length;
        }

        if (i + BATCH_SIZE < comments.length) {
            await delay(BATCH_DELAY_MS);
        }
    }

    return {
        published,
        skipped,
        outdated
    };
}

export async function publishReview({
    client,
    diagnostics,
    version,
    commit,
    escapeMarkdown,
    createReviewMarker
}) {
    const result = {
        published: 0,
        skipped: 0,
        outsideDiff: 0,
        outdated: false
    };

    if (!core.getBooleanInput('review')) {
        core.info('Inline review comments are disabled.');

        return result;
    }

    if (!canPublishReview()) {
        core.info(
            'Inline review comments are unavailable for this workflow run.'
        );

        return result;
    }

    if (diagnostics.length === 0) {
        core.info('No diagnostics require inline review.');

        return result;
    }

    core.startGroup('Publish inline review comments');

    try {
        if (!await isCurrentCommit(client, commit)) {
            core.info(
                'Skipping review for an outdated or closed pull request.'
            );

            return {
                ...result,
                outdated: true
            };
        }

        const changedFiles = await getChangedFiles(client);

        const {
            groups,
            outsideDiff
        } = groupDiagnostics(
            diagnostics,
            changedFiles
        );

        result.outsideDiff = outsideDiff;

        core.info(`Total diagnostics: ${diagnostics.length}.`);
        core.info(`Review locations: ${groups.length}.`);
        core.info(`Diagnostics outside the diff: ${outsideDiff}.`);

        if (groups.length === 0) {
            core.info(
                'No diagnostics can be attached to the pull request diff.'
            );

            return result;
        }

        const comments = createReviewComments({
            groups,
            version,
            escapeMarkdown,
            createReviewMarker
        });

        const publication = await publishBatches({
            client,
            commit,
            comments
        });

        result.published = publication.published;
        result.skipped = publication.skipped;
        result.outdated = publication.outdated;

        core.info(
            `Published inline comments: ${result.published}.`
        );

        if (result.skipped > 0) {
            core.warning(
                `Skipped inline comments: ${result.skipped}.`
            );
        }

        return result;
    } finally {
        core.endGroup();
    }
}