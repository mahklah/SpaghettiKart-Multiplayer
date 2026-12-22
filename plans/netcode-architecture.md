# Historical: netcode architecture

> **Retired 2026-12-21.** The proposed client-server implementation was removed in favor
> of the current host/client netplay model. See
> [`multiplayer-plan.md`](multiplayer-plan.md) and
> [`remove-client-server.md`](remove-client-server.md). This stub keeps the useful
> measurements from the old investigation rather than the obsolete design proposal.

## Useful findings retained from the investigation

- Presented FPS and network/puppet cadence are separate. Rendering presents can be
  interpolated while logic and snapshot delivery follow their own cadence.
- `PuppetDbg` position, target, `rawerr`, and `lead` values describe snapshot,
  interpolation, and render lag; they are not proof of simulation desynchronization.
- Kart-contact events can disagree when one machine tests against a remote kart's
  rendered puppet pose. This motivated shared kart-bump reporting.
- A stopped two-player run showed matching same-kart positions and no accumulating
  drift. Do not infer drift from transient rendered-position differences alone.
- Predictors were tried and rejected: they produced visible pulses instead of removing
  the residual snapshot-delay offset. A larger buffer is the future upgrade path if
  smoothing ever needs it.
- [`tools/puppet_diff.ps1`](../tools/puppet_diff.ps1) uses an outdated diagnostic field
  layout. The field-aware [`tools/netplay_pose_lag.ps1`](../tools/netplay_pose_lag.ps1)
  and [`tools/netplay_follow_split.ps1`](../tools/netplay_follow_split.ps1) are the
  relevant inspection tools.

## Latest log review (2026-12-22)

The reviewed Mario/Luigi host and client logs reached the same stopped poses:
Mario `(-274,-45,-1774)` and Luigi `(-298,-45,-1794)`. Moving-kart samples showed raw
targets preceding rendered poses by one snapshot interval. Contact logging also showed
pose-dependent disagreement: host tick 2354 and the corresponding client event were not
simultaneous, and a later client contact had no host match. These observations support
the distinction between snapshot/render lag and actual simulation drift.

No source change was indicated by that documentation-only review. See
[`classic-contact-plan.md`](classic-contact-plan.md) for the shipped contact behavior and
[`bugfix-fps-cap.md`](bugfix-fps-cap.md) for presentation pacing.
