# Contributing

This is an experimental emulator. Start with the [current overview](README.md),
[development status](docs/development-plan.md) and [testing](docs/testing.md).

For a reproducible bug report, include emulator version/commit, OS and CPU,
standalone or host/plug-in format, audio rate/block size, MIDI route, steps and
the displayed diagnostic. Say whether a warm or cold boot changes the result.
Do not upload ROMs, credentials, private projects or personal disk backups.
Use synthetic inputs when possible; describe external ROMs by revision/hash.

Keep each pull request focused. Explain the behavior changed and the validation
performed. Add a regression test for a confirmed bug when it can be exercised
without proprietary data; keep owned-ROM checks explicitly optional. Preserve
firmware behavior and record evidence before changing hardware models. Changes
to CPU cores or imported renderer code need an entry in their upstream notices.

Run the public CTest suite and all Python tests. Platform-specific changes need
checks on the affected platform; state unavailable checks rather than claiming
them. Use the shared GitHub workflow for both release targets. Read
[packaging](docs/packaging.md) before changing dependencies or release contents.
Maintain documentation links, existing attribution and license notices.

Contributions must be compatible with the project's AGPL-3.0 license and the
retained upstream licenses. Never add ROMs or proprietary SDKs to the repository.
Use [security reporting](SECURITY.md) for sensitive findings.
