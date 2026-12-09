#!/usr/bin/env bash
# Merges upstream Dux Files into this fork, pushes it, then rebuilds and installs the package.
set -euo pipefail

repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
fork=git@github.com:pauldoenicke/dux-files-with-ghostty.git
upstream=https://github.com/duxlabs-dev

merge_upstream() {
	local dir=$1 upstream_repo=$2 branch=$3
	git -C "$dir" fetch -q "$upstream/$upstream_repo.git" master
	git -C "$dir" merge --no-edit FETCH_HEAD
	git -C "$dir" push -q "$fork" "HEAD:$branch"
}

if [[ ${1:-} != --no-merge ]]; then
	merge_upstream "$repo/dux-qt-base" dux-qt-base qt-base
	git -C "$repo" add dux-qt-base
	git -C "$repo" diff --cached --quiet || git -C "$repo" commit -qm "bump dux-qt-base"
	merge_upstream "$repo" dux-files master
	git -C "$repo" push -q --tags "$fork"
fi

cd "$repo/distro/arch"
makepkg -si --cleanbuild
