---
name: unreal-fab-assets
description: >-
  Browse official Fab listings freely; prepare approved public-free or owned/no-new-payment acquisition through Unreal Engine's official Fab
  integration, then verify the imported Content Browser assets. Use when the
  user asks to find, download, add, or import Fab or Unreal Marketplace assets.
  Not for arbitrary file imports - use unreal-assets instead.
license: MIT
allowed-tools: Read Bash
metadata:
  dcc-mcp:
    dcc: unreal
    version: "0.2.2"
    layer: domain
    stage: interchange
    depends: ["ui-control", "unreal-assets"]
    search-hint: "unreal fab marketplace free asset download add to project license content browser"
    tags: [unreal, fab, marketplace, assets, pipeline]
    tools: tools.yaml
---

Compatibility (upstream requirement): Unreal Engine 5.3+, Python 3.9+.


# Unreal Fab Assets

## Tool-name resolution

Treat names such as `unreal_fab_assets__inspect_fab_session` and dependency-prefixed names below as metadata aliases, not guaranteed wire names. On the verified direct Unreal adapter, `tools/list` exposes `inspect_fab_session`, `request_fab_login`, `open_fab_listing`, and `prepare_free_asset_acquisition` without prefixes. Discover current names before calling. On the stable gateway, use `search`, `describe`, `load_skill`, and `call`; pass the exact discovered `tool_slug` and instance UUID. Never guess an alias or bypass approval when discovery fails.

Use the official Fab window in Unreal Engine for acquisition. UE-format Fab
content must be added to a project through the Fab integration or Epic Games
Launcher; do not scrape listing downloads or reproduce Fab's authenticated
client.

## Browse-only access

`open_fab_listing` requires only `listing_id` (hyphenated UUID). Optional
`source_url` must exactly match the same listing at `https://fab.com/listings/UUID`,
`https://www.fab.com/listings/UUID`, or the native embedded
`https://fab.com/plugins/ue5/listings/UUID` URL. Other hosts, credentials, ports,
queries, fragments and mismatched IDs are rejected before native calls.
The native embedded URL format is preserved. Browsing needs no price/license
evidence or acquisition approval, even for paid or unknown-price listings.
The output is browse-only; no login request, acquisition, download or import is
performed. Stop at login, CAPTCHA or new terms and hand control to the owner.

## Mandatory acquisition gate: public-free or owned/no-new-payment

Read project policy `.libragent/policies/free-only-assets.md`. A Free filter is not proof.
The default `acquisition_mode: public_free` preserves the strict public-free path.
Before acquisition, call `prepare_free_asset_acquisition` with concrete `listing`,
`approval` and `intended_use`. The script rejects missing/unknown/paid/ambiguous
price, unverified license or use permission, incompatible versions, and approval
not bound to the exact listing/license/use/zero price. Supply official evidence:
`listing_id`, `source_url`, `title`, `publisher`, `verified_at`, `price_evidence`,
`price_verified: true`, `price_amount: "0"`, `price_status: free`, `currency`,
`license_evidence`, `license_verified: true`, `license_fee_amount: "0"`, `license_name`, `license_url`,
`intended_use`, `intended_use_permitted: true`, `supported_engine_versions`.
Approval must include exact listing_id/license_name/license_url/intended_use,
`price_amount: "0"`, `approved: true`, and `user_approval_evidence`.
Evidence flags are caller attestations, not independent web verification: inspect
current official listing/terms first. Never invent evidence or reuse blanket approval.
Zero price does not mean CC0, open source, or permission to redistribute source.
The guard prepares only; it never logs in, accepts terms, downloads or acquires.
Browsing is not authorization to acquire. Re-run the gate if listing or terms change.

## Explicit owned/no-new-payment mode (local 0.2.2)

For an already-owned asset use `acquisition_mode: owned_no_new_payment` and a
nonempty distinct `actions` list from `download`, `add_to_project`, `import`.
No purchase or Add to Library action is permitted in this mode. The exact ordered
list must be repeated in approval; `no_new_payment_evidence` keys must match it
exactly. This branch does not require public price fields, does not assert the
public price is zero, and does not require a new license purchase amount of zero:
it requires proof that the *chosen action on the existing entitlement* entails no new payment,
including any license/upgrade/subscription charge. If this is unknown, paid or
ambiguous, stop. Owned status alone is never sufficient.

