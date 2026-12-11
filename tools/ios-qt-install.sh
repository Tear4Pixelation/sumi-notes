#!/usr/bin/env bash
# Build the Qt iPad app in CI (ios-qt.yml on branch qt), download the IPA and install it on the
# connected iPad.
#
#   tools/ios-qt-install.sh            # dispatch a new build of qt, wait, download, install
#   tools/ios-qt-install.sh RUN_ID     # skip the build: download and install that run's IPA
#
# The IPA is kept in sumi-signing/ipa/Sumi-qt-<sha>.ipa. Needs gh (logged in), ideviceinstaller
# and a trusted, plugged-in iPad. If the install hangs or says "lockdown error", run
# `sudo systemctl restart usbmuxd`, replug the iPad and rerun with the run id it printed.
set -euo pipefail

repo=Tear4Pixelation/sumi-notes
workflow=ios-qt.yml
branch=qt
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
# the IPA folder lives in the main checkout, not in a worktree
ipa_dir="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)/../sumi-signing/ipa"

if [[ $# -ge 1 ]]; then
  run_id=$1
else
  before=$(gh run list -R $repo --workflow $workflow -L 1 --json databaseId --jq '.[0].databaseId // 0')
  gh api -X POST repos/$repo/actions/workflows/$workflow/dispatches -f ref=$branch
  echo "Dispatched $workflow on $branch; waiting for the run to appear..."
  run_id=$before
  while [[ "$run_id" == "$before" ]]; do
    sleep 5
    run_id=$(gh run list -R $repo --workflow $workflow -L 1 --json databaseId --jq '.[0].databaseId')
  done
fi

echo "Run $run_id: https://github.com/$repo/actions/runs/$run_id"
gh run watch "$run_id" -R $repo --exit-status --interval 30 > /dev/null || {
  echo "Build failed. Errors:"
  gh run view "$run_id" -R $repo --log-failed | grep -E 'error:|Error [0-9]' | head -20
  exit 1
}

head_sha=$(gh run view "$run_id" -R $repo --json headSha --jq '.headSha[0:7]')
download_dir=$(mktemp -d)
trap 'rm -rf "$download_dir"' EXIT
gh run download "$run_id" -R $repo -D "$download_dir"
ipa_file=$(find "$download_dir" -name '*.ipa' | head -1)
[[ -n "$ipa_file" ]] || { echo "No IPA in the run's artifacts"; exit 1; }

mkdir -p "$ipa_dir"
target="$ipa_dir/Sumi-qt-$head_sha.ipa"
cp "$ipa_file" "$target"
echo "Saved $target"

if [[ -z "$(idevice_id -l)" ]]; then
  echo "No iPad connected. Install later with:"
  echo "  ideviceinstaller install \"$target\""
  exit 0
fi
timeout 300 ideviceinstaller install "$target"
echo "Installed $head_sha on the iPad."
