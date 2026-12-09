#!/usr/bin/env bash
# Merges upstream Dux Files and dux-qt-base into this fork, pushes it, then rebuilds and installs the package.
set -euo pipefail

repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
fork=git@github.com:pauldoenicke/dux-files-with-ghostty.git
upstream=https://github.com/duxlabs-dev

if [[ ${1:-} != --no-merge ]]; then
	git -C "$repo" pull --no-edit "$upstream/dux-files.git" master
	git -C "$repo" subtree pull --prefix=dux-qt-base "$upstream/dux-qt-base.git" master \
		-m "dux-qt-base: merge upstream"
	git -C "$repo" push -q "$fork" HEAD:master
	git -C "$repo" push -q --tags "$fork"
fi

cd "$repo/distro/arch"
makepkg -si --cleanbuild
