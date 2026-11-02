#!/bin/sh
# The Azahar tester with its New 3DS model on.
AZAHAR_NEW=true exec sh "$(cd "$(dirname "$0")" && pwd)/../azahar/play.sh" "$@"
