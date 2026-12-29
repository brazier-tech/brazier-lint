import * as core from '@actions/core';
import * as github from '@actions/github';
import artifact from '@actions/artifact';

import path from 'node:path';

import {
    createHash,
    randomUUID
} from 'node:crypto';

import {
    gzipSync,
    gunzipSync
} from 'node:zlib';

import {
    mkdtemp,
    readFile,
    writeFile,
    rm
} from 'node:fs/promises';

const REPORT_MARKER = '<!-- brazier-lint-report -->';
const REVIEW_MARKER = '<!-- brazier-lint-review -->';
const INCOMPLETE_MARKER = '<!-- brazier-lint-incomplete -->';

const STATE_PATTERN =
    /<!-- brazier-lint-state:([A-Za-z0-9+/=]+) -->/;

const ISSUES_PATTERN =
    /<!-- brazier-lint-issues:([A-Za-z0-9+/=]+) -->/;

const BOT_LOGIN = 'github-actions[bot]';

const STATE_SCHEMA = 1;
const STATE_RETENTION_DAYS = 30;

const MAX_INLINE_STATE_LENGTH = 16000;
const MAX_DECOMPRESSED_SIZE = 16 * 1024 * 1024;

const ID_PATTERN =
    /^[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}$/;

const FINGERPRINT_PATTERN = /^[a-f0-9]{32}$/;

function encode(value) {
    return gzipSync(
        JSON.stringify(value)
    ).toString('base64');
}

function decode(value) {
    const data = gunzipSync(
        Buffer.from(value, 'base64'),
        {
            maxOutputLength: MAX_DECOMPRESSED_SIZE
        }
    );

    return JSON.parse(data.toString('utf8'));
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

function getStateArtifactName() {
    const attempt = process.env.GITHUB_RUN_ATTEMPT || '1';

    return `brazier-lint-state-${attempt}`;
}

export function fingerprint(issue) {
    const data = [
        issue.file,
        issue.code,
        issue.message,
        issue.severity
    ];

    return createHash('sha256')
        .update(JSON.stringify(data))
        .digest('hex')
        .slice(0, 32);
}

export function validateState(state) {
    if (!state ||
        state.schema !== STATE_SCHEMA ||
        typeof state.commit !== 'string' ||
        !Array.isArray(state.issues)) {
        return false;
    }

    if (!/^(?:[a-f0-9]{40}|[a-f0-9]{64})$/.test(state.commit)) {
        return false;
    }

    const ids = new Set();

    for (const entry of state.issues) {
        if (!Array.isArray(entry) || entry.length !== 4) {
            return false;
        }

        const [key, id, line, column] = entry;

        if (typeof key !== 'string' ||
            !FINGERPRINT_PATTERN.test(key) ||
            typeof id !== 'string' ||
            !ID_PATTERN.test(id) ||
            !Number.isSafeInteger(line) ||
            !Number.isSafeInteger(column) ||
            line < 1 ||
            column < 1 ||
            ids.has(id)) {
            return false;
        }

        ids.add(id);
    }

    return true;
}

async function saveArtifactState(state) {
    const directory = await mkdtemp(
        path.join(getRunnerTemp(), 'brazier-lint-state-')
    );

    const artifactName = getStateArtifactName();

    try {
        const file = path.join(
            directory,
            'state.json'
        );

        await writeFile(
            file,
            JSON.stringify(state),
            'utf8'
        );

        const result = await artifact.uploadArtifact(
            artifactName,
            [file],
            directory,
            {
                retentionDays: STATE_RETENTION_DAYS
            }
        );

        if (!result.id) {
            throw new Error(
                'Unable to upload the tracking state artifact.'
            );
        }

        core.info(
            `Tracking state saved to ${artifactName}.`
        );

        return {
            schema: STATE_SCHEMA,
            artifact: true,
            runId: github.context.runId,
            artifactId: result.id,
            commit: state.commit
        };
    } finally {
        await rm(directory, {
            recursive: true,
            force: true
        });
    }
}

async function loadArtifactState(reference, token) {
    const { owner, repo } = github.context.repo;

    if (!Number.isSafeInteger(reference.runId) ||
        !Number.isSafeInteger(reference.artifactId) ||
        reference.runId < 1 ||
        reference.artifactId < 1) {
        throw new Error(
            'Invalid tracking artifact reference.'
        );
    }

    const directory = await mkdtemp(
        path.join(getRunnerTemp(), 'brazier-lint-state-')
    );

    try {
        await artifact.downloadArtifact(
            reference.artifactId,
            {
                path: directory,
                findBy: {
                    token,
                    workflowRunId: reference.runId,
                    repositoryOwner: owner,
                    repositoryName: repo
                }
            }
        );

        const file = path.join(
            directory,
            'state.json'
        );

        const data = await readFile(file);

        if (data.length > MAX_DECOMPRESSED_SIZE) {
            throw new Error(
                'The tracking state artifact is too large.'
            );
        }

        const state = JSON.parse(data.toString('utf8'));

        if (state.commit !== reference.commit) {
            throw new Error(
                'Tracking artifact commit mismatch.'
            );
        }

        return state;
    } finally {
        await rm(directory, {
            recursive: true,
            force: true
        });
    }
}

async function createStateMarker(state) {
    let encoded = encode(state);

    if (encoded.length > MAX_INLINE_STATE_LENGTH) {
        const reference = await saveArtifactState(state);

        encoded = encode(reference);
    }

    return `<!-- brazier-lint-state:${encoded} -->`;
}

async function loadPreviousState(client, token) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const comments = await client.paginate(
        client.rest.issues.listComments,
        {
            owner,
            repo,
            issue_number: pr.number,
            per_page: 100
        }
    );

    const reports = comments
        .filter(comment =>
            comment.user?.login === BOT_LOGIN &&
            comment.body?.startsWith(REPORT_MARKER) &&
            !comment.body.includes(INCOMPLETE_MARKER)
        )
        .sort((a, b) => b.id - a.id);

    for (const report of reports) {
        const match = report.body.match(STATE_PATTERN);

        if (!match) {
            continue;
        }

        try {
            let state = decode(match[1]);

            if (state.artifact === true) {
                state = await loadArtifactState(
                    state,
                    token
                );
            }

            if (!validateState(state)) {
                throw new Error(
                    'Invalid tracking state.'
                );
            }

            core.info(
                `Loaded ${state.issues.length} previous diagnostics.`
            );

            return state;
        } catch (error) {
            core.warning(
                `Unable to restore tracking state: ${error.message}`
            );

            return null;
        }
    }

    core.info('No previous tracking state was found.');

    return {
        schema: STATE_SCHEMA,
        commit: '',
        issues: []
    };
}

