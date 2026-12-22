#!/bin/bash
set -euo pipefail
mkdir -p checks
udid=$(xcrun simctl list devices available --json | python3 -c '
import json,sys
devices = json.load(sys.stdin)["devices"]
phones = [d for runtime in sorted(devices,reverse=True) if ".iOS-" in runtime
          for d in devices[runtime] if d["name"].startswith("iPhone")]
print(next((d for d in phones if d["name"] in ("iPhone 16","iPhone 17")),phones[0])["udid"])
')
xcrun simctl bootstatus "$udid" -b
bundle=jp.toki1484.OrbitPop
xcrun simctl install "$udid" build-ios/Build/Products/Release-iphonesimulator/OrbitPop.app
xcrun simctl launch --console "$udid" "$bundle" -orbit-smoke > checks/session.txt 2>&1 &
data=$(xcrun simctl get_app_container "$udid" "$bundle" data)
cleanup() {
  cat checks/session.txt
  xcrun simctl io "$udid" screenshot checks/last.png || true
  xcrun simctl terminate "$udid" "$bundle" || true
}
trap cleanup EXIT
for name in selection playing paused passed; do
  for i in {1..180}; do
    if [[ -f "$data/tmp/error" ]]; then exit 1; fi
    if [[ -f "$data/tmp/$name" ]]; then break; fi
    sleep 0.5
  done
  test -f "$data/tmp/$name"
  sleep 0.4
  xcrun simctl io "$udid" screenshot "checks/$name.png"
done
