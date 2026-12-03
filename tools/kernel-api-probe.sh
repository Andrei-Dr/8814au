#!/bin/sh
# kernel-api-probe.sh: read kernel API shapes from the target kernel's headers, for the Makefile.
# Distro and stable kernels backport API changes without the version number moving, so the build
# asks the headers instead of LINUX_VERSION_CODE.
#
#   kernel-api-probe.sh op-has <header> <ops member> <pattern>  1 if the member's prototype matches, else 0
#   kernel-api-probe.sh fn-args <header> <function>             parameter count of the declaration, 0 if absent
#   kernel-api-probe.sh has <header> <pattern>                  1 if the header matches, else 0
#   kernel-api-probe.sh struct-has <header> <struct> <pattern>  1 if the struct definition matches, else 0
#   kernel-api-probe.sh fn-has <header> <function> <pattern>    1 if the function declaration matches, else 0
#
# Prints 0 for a header that does not exist, so callers keep their version-based fallback by not probing.
# fn-args and fn-has skip comment lines: kernel-doc text such as " *	the cfg80211_new_sta() calls" names a
# function before its declaration does.
mode=$1 hdr=$2
[ -f "$hdr" ] || { echo 0; exit 0; }
case $mode in
op-has)
	awk -v op="$3" '!f && index($0, "(*" op ")(") { f = 1 } f { print; if ($0 ~ /;/) exit }' "$hdr" |
		grep -q -- "$4" && echo 1 || echo 0 ;;
fn-args)
	awk -v fn="$3" '
		!f && $0 !~ /^[ \t]*(\/\*|\*)/ && match($0, "[ *]" fn "\\(") { f = 1 }
		f { s = s $0; if ($0 ~ /[;{]/) exit }
		END {
			if (!f) { print 0; exit }
			sub(/^[^(]*\(/, "", s); sub(/\)[^)]*$/, "", s)
			gsub(/[ \t]/, "", s)
			if (s == "" || s == "void") { print 0; exit }
			print gsub(/,/, ",", s) + 1
		}' "$hdr" ;;
has)
	grep -q -- "$3" "$hdr" && echo 1 || echo 0 ;;
struct-has)
	awk -v st="$3" '!f && $0 ~ "^struct " st " \\{" { f = 1 } f { print; if ($0 ~ /^\};/) exit }' "$hdr" |
		grep -q -- "$4" && echo 1 || echo 0 ;;
fn-has)
	awk -v fn="$3" '!f && $0 !~ /^[ \t]*(\/\*|\*)/ && match($0, "[ *]" fn "\\(") { f = 1 }
		f { print; if ($0 ~ /[;{]/) exit }' "$hdr" |
		grep -q -- "$4" && echo 1 || echo 0 ;;
*)
	echo "usage: $0 op-has|fn-args|has <header> ..." >&2; exit 2 ;;
esac