async function loadReviewThreads(client) {
    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    const threads = [];

    let cursor = null;

    do {
        const result = await client.graphql(`
            query(
                $owner: String!
                $repo: String!
                $number: Int!
                $cursor: String
            ) {
                repository(owner: $owner, name: $repo) {
                    pullRequest(number: $number) {
                        reviewThreads(first: 100, after: $cursor) {
                            pageInfo {
                                hasNextPage
                                endCursor
                            }

                            nodes {
                                id
                                path
                                line
                                originalLine
                                isResolved
                                isOutdated
                                viewerCanResolve
                                viewerCanUnresolve

                                comments(first: 1) {
                                    nodes {
                                        id
                                        body

                                        author {
                                            login
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        `, {
            owner,
            repo,
            number: pr.number,
            cursor
        });

        const connection =
            result.repository.pullRequest.reviewThreads;

        for (const thread of connection.nodes) {
            const comment = thread.comments.nodes[0];

            if (!comment) {
                continue;
            }

            if (comment.author?.login !== 'github-actions' &&
                comment.author?.login !== BOT_LOGIN) {
                continue;
            }

            if (!comment.body.startsWith(REVIEW_MARKER)) {
                continue;
            }

            const match = comment.body.match(ISSUES_PATTERN);

            if (!match) {
                continue;
            }

            try {
                const ids = decode(match[1]);

                if (!Array.isArray(ids) ||
                    ids.length === 0 ||
                    !ids.every(id =>
                        typeof id === 'string' &&
                        ID_PATTERN.test(id)
                    )) {
                    continue;
                }

                threads.push({
                    id: thread.id,
                    file: thread.path,
                    line: thread.line,
                    originalLine: thread.originalLine,
                    isResolved: thread.isResolved,
                    isOutdated: thread.isOutdated,
                    viewerCanResolve: thread.viewerCanResolve,
                    viewerCanUnresolve: thread.viewerCanUnresolve,
                    issueIds: ids
                });
            } catch {
                core.warning(
                    'Unable to decode a review thread marker.'
                );
            }
        }

        cursor = connection.pageInfo.hasNextPage
            ? connection.pageInfo.endCursor
            : null;

    } while (cursor);

    core.info(
        `Loaded ${threads.length} BrazierLint review threads.`
    );

    return threads;
}

