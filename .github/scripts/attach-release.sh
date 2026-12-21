#!/bin/bash
# Attach dist/*.zip to the GitHub release of the tag that started this run.
#
# Pushing a tag does not create a release, and a release is where the
# zips hang: GitHub has no separate list of files on a tag. Several jobs
# finish together (two Debian architectures, two Windows bitnesses,
# NetBSD) and each calls this script. The first one creates the release.
# The others find it already there and upload their own zip. --clobber
# replaces the same filename when the workflow is re-run for one tag.
#
# Release notes are extracted from CHANGELOG.md when a matching section
# exists:
#   - Tag "v0.1.6" looks up "## [0.1.6]".
#   - Pre-release tags such as "v0.1.6-dev" look up "## [0.1.6-dev]"
#     first, then fall back to "## [Unreleased]", and mark the GitHub
#     release with --prerelease so dev snapshots do not replace Latest.
#   - If CHANGELOG.md is absent or has no matching non-empty section,
#     release creation falls back to GitHub's --generate-notes.

set -euo pipefail

tag="${GITHUB_REF#refs/tags/}"
if [ -z "$tag" ] || [ "$tag" = "$GITHUB_REF" ]; then
	echo "not a tag checkout: ${GITHUB_REF:-<unset>}" >&2
	exit 1
fi

# Strip a leading "v" to match Keep a Changelog section headings like
# "## [0.1.5] - 2026-12-12" or "## [0.1.5-dev] - 2026-12-08".
ver="${tag#v}"

# Extract the body of a single "## [<target>]" section from CHANGELOG.md.
# Uses literal string matching (not regex) so dots and hyphens in version
# numbers cannot match unintended headings, strips trailing CR for CRLF
# Windows checkouts, stops at the next level-2 heading or markdown link
# definitions at the bottom of the file, and trims outer blank lines.
extract_changelog_section() {
	local file="$1"
	local target="$2"
	awk -v target="$target" '
		BEGIN {
			prefix = "## [" target "]"
			plen = length(prefix)
			in_section = 0
			n = 0
		}
		{
			sub(/\r$/, "")
			if (!in_section) {
				if (substr($0, 1, plen) == prefix) {
					rest = substr($0, plen + 1)
					if (rest == "" || substr(rest, 1, 1) == " ") {
						in_section = 1
					}
				}
				next
			}
			# Stop at the next version heading or at bottom reference links.
			if ($0 ~ /^## / || $0 ~ /^\[[^]]+\]:[ \t]/) {
				exit
			}
			lines[++n] = $0
		}
		END {
			start = 1
			while (start <= n && lines[start] ~ /^[ \t]*$/) {
				start++
			}
			end = n
			while (end >= start && lines[end] ~ /^[ \t]*$/) {
				end--
			}
			for (i = start; i <= end; i++) {
				print lines[i]
			}
		}
	' "$file"
}

notes_file=""
cleanup() {
	if [ -n "$notes_file" ]; then
		rm -f "$notes_file"
	fi
}
trap cleanup EXIT

if ! gh release view "$tag" >/dev/null 2>&1; then
	# Published releases are titled "lrs 0.2.0", not "v0.2.0".
	# The tag keeps the leading v. The title is the program name plus
	# the version, so a -dev tag becomes "lrs 0.1.5-dev".
	create_args=(release create "$tag" --title "lrs ${ver}")

	# Any hyphenated SemVer suffix (such as -dev or -rc1) is a prerelease
	# and must not hijack the repository's "Latest" release badge.
	is_prerelease=0
	if [[ "$ver" == *-* ]]; then
		is_prerelease=1
		create_args+=(--prerelease)
	fi

	# Prefer curated notes from CHANGELOG.md over GitHub auto-generated
	# notes (which mostly list merged PRs and are sparse for direct commits).
	notes=""
	if [ -f "CHANGELOG.md" ]; then
		notes="$(extract_changelog_section "CHANGELOG.md" "$ver")"
		if [ -z "$notes" ] && [ "$is_prerelease" -eq 1 ]; then
			notes="$(extract_changelog_section "CHANGELOG.md" "Unreleased")"
		fi
	fi

	if [ -n "$notes" ]; then
		notes_file="$(mktemp)"
		printf '%s\n' "$notes" > "$notes_file"
		create_args+=(--notes-file "$notes_file")
	else
		create_args+=(--generate-notes)
	fi

	# Another job may create the release between this check and the
	# create. A lost race is not a failed drop: the view below must
	# then succeed, and the upload still runs.
	gh "${create_args[@]}" || true
fi
gh release view "$tag" >/dev/null
gh release upload "$tag" dist/*.zip --clobber
