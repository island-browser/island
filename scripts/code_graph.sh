#!/usr/bin/env bash
# Ask CodeGraph (https://github.com/colbymchenry/codegraph) about the code in this worktree.
# Builds the index on the first run and refreshes it before every answer, so the answer
# matches the files on disk. When to use it, and when not to: scripts/AGENTS.md, "Code map".
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/code_graph.sh <command> <symbol or arguments>

  query <name>       find a symbol by name
  callers <symbol>   who calls it
  callees <symbol>   what it calls
  impact <symbol>    what a change to it touches
  node <symbol>      its source, callers and callees
  affected <file>    tests affected by a changed file
  status             state of the index

Add --file <path> to callers or impact to pick one of several definitions.
USAGE
}

case "${1:-}" in
    query | callers | callees | impact | node | affected | status) ;;
    -h | --help)
        usage
        exit 0
        ;;
    *)
        usage >&2
        exit 2
        ;;
esac

if ! command -v codegraph >/dev/null 2>&1; then
    echo "CodeGraph is not installed here. Use a normal search instead (git grep)." >&2
    exit 127
fi

cd "$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"

# Each worktree has its own index. The name keeps it apart from a .codegraph made by other tools.
export CODEGRAPH_DIR=.codegraph-island
export CODEGRAPH_TELEMETRY=0
export CODEGRAPH_NO_DAEMON=1

if [ -f "$CODEGRAPH_DIR/codegraph.db" ]; then
    codegraph sync --quiet . >&2 ||
        echo "warning: the index could not be refreshed, so the answer may be out of date." >&2
else
    codegraph init --yes --local-only . >&2
fi

exec codegraph "$@"
