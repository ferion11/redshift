#!/bin/sh
# Basic checks of a redshift program that do not need a display:
#
#   ci-test.sh PATH/TO/redshift
set -eux

redshift=$1
config=ci-test.config
trap 'rm -f "$config"' EXIT

# Location-based
"$redshift" -l 12:-34 -pv
"$redshift" -l 12:-34 -m dummy -vo

# Time-based
printf '[redshift]\ndawn-time=6:30\ndusk-time=18:00-19:30\n' > "$config"
"$redshift" -c "$config" -pv
"$redshift" -c "$config" -m dummy -vo

# Invalid arguments must be rejected
if "$redshift" -l 55: -p; then exit 1; fi
if "$redshift" -l 12:-34 -g 1:nan:1 -p; then exit 1; fi
