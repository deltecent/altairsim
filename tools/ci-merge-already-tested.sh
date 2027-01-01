#!/usr/bin/env bash
#
# Has CI already tested exactly this tree? Prints `true` or `false` on stdout; the reason
# goes to stderr so it lands in the run log.
#
#   usage: bash tools/ci-merge-already-tested.sh <github.event_name>
#
# A MERGE WHOSE TREE EQUALS ITS SECOND PARENT CHANGED NO FILES. Merging an up-to-date PR
# branch into master produces a commit whose tree is byte-identical to the PR head that CI
# passed minutes earlier -- and a PR is only merged on green. Re-running the matrix on it
# compiles the same sources on three operating systems to reach the same answer; measured,
# that was about half of all CI runner-minutes (issue #543).
#
# WHAT THE CALLER DOES WITH `true` DEPENDS ON THE CHANGE. ci.yml skips the build for a docs
# merge. For a core merge it builds all three platforms, because that build saves master's
# compiler cache, and leaves out the tests on each platform that the PR ran (issue #641): Linux
# and macOS, and Windows only when the PR touched src/platform/win32/. It does not ask for a code
# merge: that PR built Linux only, so the run on master is the first macOS and Windows test.
#
# This compares CONTENT, not paths. Nothing is judged safe to skip; the bytes are the same.
# Every other case builds:
#   - a pull_request run, or a manual workflow_dispatch -- somebody asked for an answer
#   - a push whose HEAD is not a merge (a squash, a direct commit, the PDF bot)
#   - a merge that DID change the tree -- one resolving conflicts, or one landing on a
#     master that moved underneath the branch. That is the case that needs a run.
#
# Needs the history present: check out with fetch-depth: 0 (both callers already do).
set -uo pipefail

event="${1:-}"

no() { echo "ci-merge-already-tested: $* -- building" >&2; echo false; exit 0; }

[ "$event" = "push" ] || no "event is '${event:-none}', not a push"
git rev-parse --verify --quiet 'HEAD^2' >/dev/null || no "HEAD is not a merge commit"
git diff --quiet 'HEAD^2' HEAD || no "the merge changed files relative to the PR head"

echo "ci-merge-already-tested: merge introduced no file changes -- the PR run already tested this tree ($(git rev-parse --short 'HEAD^2'))" >&2
echo true
