#!/bin/sh
# tools/sign.sh [exe] - sign with the private key in signing/ (not part of the source package)
cd "$(dirname "$0")/.."
IN=${1:-build/RetroWrite.exe}
osslsigncode sign -certs signing/chain.pem -key signing/sign.key -h sha256 -n "RetroWrite" \
  -i "https://github.com/wanax2" -in "$IN" -out "$IN.signed" && mv "$IN.signed" "$IN" &&
osslsigncode verify -CAfile signing/ca.crt -in "$IN" | tail -1
