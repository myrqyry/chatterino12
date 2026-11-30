# Upstream standalone CI (reference only)

These workflows are retained from the Chatterino7 upstream revision for
reference and future standalone maintenance. They are intentionally outside
.github/workflows: their release/installer jobs are not the native OBS module
build, and should not run or publish from this fork.

The native module uses the pinned shared obs-plugin-ci workflow and its own
verification adapter. Review upstream workflow changes when synchronizing
upstream, rather than automatically updating these archived action pins.

The original standalone packaging scripts and historical build guides now
live in [../upstream/](../upstream/). The archived YAML files preserve their
original upstream paths for reference and are not intended to execute here.
