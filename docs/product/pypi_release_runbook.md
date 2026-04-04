# PyPI Release Runbook

Snapshot date: 2026-04-04

This runbook is for releasing the Python library publicly through GitHub and PyPI in the most standard way available today.

## Recommended Standard Path

Use:

- source distributions and wheels built with `python -m build`
- validation with `twine check`
- GitHub Actions Trusted Publishing to PyPI

Relevant official references:

- [PyPA packaging tutorial](https://packaging.python.org/en/latest/tutorials/packaging-projects/)
- [Publishing with a Trusted Publisher](https://docs.pypi.org/trusted-publishers/using-a-publisher/)

## What Is Already Ready

- package metadata
- MIT license
- wheel smoke test
- public README and docs
- benchmark artifact
- CI for tests and wheel smoke

## What Needs To Exist On PyPI

Before first publish, create the `balarama` project on PyPI if needed and configure a Trusted Publisher for the GitHub repository:

- repository: `mayankagrawalbro/ai-eng-db`

The publish workflow in this repo assumes GitHub Actions Trusted Publishing.

## Local Pre-Release Checklist

Run:

```sh
make test
make demo-code-corpus
make wheel-smoke
make benchmark-codesearchnet-hybrid
make dist-check
```

## Release Artifact Build

The standard distribution build is:

```sh
python -m build
```

That should create:

- `dist/*.tar.gz`
- `dist/*.whl`

## Validation

Validate the built distributions with:

```sh
python -m twine check dist/*
```

## GitHub Release Flow

Recommended release flow:

1. commit the final release changes
2. push to GitHub
3. create a version tag such as `v0.1.0`
4. push the tag
5. let the GitHub Actions publish workflow build and upload to PyPI

## Suggested First Version

Because the library is polished but still early, a good first public version would be:

- `0.1.0`

If you want to signal more caution, use:

- `0.1.0a1`

For a confident but still early open-source launch, I recommend:

- `0.1.0`

## Post-Release Verification

After publish:

1. confirm the package page exists on PyPI
2. install from PyPI in a clean virtualenv
3. run a small import smoke test
4. run the example script from the installed package context if possible

## Release-Day Artifacts

Have these ready before pressing publish:

- final README
- quick start
- user guide
- benchmark summary
- sample script output or screenshot
- LinkedIn launch post
- short GitHub release note

## Manual Steps That Cannot Be Fully Automated Here

- creating or configuring the PyPI project if it does not exist yet
- enabling Trusted Publishing on the PyPI project
- pushing the final release tag to GitHub
- publishing the LinkedIn post