Common listing fields: `listing_id` (canonical lowercase UUID), `source_url`
(exact `https://www.fab.com/listings/UUID` or `https://fab.com/listings/UUID`),
`title`, `publisher`, `verified_at`, `license_evidence`, `license_verified: true`,
`license_name`, `license_url` (official HTTPS terms), `intended_use`,
`intended_use_permitted: true`, `supported_engine_versions` (exact engine).
Additional owned listing fields:

```yaml
ownership_verified: true
ownership_source_url: <exact source_url above>
ownership_evidence: <reference to official owned library/entitlement evidence>
license_full_text_evidence: <reference to inspected full applicable official terms>
no_new_payment_verified: true
no_new_payment_amount: "0"
no_new_payment_currency: USD
no_new_payment_evidence:
  download: <official action-specific evidence of no charge>
  add_to_project: <official action-specific evidence of no charge>
```

For the example action list `[download, add_to_project]`, approval must contain:

```yaml
listing_id: <exact UUID>
source_url: <exact source_url>
license_name: <exact applicable license>
license_url: <exact terms URL>
intended_use: <exact intended_use argument and listing value>
acquisition_mode: owned_no_new_payment
actions: [download, add_to_project]
no_new_payment_amount: "0"
approved: true
user_approval_evidence: <reference to explicit scoped owner approval>
```

All evidence values above are placeholders, NOT live evidence or approval.
Only verified numeric finite zero is allowed for listing action amount (never
boolean, NaN, Infinity, nonzero or unknown). Missing full terms, use permission,
compatibility, action evidence or exact approval fails closed. Inspect official
sources yourself: nonempty evidence references and true flags are caller
attestations, not remote verification, proof of freshness, or legal advice.
Terms/entitlement/payment changes invalidate preparation; reverify first.

### Payment evidence basis (owned only)

`listing.no_new_payment_basis` is `zero_amount` by default, preserving all existing
zero-amount calls and their output. This path requires numeric finite zero
`no_new_payment_amount` and `no_new_payment_currency`, plus action-keyed evidence
strings as above; approval still requires `no_new_payment_amount: "0"`.
An explicit approval basis, if supplied, must equal the listing basis.

For an expressly nonmonetary official existing-entitlement action use
`listing.no_new_payment_basis: nonmonetary_entitlement` AND
`approval.no_new_payment_basis: nonmonetary_entitlement`. Approval must explicitly
cover these same ordered actions without new payment; do not rewrite historical
approval as a price/currency claim. Amount and currency are optional ONLY in this
basis. Omit them when the official action UI supplies neither. Do not invent USD,
zero-price UI evidence, public-free status, or a currency from recommendation cards.
Every action needs the following object, not merely an Owned label or action button:

```yaml
no_new_payment_basis: nonmonetary_entitlement
no_new_payment_verified: true
no_new_payment_evidence:
  download:
    official_evidence: <actual current official action-specific evidence reference>
    no_charge: true
    no_checkout: true
  add_to_project:
    official_evidence: <actual current official action-specific evidence reference>
    no_charge: true
    no_checkout: true
```

These are caller attestations of actual inspected official state: no new charge
(including license/upgrade/subscription), no checkout for the selected action.
Absence of a displayed price alone is NOT sufficient. Stop if that state cannot
be verified. All ownership, full-license/use, exact compatibility and task approval
checks remain mandatory. `no_new_payment_verified` must still be literal true.
Any supplied listing OR approval amount must be explicit finite numeric zero
(booleans, null, NaN, infinity, text and nonzero values reject). Any supplied
listing currency retains the existing allowlist USD/EUR/GBP/JPY/CNY/KRW/CAD/AUD;
this bounded change does not expand currency support (TRY is not accepted).