export function matchIssues(current, previous, positions) {
    const buckets = new Map();

    for (const [key, id, line, column] of previous) {
        if (!buckets.has(key)) {
            buckets.set(key, []);
        }

        buckets.get(key).push({
            id,
            line: positions.get(id) ?? line,
            column
        });
    }

    for (const exact of [true, false]) {
        for (const item of current) {
            if (item.id) {
                continue;
            }

            const candidates = buckets.get(item.key);

            if (!candidates?.length) {
                continue;
            }

            const distance = candidate =>
                Math.abs(candidate.line - item.issue.line) * 100000 +
                Math.abs(candidate.column - item.issue.column);

            let best = 0;

            for (let i = 1; i < candidates.length; i++) {
                if (distance(candidates[i]) <
                    distance(candidates[best])) {
                    best = i;
                }
            }

            if (exact &&
                candidates[best].line !== item.issue.line) {
                continue;
            }

            item.id = candidates.splice(best, 1)[0].id;
        }
    }

    let remaining = 0;

    for (const item of current) {
        item.isNew = !item.id;

        if (item.isNew) {
            item.id = randomUUID();
        } else {
            remaining++;
        }
    }

    return {
        new: current.length - remaining,
        resolved: previous.length - remaining,
        remaining
    };
}

export function decideThreadAction({
    thread,
    active,
    autoResolve,
    reopenErrors
}) {
    if (active.length === 0) {
        if (thread.isResolved || !autoResolve) {
            return 'skip';
        }

        return 'resolve';
    }

    if (!thread.isResolved) {
        return 'keep';
    }

    if (!reopenErrors) {
        return 'keep';
    }

    const hasErrors = active.some(
        item => item.issue.severity === 'error'
    );

    return hasErrors ? 'unresolve' : 'keep';
}

async function resolveThread(client, threadId) {
    const result = await client.graphql(`
        mutation($threadId: ID!) {
            resolveReviewThread(
                input: {
                    threadId: $threadId
                }
            ) {
                thread {
                    id
                    isResolved
                }
            }
        }
    `, {
        threadId
    });

    if (!result.resolveReviewThread?.thread?.isResolved) {
        throw new Error(
            'GitHub did not resolve the review thread.'
        );
    }
}

