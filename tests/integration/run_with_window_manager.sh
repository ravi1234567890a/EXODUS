#!/bin/sh
# Runs a command on a virtual display with a window manager, without which windows can't be minimised.
exec xvfb-run -a -s "-screen 0 1280x800x24" sh -c '
    openbox --sm-disable >/dev/null 2>&1 &
    manager=$!
    sleep 1
    "$@"
    code=$?
    kill $manager
    exit $code' sh "$@"
