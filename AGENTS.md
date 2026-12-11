# BRVD Lean Development v1.0

Owner-approved development rules for this personal-use project.

- **Scope:** Implement only the requested work. Do not add features, refactor unrelated code, upgrade dependencies, or create extra infrastructure without authorization.
- **Coding:** Prefer the simplest maintainable solution and reuse existing components. Inspect only relevant files; avoid unnecessary abstractions and repeated work.
- **Testing:** Run targeted checks for changed behavior and directly affected components. Reuse accepted evidence for unchanged work. Documentation-only changes need documentation/diff checks, not full builds or regression suites. Broader tests are justified only by actual risk or impact.
- **Documentation:** Keep one concise record per meaningful stage, preferably in an existing document. No separate reports for minor tasks, duplicated specifications, or unnecessary release artifacts. Preserve historical acceptance records.
- **Evidence:** Distinguish observed results, previously reported results, assumptions, and unverified items. Never fabricate test results, hardware capabilities, commit identities, or acceptance. State limitations and blockers plainly.
- **Cost:** Minimize token use, tool calls, build cycles, repeated analysis, and prompt length. Use a single implementation session where practical; stop on material blockers rather than expanding scope.
- **Safety:** Preserve existing vehicle safety and hardware constraints. BRVD is supplementary to the original instrument cluster. No unauthorized physical communication, firmware flashing, or safety-sensitive changes. Lean testing must not omit checks necessary for safety.
- **Git:** Preserve accepted checkpoints and existing work. Do not merge, tag, publish, or start a new phase unless authorized. No destructive Git operations.

## Workflow

1. Inspect the requested scope and relevant baseline.
2. Implement only the necessary change.
3. Verify the affected behavior with minimal sufficient checks.
4. Report concisely and commit if authorized.

Use existing contracts as references rather than repeating them in prompts. Report: Status (PASS / PARTIAL / BLOCKED), Changes, Verification, Commit, Remaining issues. PASS applies only to the scope actually verified.
