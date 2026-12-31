#!/usr/bin/env bash
# Builds the site and pushes the result to the branch gh-pages, which GitHub Pages serves.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
npm run build
touch dist/.nojekyll
export GIT_INDEX_FILE="$PWD/node_modules/.deploy-index"
rm -f "$GIT_INDEX_FILE"
git --work-tree=dist add -A -f .
tree=$(git write-tree --prefix="$(git rev-parse --show-prefix)" 2>/dev/null || git write-tree)
git push -f origin "$(git commit-tree "$tree" -m "Site from $(git rev-parse --short HEAD)"):refs/heads/gh-pages"
