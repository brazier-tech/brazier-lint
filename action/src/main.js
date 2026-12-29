import * as core from '@actions/core';

import {detectFiles, analyzeFiles} from './analyzer.js';

import { publishReport } from './report.js';

const MODES = Object.freeze({
    DETECT: 'detect',
    ANALYZE: 'analyze',
    REPORT: 'report'
});

async function main() {
    const mode = core.getInput('mode', {
        required: true
    }).trim().toLowerCase();

    if (!Object.values(MODES).includes(mode)) {
        throw new Error(
            `Unsupported execution mode: ${mode}. ` +
            'Expected detect, analyze or report.'
        );
    }

    core.info('BrazierLint GitHub Action');
    core.info(`Execution mode: ${mode}`);

    switch (mode) {
        case MODES.DETECT:
            await detectFiles();
            break;

        case MODES.ANALYZE:
            await analyzeFiles();
            break;

        case MODES.REPORT:
            await publishReport();
            break;
    }
}

main().catch(error => {
    core.setFailed(
        error instanceof Error ? error.message : String(error)
    );
});