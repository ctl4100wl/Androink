#!/bin/bash
# log.sh 'command': like guest.py, but without the echo of the command
cd "$(dirname "$0")" || exit 1; ./guest.py -t "${T:-60}" "$1" | sed '1,/^> } 2>&1/d'
