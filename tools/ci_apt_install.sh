#!/bin/sh
# Installs packages on a CI runner: tools/ci_apt_install.sh PACKAGE...
#
# `apt-get update` fails when the package mirror is being synchronized ("File
# has unexpected size ... Mirror sync in progress?"), which has nothing to do
# with the code under test, and a leg that fails fails the aggregate job that
# every pull request needs. So both steps are tried again after a pause, up
# to five times.
set -u
attempt=1
while :; do
  if sudo apt-get update && sudo apt-get install -y "$@"; then
    exit 0
  fi
  if [ "$attempt" -ge 5 ]; then
    echo "ci_apt_install.sh: apt-get failed $attempt times, giving up" >&2
    exit 1
  fi
  echo "ci_apt_install.sh: apt-get failed (attempt $attempt of 5); trying again in 30 s" >&2
  attempt=$((attempt + 1))
  sleep 30
done
