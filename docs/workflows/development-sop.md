# Repository Development SOP

This SOP is the default working loop for `esp32-calendar`. It is written for
agentic development work, but it also applies to manual changes. The goal is to
make each task reproducible from current repository evidence, not from memory or
generic ESP-IDF/LVGL advice.

## Operating Principles

1. Start from the current artifact. Inspect the worktree, relevant source,
   generated files, logs, render output, and docs before drawing conclusions.
2. Keep scope narrow. Preserve unrelated local changes and stage only the files
   that belong to the requested work.
3. Prefer existing boundaries. Use ESP-Claw application, board, networking,
   scheduler, routing, Lua, and display ownership layers instead of rebuilding
   local equivalents.
4. Prefer existing LVGL widgets before custom UI. Check the vendored LVGL widget
   set first; only build custom UI when the built-in widget cannot satisfy the
   400x300 RLCD layout after styling.
5. Treat visual output as a product artifact. A passing build or PNG smoke check
   is not enough when the user-facing screen can change.
6. Finish the requested loop. If the request includes fix, verify, commit, PR,
   merge, or sync, complete that workflow unless blocked by credentials or an
   external service.

## Start Every Task

Run or inspect these before editing:

```bash
git status --short --branch
git log --date=short --pretty=format:'%h %ad %s' -n 12
```

Then read the smallest relevant set of files:

- `AGENTS.md`
- `README.md`
- `docs/workflows/development-sop.md`
- `docs/workflows/render-qa-loop.md` for UI, font, simulator, display, or build
  verification work
- the source, tests, generated files, scripts, logs, or render artifacts touched
  by the request

If `rg --files` hides generated or tracked artifacts, confirm with:

```bash
git ls-files
git status --ignored --short
git check-ignore -v <path>
```

## Classify The Request

Use this classification to choose the next action.

### Repository-State Question

Answer from current files and generated artifacts. Do not rely on general
knowledge when the repo can prove the answer.

Minimum evidence:

- file paths and lines that support the answer
- command output when the question is about branch, build, generated config, or
  current hardware selection

### Bug Or Behavior Fix

Find the failure domain before patching.

Loop:

1. Capture the symptom from logs, tests, render output, or source state.
2. Identify the owner module. For example, `components/calendar_home` owns the
   calendar home UI/model/board data, ESP-Claw owns routing/network/scheduler
   infrastructure, and the Waveshare board package owns RLCD/audio hardware.
3. Add or update a focused regression check when current tooling can observe the
   behavior without hardware-only external state. If no regression check can be
   run locally, record that limitation in the final report.
4. Implement the smallest fix that addresses the root cause, not only the visible
   symptom.
5. Run the verification matrix below.

### UI, Font, Simulator, Or Display Work

Use the render-first loop. The simulator and firmware share the calendar UI
source, so the canonical artifact is:

```bash
./scripts/render-check.sh build-sim/calendar-render.png
```

After the script passes, inspect `build-sim/calendar-render.png` manually for
typography, alignment, spacing, overflow, collision, completeness, and
composition. If the PNG has a designer-review issue, fix it and rerun the same
loop.

### Architecture Or Migration Work

Keep the ESP-Claw baseline explicit.

- The firmware project entry is the repository root.
- The hardware baseline is `boards/waveshare/waveshare_ESP32_S3_RLCD_4_2`.
- Calendar-specific code belongs in `components/calendar_home`.
- Keep only the local product-specific surface that the request requires.
- Do not reintroduce removed local voice/TTS/WebSocket assistant paths unless the
  user explicitly asks for that capability again.

For broad migration changes, pin the upstream ESP-Claw commit or version used as
the comparison point before editing.

### New Capability Work

Preserve module boundaries.

- Add capability logic as its own component or a small extension to the owning
  component.
- Keep `calendar_home` focused on model, board data, and rendering.
- Keep app entrypoints thin.
- Do not mix audio, network protocol, scheduler, or agent internals directly
  into LVGL UI code.

### Accepted Plan Or Direct Implementation Request

If the user says `按照这个方案执行`, `实现上面的方案`, `PLEASE IMPLEMENT THIS PLAN`,
`修复`, `创建 mr 并合并`, or equivalent, move into implementation and validation.
Do not restart a long design discussion unless the current repo state contradicts
the plan.

## Implementation Loop