Success exposes `owned_no_new_payment_gate` with mode and actions, explicit basis
when supplied, and amount/currency ONLY when supplied in listing; the nonmonetary
path makes no numeric price or currency claim. It never exposes `free_only_gate`
or `price_amount`. Its search
filters omit `price: free`. Default public-free success remains unchanged.
Neither success executes any action. Browsing remains independent of both gates.

## Workflow

1. Inventory the live Unreal instance and load `ui-control` plus `unreal-assets`.
2. Call `inspect_fab_session`. It reports only a boolean authentication state;
   access and refresh tokens never leave the Unreal process. Call
   `open_fab_listing(listing_id=...)` for browsing without acquisition evidence.
   Stop at login, CAPTCHA or new terms boundaries; the owner handles them.
3. Turn the user's art direction into an explicit visual gate before search:
   required and rejected silhouette, material, palette, era, and animation
   traits. For public-free filter to **Free**; for owned mode inspect the official
   owned library without claiming public-free status. Require Unreal Engine format and a version compatible
   with the running engine. Reject a technically compatible listing when it
   fails the visual gate; do not use low-poly or stylized stand-ins for a
   realistic brief.
4. Before acquisition, report the listing title, publisher, source URL,
   license, supported engine version, and expected destination. Do not accept
   a new EULA, acquire a listing, or add it to the project without task-scoped
   user approval.
5. Browsing does not authorize acquisition. Before any **Add to My Library**,
   download, **Add to Project** or import action, call
   `prepare_free_asset_acquisition` with verified evidence and the owner's exact
   task-scoped approval. Its successful preparation is not an acquisition executor.
   Never enter credentials, solve a CAPTCHA, bypass region/account policy, accept
   new terms automatically or automate paid acquisition.
6. Take a fresh snapshot after every UI action. When the download finishes,
   verify the new package with `unreal_assets__list_assets` and
   `unreal_assets__get_asset_info`. For characters and creatures, also verify
   skeletal mesh, skeleton, idle/move/attack/hit/death animation coverage, and
   material instances before replacing a prototype asset.
7. Record a compact manifest containing the listing metadata, license, source
   URL, acquisition time, Content Browser paths, and verification result.
8. Always finish with `ui_control__stop_computer_use`, including failure and user
   interruption paths.

Fab content may be incorporated into a packaged project under its listing
license. Do not redistribute downloaded source assets as a standalone bundle.

## Scripts

- `prepare_free_asset_acquisition`
- `inspect_fab_session`
- `request_fab_login`
- `open_fab_listing`

## Local runtime requirements

This canonical copy preserves the upstream import. Skill discovery alone does not register tools.yaml or install the native plugin. Require a live DCC MCP endpoint, compatible embedded Python core wheel, and unreal.DccMcpAutomationLibrary. ui-control additionally requires the independent dcc-cua 0.4+ companion and exact authorized application binding. Missing runtime capability is a blocker, never a reason to use mock in production.

## Local adaptation provenance

Upstream dcc-mcp-unreal commit `cf25363997c902e7f66b742b00012ea3eb4517f0`; upstream skill version 0.2.0 and MIT retained. Local browse-policy update 2026-10-31: listing opening validates UUID/official URL only; acquisition preparation and its evidence/approval checks are unchanged. Filesystem/mock tests do not prove live runtime loading. Original imported tree is backed up with hashes before replacement. No acquisition executor is provided.

Local owned-policy update 2026-10-31 17:17 (owner approved): version 0.2.1 adds the separate explicit owned/no-new-payment branch. The strict default public-free path and browse-only implementation remain unchanged. Both installed source copies are synchronized; live runtime reload/verification is a separate owner-controlled step. Evidence and byte-exact backups: `.libragent/dcc-fab/owned-guard-20261031-1717`. No live evidence is created by fixtures.

Local owned refinement 2026-10-31 (authorized same small fix): version 0.2.2 adds explicit nonmonetary_entitlement evidence basis without relaxing ownership/license/compatibility/approval. Evidence and exact backups: `.libragent/dcc-fab/owned-guard-refinement-20261031`. No live reload or asset action performed.