async function unresolveThread(client, threadId) {
    const result = await client.graphql(`
        mutation($threadId: ID!) {
            unresolveReviewThread(
                input: {
                    threadId: $threadId
                }
            ) {
                thread {
                    id
                    isResolved
                }
            }
        }
    `, {
        threadId
    });

    if (result.unresolveReviewThread?.thread?.isResolved !== false) {
        throw new Error(
            'GitHub did not reopen the review thread.'
        );
    }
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

async function synchronizeThreads({
    client,
    actions,
    commit
}) {
    let resolved = 0;
    let reopened = 0;
    let failed = 0;

    for (const action of actions) {
        if (!await isCurrentCommit(client, commit)) {
            core.info(
                'The pull request changed during synchronization.'
            );

            return {
                resolved,
                reopened,
                failed,
                outdated: true
            };
        }

        try {
            if (action.type === 'resolve') {
                await resolveThread(
                    client,
                    action.thread.id
                );

                resolved++;
            } else if (action.type === 'unresolve') {
                await unresolveThread(
                    client,
                    action.thread.id
                );

                reopened++;
            }
        } catch (error) {
            failed++;

            core.warning(
                `Unable to synchronize review thread: ${error.message}`
            );
        }
    }

    core.info(`Resolved review threads: ${resolved}.`);
    core.info(`Reopened review threads: ${reopened}.`);
    core.info(`Failed review updates: ${failed}.`);

    return {
        resolved,
        reopened,
        failed,
        outdated: false
    };
}

function disabledTracking() {
    return {
        enabled: false,
        outdated: false,
        stats: null,
        stateMarker: '',
        reviewDiagnostics: [],
        isNew: () => false,
        createReviewMarker: () => '',
        synchronize: async () => ({
            resolved: 0,
            reopened: 0,
            failed: 0,
            outdated: false
        })
    };
}

export async function createTracking({
    client,
    token,
    diagnostics,
    commit,
    incomplete = false
}) {
    const disabled = disabledTracking();

    const { owner, repo } = github.context.repo;
    const pr = github.context.payload.pull_request;

    if (!pr ||
        pr.head.repo?.full_name !== `${owner}/${repo}` ||
        pr.user?.login === 'dependabot[bot]') {
        return disabled;
    }

    if (incomplete) {
        return {
            ...disabled,
            stateMarker: INCOMPLETE_MARKER
        };
    }

    if (!await isCurrentCommit(client, commit)) {
        core.info(
            'Skipping tracking for an outdated commit.'
        );

        return {
            ...disabled,
            outdated: true
        };
    }

    const autoResolve =
        core.getBooleanInput('auto-resolve');

    const reopenErrors =
        core.getBooleanInput('reopen-errors');

    const reviewEnabled =
        core.getBooleanInput('review');

    core.startGroup('Track BrazierLint diagnostics');

    try {
        const previous = await loadPreviousState(
            client,
            token
        );

        if (!previous) {
            core.warning(
                'Tracking is disabled because previous state is unavailable.'
            );

            return {
                ...disabled,
                stateMarker: INCOMPLETE_MARKER
            };
        }

        const threads = reviewEnabled
            ? await loadReviewThreads(client)
            : [];

        const positions = new Map();

        for (const thread of threads) {
            if (thread.isOutdated || !thread.line) {
                continue;
            }

            for (const id of thread.issueIds) {
                positions.set(id, thread.line);
            }
        }

        const current = diagnostics.map(issue => ({
            key: fingerprint(issue),
            issue,
            id: null,
            isNew: false
        }));

        const stats = matchIssues(
            current,
            previous.issues,
            positions
        );

        const byId = new Map();
        const byIssue = new Map();

        for (const item of current) {
            byId.set(item.id, item);
            byIssue.set(item.issue, item);
        }

        const previousIds = new Set(
            previous.issues.map(entry => entry[1])
        );

        const covered = new Set();
        const actions = [];

        for (const thread of threads) {
            const knownIds = thread.issueIds.filter(
                id => previousIds.has(id)
            );

            if (knownIds.length === 0) {
                continue;
            }

            const active = knownIds
                .map(id => byId.get(id))
                .filter(Boolean);

            const action = decideThreadAction({
                thread,
                active,
                autoResolve,
                reopenErrors
            });

            if (action === 'resolve') {
                if (thread.viewerCanResolve) {
                    actions.push({
                        type: 'resolve',
                        thread
                    });
                } else {
                    core.warning(
                        'Missing permission to resolve a review thread.'
                    );
                }

                continue;
            }

            if (action === 'skip') {
                continue;
            }

            if (action === 'unresolve') {
                if (thread.viewerCanUnresolve) {
                    actions.push({
                        type: 'unresolve',
                        thread
                    });
                } else {
                    core.warning(
                        'Missing permission to reopen a review thread.'
                    );
                }
            }

            for (const item of active) {
                covered.add(item.id);
            }
        }

        const reviewDiagnostics = current
            .filter(item => !covered.has(item.id))
            .map(item => item.issue);

        const state = {
            schema: STATE_SCHEMA,
            commit,
            issues: current.map(item => [
                item.key,
                item.id,
                item.issue.line,
                item.issue.column
            ])
        };

        const stateMarker = await createStateMarker(state);

        function isNew(issue) {
            return byIssue.get(issue)?.isNew ?? false;
        }

        function createReviewMarker(issues) {
            const ids = issues
                .map(issue => byIssue.get(issue)?.id)
                .filter(Boolean);

            if (ids.length === 0) {
                return '';
            }

            return `<!-- brazier-lint-issues:${encode(ids)} -->`;
        }

        async function synchronize() {
            return synchronizeThreads({
                client,
                actions,
                commit
            });
        }

        core.info(`New diagnostics: ${stats.new}.`);
        core.info(`Resolved diagnostics: ${stats.resolved}.`);
        core.info(`Remaining diagnostics: ${stats.remaining}.`);

        core.info(
            `Diagnostics requiring review: ${reviewDiagnostics.length}.`
        );

        core.setOutput('new-issues', stats.new);
        core.setOutput('resolved-issues', stats.resolved);
        core.setOutput('remaining-issues', stats.remaining);

        return {
            enabled: true,
            outdated: false,
            stats,
            stateMarker,
            reviewDiagnostics,
            isNew,
            createReviewMarker,
            synchronize
        };
    } finally {
        core.endGroup();
    }
}