# CLAUDE.md

This is the SC4MP DLL of the SimCity 4 Multiplayer Project: a C++ plugin loaded into SimCity 4 (32-bit, Windows) that adds the in-game chat panel, warnings, autosave, notices and the live sync of neighbour cities. It talks to the SC4MP launcher (sc4mp-client) over a local TCP connection with one JSON message per line (`src/Bridge.cpp`).

## This repository

- **The game must never crash because of SC4MP.** Every call into the game's code that could fault goes through `CrashGuard` / `GuardedCall`. Check every game interface and pointer for null before use. Don't keep game pointers across a city or region change, or across reloading a neighbour city.
- **Threads:** the bridge thread only posts work (under the lock) for the game thread, which does it in `OnTick`. Never touch the game or its windows from the bridge thread.
- Windows created from UI scripts must be removed before the view they're in (city or region) closes, and every `AddRef` needs its `Release`.
- Keep the launcher protocol backward compatible: an older launcher must still work, and unknown messages are ignored.
- UI scripts are in `ui/` and are packed into `sc4mp-dll-ui.dat` by `tools/make-ui-dat.py`; their images are drawn by `tools/make-ui-images.py`. Control IDs must match the source.
- `vendor/gzcom-dll` is a submodule (the game's SDK headers); some of its declarations are known to be off, and the source says where.
- It builds with MSVC on Windows only. To check a change from elsewhere, run the **Build** workflow on the branch (`gh workflow run build.yml --ref <branch>`) and make sure it passes. Use `(std::max)`/`(std::min)`, since Windows headers define max and min as macros.
- Keep each file's line endings as they are.

## Rules for every SC4MP repository

These come from the project's owner (kegsmr). Follow them in every change, comment and pull request.

- **Gather context before starting any work.** Read as much as the task needs before changing anything: the code involved and the code
  that calls it, this file, README.md, CONTRIBUTING.md and other documentation, the issue or PR and its discussion, related issues and PRs,
  the git history of the lines you're changing (git log, git blame), and the tests. Changes that span repositories (eg. the launcher,
  the server and the DLL) need the other repositories read too. If something still isn't clear, ask instead of guessing.
- **Never merge or close pull requests**, and don't close issues either. The owner does that.
- **Never change version numbers**, and don't suggest any: not in code, PR titles, branch names, release notes or anywhere else. The owner decides them.
- **Keep changes small and focused.** Change only what the task needs, and follow the code and file structure that's already there.
- **Style:** tabs for indentation. No inline ifs or ternaries (`a if b else c`, `x ? y : z`): write a plain if/else.
- **Comments and docstrings** are in plain, simple language with no jargon. They say *why* the code is there, not *what* it does, so anyone can review it. Split long comments into short lines.
- **Python is 3.8**, the last version that runs on Windows 7. Don't use newer syntax or modules. Don't add an external module without the owner's approval; one that's optional must fail gracefully when it isn't installed (see CONTRIBUTING.md in sc4mp-client).
- **Issues and pull requests:** work starts from an issue. Name the branch and the PR title `<issue number>-<short-slug>` (eg. `451-refresh-in-game`), put "Closes #<issue>" in the PR description, and assign the PR to kegsmr.
- **Bug fixes go to main.** A long-running feature branch gets main merged into it; don't open separate bug-fix PRs against a feature branch.
- **Show that it works:** say how the change was tested, with test output, and screenshots for anything visible.
- **Never put passwords, tokens or other secrets** in code, logs, comments or PRs.
- **Keep it simple.** Pick the simplest solution that works. Don't add options, settings, layers or helpers the task doesn't need.
- **Keep bug fixes minimal.** Fix the cause with the smallest change. Don't refactor or tidy unrelated code in the same change.
- **Check how the old code handled it first.** Read the git history and the existing code for the same problem before writing new code,
  and keep the old behaviour unless the task says to change it.
- **Share code, don't copy it.** If the code you need already exists, call it. If two places need the same code, put it in one place.
- **Follow the existing conventions** for naming, file layout, error handling, logging and UI. Look at similar code nearby and match it.
- **Keep logs and comments short.** One short line is better than a paragraph. Log only what helps someone find a problem.
- **Test visible changes on Windows** and show screenshots in the PR. If you can't run it on Windows, say so plainly.
