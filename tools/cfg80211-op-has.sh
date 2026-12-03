#!/bin/sh
# cfg80211-op-has.sh <cfg80211.h> <op> <pattern>: print 1 if the prototype of the
# cfg80211_ops member <op> in <cfg80211.h> has a line matching <pattern>, else 0.
# Used by the Makefile to detect backported cfg80211 API changes.
awk -v op="$2" '
	!f && index($0, "(*" op ")(") { f = 1 }
	f { print; if ($0 ~ /;/) exit }
' "$1" | grep -q -- "$3" && echo 1 || echo 0
