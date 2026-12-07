#!/usr/bin/env bash
# The signing key never lands in a repository (ADR-0344), whatever git is
# able to say about the directory: CI's build images have no git, and a
# checkout owned by another user makes git refuse it. Repositories here are
# bare ".git" entries and git is a stub, so neither git nor root is needed.
# Every key made here is a throwaway under a temporary directory.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
work=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

stub_git() { # NAME EXIT-STATUS OUTPUT
    mkdir -p "$work/git-$1"
    printf '#!/bin/sh\necho "%s"\nexit %s\n' "$3" "$2" >"$work/git-$1/git"
    chmod +x "$work/git-$1/git"
}
stub_git untrusted 128 'fatal: detected dubious ownership'
stub_git absent 127 'git: not found'
stub_git inside 0 true

keygen() { # STUB DIR
    PATH="$work/git-$1:$PATH" "$here/update-keygen.sh" "$2"
}

refused() { # STUB DIR WHAT
    if keygen "$1" "$2" >"$work/out.txt" 2>&1; then fail "made a key: $3 (git $1)"; fi
    grep -q 'repository\|work tree\|symbolic link' "$work/out.txt" ||
        fail "refused for another reason: $3 (git $1): $(cat "$work/out.txt")"
    [[ -z $(find "$work" -name sonora-update.key -type f) ]] || fail "key written: $3 (git $1)"
}

repo="$work/repo"
mkdir -p "$repo/.git" "$repo/sub" "$work/outside" "$work/worktree"
printf 'gitdir: %s\n' "$repo/.git/worktrees/wt" >"$work/worktree/.git"
ln -s "$repo/sub" "$work/into-repo"
ln -s "$repo/not-yet" "$work/dangling"

for git in untrusted absent; do
    refused "$git" "$repo" "repository root"
    refused "$git" "$repo/new/deeper" "directory not made yet"
    refused "$git" "$repo/.git/keys" "inside .git"
    refused "$git" "$work/worktree/keys" "worktree with a .git file"
    refused "$git" "$work/into-repo" "symlink into a repository"
    refused "$git" "$work/into-repo/keys" "below a symlink into a repository"
    refused "$git" "$work/into-repo/../keys" "'..' after a symlink into a repository"
    refused "$git" "$work/dangling" "dangling symlink into a repository"
    (cd "$repo/sub" && refused "$git" keys "relative path")
done
refused inside "$work/outside/keys" "git says inside a work tree"

for made in "$repo/new" "$repo/keys" "$repo/sub/keys" "$repo/not-yet" "$repo/.git/keys" \
    "$work/worktree/keys" "$work/outside/keys"; do
    [[ ! -e $made ]] || fail "created $made before refusing"
done

# openssl follows a symlink standing where the key goes.
mkdir "$work/planted"
ln -s "$repo/planted.key" "$work/planted/sonora-update.key"
refused absent "$work/planted" "key path is a symlink into a repository"
[[ ! -e $repo/planted.key ]] || fail "wrote a key through a symlink"

# A ".." through a directory that does not exist must not create it on the way.
keygen untrusted "$repo/scratch/../../outside/dotdot" >/dev/null || fail "refused a path outside"
[[ ! -e $repo/scratch ]] || fail "created a directory inside the repository"
[[ -f $work/outside/dotdot/sonora-update.key ]] || fail "no key at the resolved path"

keygen absent "$work/outside/plain" >/dev/null || fail "refused a directory outside every repository"
echo "test-update-keygen: ok"
