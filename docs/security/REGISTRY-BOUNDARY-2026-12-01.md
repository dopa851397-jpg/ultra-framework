# Registry/local SDK integrity boundaries

These are bounded filesystem/integrity repairs, **not** a claim of authenticated package distribution.

## Reproduced before repair

Six disposable local tests against the original registry produced **5 failures**:

1. Empty file manifest installed successfully with nothing verified.
2. Empty registry `verify` returned success.
3. An absolute manifest path caused verification to read a file outside the extraction root and then accept a package containing only sdk.json.
4. Reinstallation accepted modified installed files because a receipt existed.
5. `uninstall ../keep` deleted a sibling test directory outside the requested installation root.

The sixth (valid install/reuse) passed. All fixtures/sentinels were in temporary test directories; no user files or real secrets were used. Raw evidence: `testing/evidence/2026-12-01/registry-safety-before.log`.

## Repairs and validation

`tools/sdk/integrity.py` checks nonempty file maps, safe POSIX-relative paths, hash/size metadata, actual bytes, symlinks and undeclared files. CLI SDK verify and registry installation reuse it. Registry validates package IDs and content-addressed index paths before filesystem operations; uninstall cannot traverse to a sibling or operate through an SDK symlink.

Archive extraction accepts only regular files/directories under the selected package ID, rejects duplicate entries, links and special files, and limits declared extracted data to 8GiB / 50,000 entries. It is explicitly implemented without depending on newer tarfile extraction filters, so the code path is compatible with older supported Python syntax. Actual Python3.8 runtime was not available in this audit.

Existing installs are content-checked, and same-version/different-blob replacement requires explicit uninstall rather than an undocumented overwrite. Atomic current-symlink publication is retained. Nine registry regressions pass, including extra archive traversal/symlink/duplicate tests, alongside the fresh full real SDK install/run flow.

## Still open

- Hashes from an unsigned index do not authenticate a publisher. No TUF/signature/rollback/freshness policy; HTTP transport remains supported by the old public-download path. Use locally built artifacts/trusted HTTPS sources, not arbitrary registry URLs.
- No multi-user security boundary against concurrent writers who already control the installation directory, and no formal archive fuzz campaign.
- Reinstall verifies declared installed data, not a protected immutable trust anchor; a user who can rewrite both data and local metadata can forge those hashes.
- Size limits bound extraction, not download duration/disk exhaustion across all network behavior.
- The separate engine-SDK verifier retains a different implementation and was not hardened/tested by this patch. Unification must preserve its real engine license/ABI rules.
