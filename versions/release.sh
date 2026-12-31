#!/bin/bash
# Creates or refreshes the GitHub release of each version given: versions/release.sh 28 29 33
# The highest number becomes "latest"; versions with "tani" in the ELF's name are pre-releases.
set -euo pipefail
cd "$(dirname "$0")/.."
top=$(printf '%s\n' "$@" | sort -n | tail -1)
for n in $(printf '%s\n' "$@" | sort -n); do
    d=versions/panel$n; tag=v0.6.0-panel$n
    files=("$d"/*.elf "$d/source-panel$n.tar.gz")
    flags=(--latest=false)
    [ "$n" = "$top" ] && flags=(--latest)
    case ${files[0]} in *-tani.elf) flags=(--prerelease --latest=false);; esac
    if gh release view "$tag" >/dev/null 2>&1; then
        gh release upload "$tag" "${files[@]}" --clobber
        gh release edit "$tag" --title "$(cat "$d/TITLE")" --notes-file "$d/NOTES.md" "${flags[@]}"
    else
        gh release create "$tag" "${files[@]}" --target "$(git rev-parse HEAD)" \
            --title "$(cat "$d/TITLE")" --notes-file "$d/NOTES.md" "${flags[@]}"
    fi
    echo "$tag done"
done
