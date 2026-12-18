#!/usr/bin/env bash
# What a release brings, for its notes: each pull request merged since the
# release before it, as its squashed commit says it ("... (#47)"), by the kind
# of its branch: feature/ "feature", fix/ "fix", any other "change"; the
# release's own pull request (release/) left out.
#
#   tools/release_notes.sh [commit]     (default HEAD; needs the tags, and gh
#                                        for the branches: GH_TOKEN in CI)
set -euo pipefail
head=${1:-HEAD}
repo=${GITHUB_REPOSITORY:-$(gh repo view --json nameWithOwner --jq .nameWithOwner)}
# (The release before: the newest tag behind this commit; none, all of it.)
previous=$(git describe --tags --abbrev=0 "$head^" 2>/dev/null || true)
range=${previous:+$previous..}$head
git log --first-parent --reverse --format=%s "$range" | while IFS= read -r subject; do
    kind=change
    if [[ $subject =~ \(#([0-9]+)\)$ ]]; then
        branch=$(gh api "repos/$repo/pulls/${BASH_REMATCH[1]}" --jq .head.ref 2>/dev/null || true)
        case $branch in
        release/*) continue ;;
        feature/*) kind=feature ;;
        fix/*) kind=fix ;;
        esac
    fi
    echo "- $kind: $subject"
done
