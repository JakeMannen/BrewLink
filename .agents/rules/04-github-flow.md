# Rule: GitHub Flow & Version Control

This rule defines the CLI tool preference, branching, commit message formatting, and pull request standards for the repository.

---

## 1. CLI Tool Preference (`gh` Primary, `git` Fallback)
*   **Use `gh` (GitHub CLI) as the primary CLI tool** for GitHub and remote repository interactions:
    *   Syncing `main` with upstream (`gh repo sync -b main`, when the working tree is clean).
    *   Pull Requests (`gh pr create`, `gh pr list`, `gh pr view`, `gh pr checks`, `gh pr merge`).
    *   CI workflow runs and logs (`gh run list`, `gh run view`, `gh run watch`).
    *   Issues, releases, and repository inspection (`gh issue`, `gh release`, `gh repo view`).
*   **Fall back to `git`** for local working-tree and commit-history operations not covered by `gh` (`git status`, `git add`, `git commit`, `git checkout`, `git diff`, `git log`, `git stash`, `git push`), or whenever `gh` is unavailable, unauthenticated, or refuses an operation (for example, `gh repo sync` refuses if uncommitted local changes exist — fall back to `git pull origin main`).

---

## 2. Core Git Safety Rules (MANDATORY FOR AGENTS)
*   **Never push to `main`**: Direct pushes to `main` are strictly forbidden. All code changes reach `main` exclusively via Pull Requests.
*   **Never force push or force sync**: Force pushing (`git push --force`, `-f`, or `--force-with-lease`) and hard-reset syncing (`gh repo sync --force`) are strictly prohibited under all circumstances. Remote history must never be rewritten.
*   **Always start a new feature session from pulled `origin/main`**: Unless explicitly stated otherwise by the user, every new feature, task, or session must start on a fresh branch created from a freshly pulled `origin/main`:
    1. Switch to `main`: `git checkout main`
    2. Pull latest `origin/main` (prefer `gh`, fall back to `git`):
       *   Primary (`gh`): `gh repo sync -b main` *(requires clean working tree)*
       *   Fallback (`git`): `git pull origin main`
    3. Create and switch to topic branch: `git checkout -b <branch-type>/<short-description>`

---

## 3. Branching Strategy
*   `main` is always stable, deployable, and compiles without warnings.
*   All work is developed on short-lived branches created directly from a freshly pulled `origin/main`:
    *   `feat/<feature-name>` (e.g., `feat/ble-multi-conn`, `feat/mqtt-relay`)
    *   `fix/<bug-name>` (e.g., `fix/heap-leak-discovery`, `fix/wifi-reconnect`)
    *   `chore/<task>` (e.g., `chore/devcontainer-tools`, `chore/ci-pipeline`)
    *   `refactor/<name>` (e.g., `refactor/queue-dispatcher`)
    *   `docs/<name>` (e.g., `docs/git-instructions`)

---

## 4. Conventional Commits
Use semantic, conventional commit messages:
*   `feat(ble): implement multi-device connection table`
*   `fix(relay): prevent queue overflow on WiFi drop`
*   `docs(agents): update devcontainer build guidelines`
*   `chore(deps): bump esp-idf platform in platformio.ini`

---

## 5. Pull Requests & CI
*   Use `gh` to manage the PR lifecycle:
    *   Create PRs with `gh pr create`.
    *   Verify automated CI checks with `gh pr checks` or `gh run list` / `gh run view`.
    *   Merge approved PRs via `gh pr merge --squash`.
*   PRs must pass automated CI:
    *   **Firmware Compilation**: (`.github/workflows/ci.yml`) compiling `esp32dev`.
    *   **Conventional Commits Validation**: (`.github/workflows/conventional-commits.yml`) verifying PR title and PR commit messages adhere to Conventional Commits standards.
*   Document embedded testing notes: specify the number of BLE peripherals verified, RSSI levels, and heap stability before and after test.
*   Squash and merge into `main` via Pull Request.
