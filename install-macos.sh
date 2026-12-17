#!/bin/sh
set -eu

minimum="@MR_MINIMUM_MACOS@"
prefix="${HOME:+$HOME/.local}"
case "$#" in
	0) ;;
	1)
		case "$1" in
			--help) printf 'Usage: ./install.sh [--prefix PATH]\nDefault prefix: $HOME/.local\n'; exit 0 ;;
			--prefix=*) prefix=${1#--prefix=} ;;
			*) printf 'Usage: ./install.sh [--prefix PATH]\n' >&2; exit 2 ;;
		esac ;;
	2)
		[ "$1" = --prefix ] || { printf 'Usage: ./install.sh [--prefix PATH]\n' >&2; exit 2; }
		prefix=$2 ;;
	*) printf 'Usage: ./install.sh [--prefix PATH]\n' >&2; exit 2 ;;
esac

case "$prefix" in
	/*) ;;
	*) printf 'Installation prefix must be an absolute path.\n' >&2; exit 2 ;;
esac
if [ "$(uname -s)" != Darwin ] || [ "$(uname -m)" != arm64 ]; then
	printf 'This package requires Apple Silicon and a native macOS shell.\n' >&2
	exit 1
fi
if ! sw_vers -productVersion | awk -F. -v minimum="$minimum" '
	BEGIN { split(minimum, required, ".") }
	{ for (i = 1; i <= 3; i++) {
		if ($i + 0 > required[i] + 0) exit 0
		if ($i + 0 < required[i] + 0) exit 1
	}}
'; then
	printf 'This package requires macOS %s or later.\n' "$minimum" >&2
	exit 1
fi
if [ -z "${XDG_CONFIG_HOME:-}" ] && [ -z "${HOME:-}" ]; then
	printf 'Set XDG_CONFIG_HOME or HOME before installing MR.\n' >&2
	exit 1
fi

package=$(CDPATH= cd "$(dirname "$0")" && pwd)
launcher="$prefix/bin/mr"
macro_directory="${XDG_CONFIG_HOME:-${HOME:-}/.config}/mr/macros"

if [ -L "$launcher" ]; then
	case "$(readlink "$launcher")" in
		../libexec/mr/release.*/bin/mr) ;;
		*) printf 'An unrelated command already exists at %s.\n' "$launcher" >&2; exit 1 ;;
	esac
elif [ -e "$launcher" ]; then
	printf 'An existing command already occupies %s.\n' "$launcher" >&2
	exit 1
fi

if [ ! -f "$package/bin/mr" ] || [ ! -x "$package/bin/mr" ]; then
	printf 'Missing or non-executable bin/mr. Verify the release ZIP checksum and extract it into a new directory.\n' >&2
	exit 1
fi
test -s "$package/bin/mr.hlp"
test -d "$package/lib"
test -d "$package/share/mr/macros"
mkdir -p "$prefix/libexec/mr"
bundle=$(mktemp -d "$prefix/libexec/mr/release.XXXXXX")
link_directory=
target="../libexec/mr/${bundle##*/}/bin/mr"
cleanup() {
	if [ -n "$link_directory" ]; then rm -rf "$link_directory"; fi
	if [ "$(readlink "$launcher" 2>/dev/null || true)" != "$target" ]; then rm -rf "$bundle"; fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
chmod 0755 "$bundle"
/bin/cp -R "$package/bin" "$package/lib" "$package/share" "$bundle"
# Ask macOS to check the executable at its final path before switching launchers.
if /usr/bin/xattr -p com.apple.quarantine "$bundle/bin/mr" >/dev/null 2>&1; then
	printf '%s\n' 'If macOS blocks MR, choose Done to keep the file. Verify the ZIP checksum before approving it.' >&2
fi
"$bundle/bin/mr" --version || {
	status=$?
	if [ "$status" -ne 137 ] || ! /usr/bin/xattr -p com.apple.quarantine "$bundle/bin/mr" >/dev/null 2>&1; then
		printf 'MR failed its startup check (status %s). The launcher is unchanged.\n' "$status" >&2
		exit "$status"
	fi
	printf '%s\n' 'If you trust this build, use System Settings > Privacy & Security > Open Anyway for mr.' >&2
	[ -t 0 ] || exit "$status"
	printf 'Retry after macOS approval? [y/N] ' >&2
	IFS= read -r retry || exit "$status"
	case "$retry" in
		y|Y|yes|YES) "$bundle/bin/mr" --version ;;
		*) exit "$status" ;;
	esac
}

mkdir -p "$prefix/bin" "$macro_directory"
find "$package/share/mr/macros" -type f -name '*.mrmac' -print |
	while IFS= read -r macro; do
		destination="$macro_directory/${macro#"$package/share/mr/macros/"}"
		mkdir -p "$(dirname "$destination")"
		if [ ! -e "$destination" ] && [ ! -L "$destination" ]; then
			cp -n "$macro" "$destination"
		fi
	done

link_directory=$(mktemp -d "$prefix/bin/.mr-install.XXXXXX")
ln -s "$target" "$link_directory/mr"
/bin/mv -fh "$link_directory/mr" "$launcher"
printf 'Installed %s\nUser macros: %s\n' "$launcher" "$macro_directory"

case ":${PATH:-}:" in
	*":$prefix/bin:"*) exit 0 ;;
esac
[ -n "${HOME:-}" ] && [ "$prefix" = "$HOME/.local" ] || exit 0
printf '%s\n' 'To use mr in this terminal, run the following command.' 'export PATH="$PATH:$HOME/.local/bin"'
[ -t 0 ] || exit 0
case "${SHELL:-}" in
	*/zsh|zsh) ;;
	*) exit 0 ;;
esac
rc="${ZDOTDIR:-$HOME}/.zshrc"
rule='[[ ":$PATH:" == *":$HOME/.local/bin:"* ]] || export PATH="$PATH:$HOME/.local/bin"'
grep -Fqx "$rule" "$rc" 2>/dev/null && exit 0
printf 'Add ~/.local/bin to PATH for new terminals in %s? [y/N] ' "$rc"
IFS= read -r answer || answer=
case "$answer" in
	y|Y|yes|YES)
		printf '\n# MR user commands\n%s\n' "$rule" >> "$rc" || printf 'Could not update %s.\n' "$rc" >&2 ;;
esac