Use this loop for code, build, script, or workflow changes.

1. Snapshot state:

   ```bash
   git status --short --branch
   ```

2. Gather evidence from the smallest relevant files, logs, or artifacts.
3. Decide the owner module and the intended file list.
4. Add or update a focused test or contract when the behavior can be checked.
5. Edit only the intended files.
6. Regenerate generated assets when inputs changed. For Chinese UI strings:

   ```bash
   python3 scripts/generate-zh-font.py
   python3 scripts/check-font-coverage.py
   ```

7. Run the matching verification matrix.
8. Inspect render output when required.
9. Review the final diff before reporting or publishing:

   ```bash
   git diff --stat
   git diff -- <intended paths>
   git status --short
   ```

## Verification Matrix

Choose the strongest row that matches the change.

| Change type | Required verification |
| --- | --- |
| Docs-only SOP or README update | `python3 -m unittest tests/test_architecture_contracts.py -q` when docs are covered by contracts; otherwise inspect links and headings manually |
| Python scripts or source-level contract tests | `python3 -m unittest discover -s tests` |
| C model or host-testable component logic | `cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests --output-on-failure` plus Python tests when contracts changed |
| UI, font, simulator, display, or visible model text | Python tests, font coverage when strings changed, `./scripts/render-check.sh build-sim/calendar-render.png`, and manual PNG review |
| Firmware, board, ESP-Claw integration, RTC/SHTC3, network, routing, or scheduler | `./scripts/dev-verify.sh --esp32` when the ESP-IDF environment is available, then rerun render check and manually inspect the PNG |

`./scripts/dev-verify.sh` runs Python tests, C tests, simulator render export,
and structural PNG checks. Per `AGENTS.md`, structural PNG success must still be
followed by manual visual review.

## Render QA Acceptance

The render is acceptable only when both gates pass:

1. `./scripts/render-check.sh build-sim/calendar-render.png` exits with status 0.
2. Manual review confirms the 400x300 monochrome UI is visually normal:
   readable hierarchy, aligned panels and calendar cells, consistent spacing, no
   clipped or overlapping text, no missing CJK glyph boxes, complete status and
   sensor information, and balanced composition around the time/date focus.

Final reports for any render-relevant work must include the command result and
the designer visual judgment.

## Publish And Merge Loop

Use this when the user asks for commit, PR/MR, merge, or integration.

1. Confirm the intended diff and ignore unrelated local changes.
2. Create or use a focused `codex/<topic>` branch unless the user requests a
   different branch.
3. Stage only intended files:

   ```bash
   git add <intended paths>
   ```

4. Commit with a specific message. If signing blocks local commits in this
   environment, use the repo's established fallback:

   ```bash
   git commit --no-gpg-sign -m "<specific message>"
   ```

5. Push the branch and open a draft PR unless the user asks for a ready PR.
6. If the user requested merge, verify PR state, merge with the requested method.
   If the user did not specify a method and repository policy allows it, squash
   merge a focused Codex branch. Then switch back to `main` and sync:

   ```bash
   git switch main
   git pull --ff-only origin main
   ```

7. Confirm `HEAD` and `origin/main` are at the expected final commit.

If push, pull, or merge emits auth-agent noise, verify with `gh auth status`,
remote refs, and PR metadata before treating the operation as failed.

## Final Report Checklist

Every final report should state:

- what changed
- which evidence drove the change
- which verification commands ran and their results
- render-check result and visual judgment when the render loop applies
- any verification that could not be run and why
- current branch/worktree caveats, especially unrelated local changes

Avoid saying the task is complete until the evidence above proves the requested
scope is complete.

## Prompt Template For Future Agents

Use this when handing work to another agent:

```text
Work in /Users/nspzoow/Documents/personal/esp32-calendar.
Follow AGENTS.md and docs/workflows/development-sop.md.
Start from current repo evidence: git status, relevant source, tests, generated
config, logs, and render artifacts. Preserve unrelated local changes.
Prefer ESP-Claw and LVGL built-in boundaries over new local infrastructure.
After edits, run the verification matrix that matches the change. For any code,
build, UI, font, simulator, display, or visible-model change, run
./scripts/render-check.sh build-sim/calendar-render.png and manually inspect the
PNG before reporting completion.
Final response must include command results, visual judgment when applicable,
and any remaining caveats.
```
