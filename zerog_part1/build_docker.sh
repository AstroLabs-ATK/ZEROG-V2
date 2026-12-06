#!/bin/sh
# Runs build_all.sh inside the official vitasdk/vitasdk Docker image (needs Docker, and internet for the first pull).
docker run --rm -v "$(pwd)":/src -w /src vitasdk/vitasdk:latest sh build_all.sh "$@"
